#!/usr/bin/env python3
"""Bounded, offline classic-PCAP/USBPcap inspection. Never opens a USB device.

USBPcap's documented packed header is always little endian, independently of
the containing PCAP file. Payloads remain opaque; statistics are not a protocol
decoder or evidence that a capture originated from physical hardware.
"""

import argparse
from dataclasses import dataclass
from decimal import Decimal, InvalidOperation
import json
import struct
import sys
from typing import Optional


class CaptureError(ValueError):
    """A malformed capture or an explicit resource limit was encountered."""


@dataclass(frozen=True)
class Selection:
    bus: int
    device: int
    endpoint: Optional[int] = None
    direction: Optional[str] = None
    transfer: Optional[int] = None
    phase: Optional[str] = None
    payload_length: Optional[int] = None
    start_ns: int = 0
    end_ns: Optional[int] = None


@dataclass(frozen=True)
class Limits:
    max_record_bytes: int = 1048576
    max_file_bytes: int = 536870912
    max_records: int = 1000000
    max_groups: int = 256
    max_profile_bytes: int = 4096


_USB_HEADER = struct.Struct("<HQIHBHHBBI")
_TRANSFER_NAMES = {0: "isochronous", 1: "interrupt", 2: "control", 3: "bulk"}
_MAGICS = {
    b"\xd4\xc3\xb2\xa1": ("<", 1000),
    b"\xa1\xb2\xc3\xd4": (">", 1000),
    b"\x4d\x3c\xb2\xa1": ("<", 1),
    b"\xa1\xb2\x3c\x4d": (">", 1),
}


def _integer(value, minimum, maximum, name):
    if type(value) is not int or not minimum <= value <= maximum:
        raise CaptureError("invalid " + name)


def _validate(selection, limits, label):
    _integer(selection.bus, 0, 65535, "bus")
    _integer(selection.device, 0, 65535, "device")
    for name in ("endpoint", "transfer"):
        value = getattr(selection, name)
        if value is not None:
            _integer(value, 0, 255, name)
    if selection.direction not in (None, "in", "out"):
        raise CaptureError("invalid direction")
    if selection.phase not in (None, "request", "completion"):
        raise CaptureError("invalid phase")
    if selection.payload_length is not None:
        _integer(selection.payload_length, 0, 0xFFFFFFFF, "payload length")
    _integer(selection.start_ns, 0, (1 << 64) - 1, "start time")
    if selection.end_ns is not None:
        _integer(selection.end_ns, selection.start_ns + 1, (1 << 64) - 1, "end time")
    for name in limits.__dataclass_fields__:
        _integer(getattr(limits, name), 1, (1 << 63) - 1, name)
    if not isinstance(label, str) or len(label) > 256:
        raise CaptureError("label must contain at most 256 characters")


class _Reader:
    def __init__(self, stream, limit):
        self.stream = stream
        self.limit = limit
        self.total = 0

    def exact(self, count, context, allow_eof=False):
        parts = []
        remaining = count
        while remaining:
            # Reading one byte beyond the budget distinguishes EOF from excess
            # input, without allocating based on untrusted record lengths.
            amount = min(remaining, 65536, self.limit - self.total + 1)
            chunk = self.stream.read(amount)
            if not chunk:
                if allow_eof and remaining == count:
                    return None
                raise CaptureError("truncated " + context)
            if not isinstance(chunk, bytes) or len(chunk) > amount:
                raise CaptureError("input must be a binary stream")
            self.total += len(chunk)
            if self.total > self.limit:
                raise CaptureError("file byte limit exceeded")
            parts.append(chunk)
            remaining -= len(chunk)
        return b"".join(parts)

    def discard(self, count):
        while count:
            amount = min(count, 65536)
            self.exact(amount, "packet data")
            count -= amount


class _Group:
    def __init__(self, fields, profile, offset_ns):
        self.fields = fields
        self.count = 0
        self.complete = 0
        self.first_ns = offset_ns
        self.last_ns = offset_ns
        self.seen = [0] * fields["declared_payload_length"] if profile else None
        self.transitions = [0] * len(self.seen) if self.seen is not None else None
        self.previous = None

    def add(self, payload, complete, offset_ns):
        self.count += 1
        self.last_ns = offset_ns
        if not complete:
            return
        self.complete += 1
        if self.seen is None:
            return
        for offset, value in enumerate(payload):
            self.seen[offset] |= 1 << value
            if self.previous is not None and self.previous[offset] != value:
                self.transitions[offset] += 1
        self.previous = payload

    def report(self, byte_stats, show_values):
        result = dict(self.fields)
        result.update(count=self.count, complete_payloads=self.complete,
                      first_offset_ns=self.first_ns, last_offset_ns=self.last_ns)
        if byte_stats:
            result["byte_statistics"] = []
            if self.seen is not None:
                for offset, mask in enumerate(self.seen):
                    entry = {"offset": offset, "samples": self.complete,
                             "distinct_value_count": bin(mask).count("1"),
                             "transitions": self.transitions[offset],
                             "comparisons": max(0, self.complete - 1)}
                    if show_values:
                        entry["values_hex"] = [format(value, "02x") for value in range(256)
                                               if mask & (1 << value)]
                    result["byte_statistics"].append(entry)
        return result


