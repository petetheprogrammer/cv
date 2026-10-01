"""Original one-time Gtuner GCV transport diagnostic; not the Apollo CV API.

This source is a deliberately gated protocol probe for authorized USB capture.
It does not open a USB handle, modify a slot or send controller values itself.
Gtuner transmits the bytearray returned from process through its public API.
Use the matching apollo_gcv_probe.gpc receiver, which only reads and prints.

Set APOLLO_GCV_PROBE_DIR to an explicit absolute directory before Gtuner starts.
GO must be absent when this worker initializes. The worker returns no feedback
until an external actor creates GO in that directory. Removing GO or creating
STOP permanently stops this worker's sequence. Restart for another run.
Three cycles of fourteen lengths produce 42 packets, at most one per second.
No source video frames are read, modified, saved or used to derive these bytes.
Expected payload records are preparation evidence, not evidence of USB delivery.
"""
import ctypes
import hashlib
import json
import os
from pathlib import Path
import struct
import sys
import time

LENGTHS = (16, 59, 60, 61, 119, 120, 121, 179, 180, 181, 239, 240, 241, 255)
CYCLES = 3
PACKET_LIMIT = len(LENGTHS) * CYCLES


def uptime_ms():
    if sys.platform == "win32":
        tick = ctypes.windll.kernel32.GetTickCount64
        tick.restype = ctypes.c_ulonglong
        return int(tick())
    return time.monotonic_ns() // 1000000


def build_payload(length, sequence):
    if type(length) is not int or length not in LENGTHS:
        raise ValueError("Unexpected diagnostic payload length")
    if type(sequence) is not int or not 1 <= sequence <= PACKET_LIMIT:
        raise ValueError("Unexpected diagnostic sequence")
    data = bytearray(length)
    data[:4] = b"APCV"
    data[4] = 1
    data[5] = length
    struct.pack_into(">H", data, 6, sequence)
    for offset in range(12, length):
        data[offset] = (offset * 37 + sequence * 17 + 0x5B) & 0xFF
    struct.pack_into(">I", data, 8, sum(data[12:]))
    return data


class GCVWorker:
    def __init__(self, width, height):
        location = os.environ.get("APOLLO_GCV_PROBE_DIR", "")
        if not location or not Path(location).is_absolute():
            raise RuntimeError("APOLLO_GCV_PROBE_DIR must name an explicit absolute directory")
        self.directory = Path(location)
        self.directory.mkdir(parents=True, exist_ok=True)
        self.go = self.directory / "GO"
        self.stop_file = self.directory / "STOP"
        if self.go.exists() or self.stop_file.exists():
            raise RuntimeError("Use a probe directory without GO or STOP before starting")
        self.started_ms = uptime_ms()
        self.next_ms = 0
        self.sequence = 0
        self.active = False
        self.finished = False
        log_name = "expected-{0}-{1}.jsonl".format(os.getpid(), self.started_ms)
        self.log = (self.directory / log_name).open("x", encoding="utf-8", buffering=1)
        self._record({"event": "waiting_for_go", "pid": os.getpid(),
                      "pythonVersion": sys.version.split()[0], "width": width,
                      "height": height, "lengths": list(LENGTHS), "cycles": CYCLES,
                      "packetLimit": PACKET_LIMIT})
        print("APCV probe waiting for external GO; no feedback sent.")

    def _record(self, fields):
        record = {"version": 1, "timestampMs": uptime_ms()}
        record.update(fields)
        self.log.write(json.dumps(record, separators=(",", ":"), allow_nan=False) + "\n")
        self.log.flush()

    def _finish(self, reason):
        if not self.finished:
            self.finished = True
            self._record({"event": "finished", "reason": reason, "returnedPackets": self.sequence})
            print("APCV probe stopped: " + reason)

    def process(self, frame):
        if self.finished:
            return frame, None
        if self.stop_file.exists():
            self._finish("external STOP")
            return frame, None
        if not self.go.is_file():
            if self.active:
                self._finish("GO removed")
            return frame, None
        now = uptime_ms()
        if not self.active:
            self.active = True
            self.next_ms = now
            self._record({"event": "go_observed"})
        if now < self.next_ms:
            return frame, None
        if self.sequence >= PACKET_LIMIT:
            self._finish("all diagnostic packets returned")
            return frame, None
        sequence = self.sequence + 1
        length = LENGTHS[(sequence - 1) % len(LENGTHS)]
        payload = build_payload(length, sequence)
        self._record({"event": "feedback_return", "sequence": sequence, "length": length,
                      "payloadHex": payload.hex(), "sha256": hashlib.sha256(payload).hexdigest(),
                      "checksum": struct.unpack_from(">I", payload, 8)[0], "tail": payload[-1]})
        self.sequence = sequence
        # Do not burst/catch up if Gtuner's frame callback stalls.
        self.next_ms = now + 1000
        return frame, payload

    def __del__(self):
        log = getattr(self, "log", None)
        if log is not None:
            try:
                log.close()
            except Exception:
                pass