def analyze_capture(binary_stream, selection, *, limits=Limits(), byte_stats=False,
                    show_values=False, label=""):
    """Return a complete report, or fail without returning partial statistics.

    Time selection is relative to the first record matching bus and device,
    before other filters, and uses [start_ns, end_ns). Truncated USB payloads
    contribute only to counts. File truncation is always an error.
    """
    _validate(selection, limits, label)
    if show_values and not byte_stats:
        raise CaptureError("show_values requires byte_stats")
    reader = _Reader(binary_stream, limits.max_file_bytes)
    magic = reader.exact(4, "PCAP global header")
    if magic == b"\x0a\x0d\x0d\x0a":
        raise CaptureError("pcapng is unsupported; export classic PCAP with USBPcap linktype 249")
    if magic not in _MAGICS:
        raise CaptureError("unsupported PCAP magic")
    endian, fraction_scale = _MAGICS[magic]
    major, minor, _, _, snaplen, linktype = struct.unpack(
        endian + "HHIIII", reader.exact(20, "PCAP global header"))
    if (major, minor) != (2, 4):
        raise CaptureError("unsupported PCAP version; expected 2.4")
    if snaplen == 0:
        raise CaptureError("PCAP snaplen must be nonzero")
    if linktype != 249:
        raise CaptureError("unsupported PCAP linktype; expected USBPcap 249")
    record_header = struct.Struct(endian + "IIII")
    counts = {"records": 0, "target_records": 0, "selected_records": 0,
              "truncated_selected_records": 0}
    groups = {}
    origin_ns = None
    while True:
        raw_record = reader.exact(16, "PCAP record header", allow_eof=True)
        if raw_record is None:
            break
        counts["records"] += 1
        if counts["records"] > limits.max_records:
            raise CaptureError("record count limit exceeded")
        seconds, fraction, captured_length, original_length = record_header.unpack(raw_record)
        if fraction >= 1000000000 // fraction_scale:
            raise CaptureError("invalid PCAP timestamp fraction")
        if captured_length > original_length or captured_length > snaplen:
            raise CaptureError("invalid PCAP captured length")
        if max(captured_length, original_length) > limits.max_record_bytes:
            raise CaptureError("record byte limit exceeded")
        if captured_length < _USB_HEADER.size:
            raise CaptureError("truncated USBPcap base header")
        raw_usb = reader.exact(_USB_HEADER.size, "USBPcap base header")
        header_length, _, status, function, info, bus, device, endpoint, transfer, data_length = (
            _USB_HEADER.unpack(raw_usb))
        if bus != selection.bus or device != selection.device:
            reader.discard(captured_length - _USB_HEADER.size)
            continue
        counts["target_records"] += 1
        timestamp_ns = seconds * 1000000000 + fraction * fraction_scale
        if origin_ns is None:
            origin_ns = timestamp_ns
        offset_ns = timestamp_ns - origin_ns
        if header_length < _USB_HEADER.size or header_length > captured_length:
            raise CaptureError("invalid or truncated USBPcap header length")
        if original_length != header_length + data_length:
            raise CaptureError("USBPcap data length does not match original record length")
        if info & ~1:
            raise CaptureError("unsupported USBPcap info bits")
        extension = reader.exact(header_length - _USB_HEADER.size, "USBPcap header extension")
        stage = None
        if transfer == 2:
            if not extension:
                raise CaptureError("missing USBPcap control stage")
            stage = extension[0]
            if stage > 3:
                raise CaptureError("invalid USBPcap control stage")
        elif transfer == 0 and not extension:
            raise CaptureError("missing USBPcap isochronous header extension")
        phase = "completion" if info & 1 else "request"
        direction = "in" if endpoint & 0x80 else "out"
        captured_payload_length = captured_length - header_length
        selected = (
            (selection.endpoint is None or selection.endpoint == endpoint) and
            (selection.direction is None or selection.direction == direction) and
            (selection.transfer is None or selection.transfer == transfer) and
            (selection.phase is None or selection.phase == phase) and
            (selection.payload_length is None or selection.payload_length == data_length) and
            offset_ns >= selection.start_ns and
            (selection.end_ns is None or offset_ns < selection.end_ns))
        if not selected:
            reader.discard(captured_payload_length)
            continue
        counts["selected_records"] += 1
        complete = captured_length == original_length
        if not complete:
            counts["truncated_selected_records"] += 1
        if complete and byte_stats and data_length > limits.max_profile_bytes:
            raise CaptureError("byte profile limit exceeded; narrow payload length or omit byte statistics")
        fields = {"endpoint": "0x%02x" % endpoint, "direction": direction,
                  "phase": phase, "transfer": _TRANSFER_NAMES.get(transfer, "unknown-%d" % transfer),
                  "transfer_id": transfer, "urb_function": "0x%04x" % function,
                  "control_stage": stage,
                  "usb_status": "0x%08x" % status if info & 1 else None,
                  "header_length": header_length, "declared_payload_length": data_length,
                  "captured_payload_length": captured_payload_length}
        key = tuple(fields.values())
        if key not in groups:
            if len(groups) >= limits.max_groups:
                raise CaptureError("group count limit exceeded; narrow the selection")
            profile = byte_stats and complete
            groups[key] = _Group(fields, profile, offset_ns)
        if complete and byte_stats and data_length <= limits.max_profile_bytes:
            payload = reader.exact(captured_payload_length, "packet data")
        else:
            reader.discard(captured_payload_length)
            payload = b""
        groups[key].add(payload, complete, offset_ns)
    return {"schema_version": 1, "format": "classic-pcap-usbpcap", "source_verified": False,
            "label": label, "selection": dict(selection.__dict__), "counts": counts,
            "groups": [group.report(byte_stats, show_values) for group in groups.values()]}


def _number(value):
    try:
        return int(value, 0)
    except ValueError:
        raise argparse.ArgumentTypeError("expected an integer, optionally prefixed with 0x")


def _seconds(value):
    try:
        result = Decimal(value)
        if not result.is_finite() or result < 0 or result > Decimal(18446744073):
            raise InvalidOperation
        return int(result * 1000000000)
    except (InvalidOperation, ValueError, OverflowError):
        raise argparse.ArgumentTypeError("expected finite nonnegative seconds")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", help="classic PCAP file with USBPcap linktype 249")
    parser.add_argument("--bus", type=_number, required=True, help="actual USBPcap bus number")
    parser.add_argument("--device", type=_number, required=True, help="actual USB device address (not VID/PID or port)")
    parser.add_argument("--endpoint", type=_number, help="complete endpoint address, e.g. 0x81")
    parser.add_argument("--direction", choices=("in", "out"))
    parser.add_argument("--transfer", choices=tuple(_TRANSFER_NAMES.values()))
    parser.add_argument("--phase", choices=("request", "completion"))
    parser.add_argument("--payload-length", type=_number, help="declared USB payload length")
    parser.add_argument("--start-seconds", type=_seconds, default=0,
                        help="inclusive, relative to first bus/device record")
    parser.add_argument("--end-seconds", type=_seconds, help="exclusive, same time origin")
    parser.add_argument("--byte-stats", action="store_true", help="include opaque per-byte change counts")
    parser.add_argument("--show-values", action="store_true", help="also include observed byte values; requires --byte-stats")
    parser.add_argument("--label", default="", help="user supplied capture label, not verified provenance")
    args = parser.parse_args(argv)
    transfer = None if args.transfer is None else next(
        key for key, value in _TRANSFER_NAMES.items() if value == args.transfer)
    selection = Selection(args.bus, args.device, args.endpoint, args.direction, transfer,
                          args.phase, args.payload_length, args.start_seconds, args.end_seconds)
    try:
        with open(args.capture, "rb") as source:
            result = analyze_capture(source, selection, byte_stats=args.byte_stats,
                                     show_values=args.show_values, label=args.label)
    except (CaptureError, OSError) as error:
        # OSError text can contain local paths; report its class and errno only.
        detail = str(error) if isinstance(error, CaptureError) else "capture I/O error (errno %s)" % error.errno
        print(json.dumps({"error": detail}), file=sys.stderr)
        return 2
    json.dump(result, sys.stdout, indent=2, allow_nan=False)
    sys.stdout.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
