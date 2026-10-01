"""Generated parser fixtures only; no device I/O or hardware measurements.

The bytes below exercise classic PCAP and USBPcap framing. They do not claim
to describe a Titan protocol or to represent traffic captured from a device.
"""

import dataclasses
import importlib.util
import io
from pathlib import Path
import struct
import sys
import unittest


PARSER_PATH = Path(__file__).resolve().parents[2] / "tools/analyze-titan-capture.py"
SPEC = importlib.util.spec_from_file_location("apollo_usb_capture", PARSER_PATH)
capture_parser = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = capture_parser
SPEC.loader.exec_module(capture_parser)

USB_HEADER = struct.Struct("<HQIHBHHBBI")
BUS = 7
DEVICE = 256  # Windows capture addresses are not limited to seven bits.


def usb_packet(payload=b"\x00", *, bus=BUS, device=DEVICE, endpoint=0x81,
               transfer=1, phase="completion", status=0, function=0x0009,
               extension=b"", declared_length=None, info=None, header_length=None):
    """Return one generated USBPcap parser fixture, always little endian."""
    if declared_length is None:
        declared_length = len(payload)
    if info is None:
        info = int(phase == "completion")
    if header_length is None:
        header_length = USB_HEADER.size + len(extension)
    header = USB_HEADER.pack(header_length, 0x0102030405060708, status,
                             function, info, bus, device, endpoint, transfer,
                             declared_length)
    return header + extension + payload


def pcap_record(packet, *, byte_order="<", seconds=100, fraction=0,
                original_length=None, captured_length=None):
    if original_length is None:
        original_length = len(packet)
    if captured_length is None:
        captured_length = len(packet)
    return struct.pack(byte_order + "IIII", seconds, fraction,
                       captured_length, original_length) + packet


def pcap_file(*records, byte_order="<", nanoseconds=False, snaplen=65535,
              linktype=249, version=(2, 4)):
    magic = 0xA1B23C4D if nanoseconds else 0xA1B2C3D4
    header = struct.pack(byte_order + "IHH i III", magic, *version,
                         0, 0, snaplen, linktype)
    return header + b"".join(records)


class CaptureParserTests(unittest.TestCase):
    def analyze(self, data, *, selection=None, limits=None, byte_stats=False,
                show_values=False):
        kwargs = {"byte_stats": byte_stats, "show_values": show_values,
                  "label": "generated parser fixtures"}
        if limits is not None:
            kwargs["limits"] = limits
        return capture_parser.analyze_capture(
            io.BytesIO(data), selection or capture_parser.Selection(BUS, DEVICE),
            **kwargs)

    def fixture(self, *packets, **kwargs):
        return self.analyze(pcap_file(*(pcap_record(p) for p in packets)), **kwargs)

    def assert_capture_error(self, data, **kwargs):
        with self.assertRaises(capture_parser.CaptureError):
            self.analyze(data, **kwargs)

    def test_selection_requires_explicit_bus_and_device(self):
        for kwargs in ({}, {"bus": BUS}, {"device": DEVICE}):
            with self.subTest(kwargs=kwargs), self.assertRaises(TypeError):
                capture_parser.Selection(**kwargs)

    def test_selection_and_limits_are_immutable(self):
        for value, field in ((capture_parser.Selection(BUS, DEVICE), "bus"),
                             (capture_parser.Limits(), "max_records")):
            with self.subTest(field=field), self.assertRaises(dataclasses.FrozenInstanceError):
                setattr(value, field, 9)

    def test_windows_sixteen_bit_bus_and_device_addresses(self):
        for bus, device in ((0, 0), (65535, 65535), (BUS, DEVICE)):
            with self.subTest(bus=bus, device=device):
                report = self.fixture(usb_packet(bus=bus, device=device),
                                      selection=capture_parser.Selection(bus, device))
                self.assertEqual(report["counts"]["selected_records"], 1)

    def test_bus_and_device_outside_sixteen_bits_rejected(self):
        for bus, device in ((-1, DEVICE), (65536, DEVICE), (BUS, -1), (BUS, 65536)):
            with self.subTest(bus=bus, device=device):
                with self.assertRaises((capture_parser.CaptureError, ValueError)):
                    self.analyze(pcap_file(), selection=capture_parser.Selection(bus, device))

    def test_all_classic_endian_and_timestamp_formats(self):
        for order in ("<", ">"):
            for nano in (False, True):
                with self.subTest(byte_order=order, nanoseconds=nano):
                    divisor = 1 if nano else 1000
                    records = [pcap_record(usb_packet(), byte_order=order,
                                           fraction=n // divisor)
                               for n in (1000, 6000)]
                    report = self.analyze(pcap_file(*records, byte_order=order,
                                                    nanoseconds=nano))
                    self.assertEqual(report["counts"]["records"], 2)
                    self.assertEqual(report["counts"]["target_records"], 2)
                    self.assertEqual(report["counts"]["selected_records"], 2)
                    group = report["groups"][0]
                    self.assertEqual(group["endpoint"], "0x81")
                    self.assertEqual(group["first_offset_ns"], 0)
                    self.assertEqual(group["last_offset_ns"], 5000)

    def test_empty_classic_capture_is_valid(self):
        report = self.analyze(pcap_file())
        self.assertEqual(report["counts"]["records"], 0)
        self.assertEqual(report["counts"]["selected_records"], 0)
        self.assertEqual(report["groups"], [])

    def test_fixture_label_does_not_claim_verified_hardware_provenance(self):
        report = self.fixture(usb_packet())
        self.assertEqual(report["label"], "generated parser fixtures")
        self.assertIs(report["source_verified"], False)

    def test_time_baseline_is_first_target_before_other_filters(self):
        records = [
            pcap_record(usb_packet(bus=BUS + 1), seconds=1),
            pcap_record(usb_packet(endpoint=0x02, phase="request"), seconds=20),
            pcap_record(usb_packet(), seconds=20, fraction=4999),
            pcap_record(usb_packet(), seconds=20, fraction=5000),
            pcap_record(usb_packet(), seconds=20, fraction=6999),
            pcap_record(usb_packet(), seconds=20, fraction=7000),
        ]
        selection = capture_parser.Selection(BUS, DEVICE, endpoint=0x81,
                                              phase="completion", start_ns=5_000_000,
                                              end_ns=7_000_000)
        report = self.analyze(pcap_file(*records), selection=selection)
        self.assertEqual(report["counts"]["records"], 6)
        self.assertEqual(report["counts"]["target_records"], 5)
        self.assertEqual(report["counts"]["selected_records"], 2)
        group = report["groups"][0]
        self.assertEqual(group["first_offset_ns"], 5_000_000)
        self.assertEqual(group["last_offset_ns"], 6_999_000)

    def test_nanosecond_window_does_not_round_to_microseconds(self):
        records = [pcap_record(usb_packet(), fraction=n) for n in (101, 102, 103)]
        report = self.analyze(pcap_file(*records, nanoseconds=True),
                              selection=capture_parser.Selection(BUS, DEVICE,
                                                                 start_ns=1, end_ns=2))
        self.assertEqual(report["counts"]["selected_records"], 1)
        self.assertEqual(report["groups"][0]["first_offset_ns"], 1)

    def test_phase_and_endpoint_direction_are_independent(self):
        packets = [usb_packet(endpoint=endpoint, phase=phase)
                   for endpoint in (0x01, 0x81)
                   for phase in ("request", "completion")]
        report = self.fixture(*packets)
        self.assertEqual({(g["direction"], g["phase"]) for g in report["groups"]},
                         {("in", "request"), ("in", "completion"),
                          ("out", "request"), ("out", "completion")})
        for direction in ("in", "out"):
            for phase in ("request", "completion"):
                with self.subTest(direction=direction, phase=phase):
                    filtered = self.fixture(*packets, selection=capture_parser.Selection(
                        BUS, DEVICE, direction=direction, phase=phase))
                    self.assertEqual(filtered["counts"]["selected_records"], 1)
                    self.assertEqual(filtered["groups"][0]["direction"], direction)
                    self.assertEqual(filtered["groups"][0]["phase"], phase)

    def test_endpoint_transfer_and_payload_length_filters(self):
        packets = [usb_packet(b"\x01\x02"), usb_packet(b"\x03"),
                   usb_packet(b"\x01\x02", endpoint=0x82),
                   usb_packet(b"\x01\x02", transfer=3)]
        report = self.fixture(*packets, selection=capture_parser.Selection(
            BUS, DEVICE, endpoint=0x81, transfer=1, payload_length=2))
        self.assertEqual(report["counts"]["target_records"], 4)
        self.assertEqual(report["counts"]["selected_records"], 1)
        self.assertEqual(report["groups"][0]["declared_payload_length"], 2)

    def test_bus_and_device_filter_do_not_infer_identity_from_payload(self):
        # VID/PID-shaped bytes are merely payload in generated parser fixtures.
        payload = struct.pack("<HH", 0x2508, 0x0032)
        report = self.fixture(usb_packet(payload, bus=BUS + 1),
                              usb_packet(payload, device=DEVICE + 1))
        self.assertEqual(report["counts"]["records"], 2)
        self.assertEqual(report["counts"]["target_records"], 0)
        self.assertEqual(report["groups"], [])

    def test_transfer_names_and_unknown_values(self):
        for transfer, expected, extension in ((0, "isochronous", b"opaque"),
                                              (1, "interrupt", b""),
                                              (2, "control", b"\x00"),
                                              (3, "bulk", b""),
                                              (255, "unknown-255", b"")):
            with self.subTest(transfer=transfer):
                group = self.fixture(usb_packet(transfer=transfer,
                                                extension=extension))["groups"][0]
                self.assertEqual(group["transfer"], expected)
                self.assertEqual(group["transfer_id"], transfer)

    def test_groups_separate_endpoint_phase_function_status_and_lengths(self):
        packets = [
            usb_packet(b"\x00\x00"),
            usb_packet(b"\x00\x00", endpoint=0x82),
            usb_packet(b"\x00\x00", phase="request"),
            usb_packet(b"\x00\x00", function=0x000A),
            usb_packet(b"\x00\x00", status=0xC0000001),
            usb_packet(b"\x00"),
            usb_packet(b"\x00\x00", extension=b"\x99"),
            usb_packet(b"\x00\x00", transfer=3),
        ]
        report = self.fixture(*packets)
        self.assertEqual(len(report["groups"]), len(packets))
        self.assertTrue(all(g["count"] == 1 for g in report["groups"]))
        self.assertEqual({g["header_length"] for g in report["groups"]}, {27, 28})
        self.assertEqual({int(g["urb_function"], 16) for g in report["groups"]},
                         {0x0009, 0x000A})
        completion_statuses = {int(g["usb_status"], 16) for g in report["groups"]
                               if g["phase"] == "completion"}
        self.assertEqual(completion_statuses, {0, 0xC0000001})
        for group in report["groups"]:
            self.assertIsNone(group["control_stage"])
            if group["phase"] == "request":
                self.assertIsNone(group.get("usb_status"))

    def test_request_status_is_not_a_completion_result(self):
        report = self.fixture(usb_packet(phase="request", status=0),
                              usb_packet(phase="request", status=0xC0000001))
        self.assertEqual(len(report["groups"]), 1)
        self.assertEqual(report["groups"][0]["count"], 2)
        self.assertIsNone(report["groups"][0].get("usb_status"))

    def test_control_stages_are_distinct_and_extensions_not_payload(self):
        packets = [usb_packet(b"\xAB", transfer=2, function=0x0008,
                              extension=bytes([stage, 0xEE])) for stage in range(4)]
        report = self.fixture(*packets, byte_stats=True, show_values=True)
        self.assertEqual({g["control_stage"] for g in report["groups"]}, set(range(4)))
        for group in report["groups"]:
            self.assertEqual(group["header_length"], 29)
            self.assertEqual(group["declared_payload_length"], 1)
            self.assertEqual(group["captured_payload_length"], 1)
            self.assertEqual(len(group["byte_statistics"]), 1)
            self.assertEqual({int(v, 16) for v in group["byte_statistics"][0]["values_hex"]},
                             {0xAB})

    def test_missing_control_stage_and_reserved_stages_rejected(self):
        for extension in (b"", b"\x04", b"\xFF"):
            with self.subTest(extension=extension):
                self.assert_capture_error(pcap_file(pcap_record(
                    usb_packet(transfer=2, extension=extension))))

    def test_iso_extension_required_but_opaque(self):
        self.assert_capture_error(pcap_file(pcap_record(usb_packet(transfer=0))))
        group = self.fixture(usb_packet(b"\x42", transfer=0,
                                        extension=b"\xFF\x10\x00"))["groups"][0]
        self.assertEqual(group["captured_payload_length"], 1)
        self.assertIsNone(group["control_stage"])

    def test_reserved_usb_info_bits_rejected_for_target(self):
        for info in (2, 3, 0x80, 0xFF):
            with self.subTest(info=info):
                self.assert_capture_error(pcap_file(pcap_record(usb_packet(info=info))))

    def test_other_devices_do_not_require_valid_transfer_extensions(self):
        packets = [usb_packet(bus=BUS + 1, transfer=2, info=0xFF),
                   usb_packet(device=DEVICE + 1, transfer=0, info=0xFF),
                   usb_packet()]
        report = self.fixture(*packets)
        self.assertEqual(report["counts"]["records"], 3)
        self.assertEqual(report["counts"]["target_records"], 1)
        self.assertEqual(report["counts"]["selected_records"], 1)

    def test_byte_statistics_are_opt_in_and_values_are_separate_opt_in(self):
        packet = usb_packet(b"\x00\x80\xFF")
        group = self.fixture(packet)["groups"][0]
        self.assertFalse(group.get("byte_statistics", []))
        group = self.fixture(packet, byte_stats=True)["groups"][0]
        self.assertEqual(len(group["byte_statistics"]), 3)
        for stat in group["byte_statistics"]:
            self.assertNotIn("values_hex", stat)

    def test_byte_statistics_count_observed_values_without_control_mapping(self):
        packets = [usb_packet(p) for p in (b"\x00\x80", b"\x00\xFF",
                                          b"\x01\xFF", b"\x00\xFF")]
        group = self.fixture(*packets, byte_stats=True, show_values=True)["groups"][0]
        self.assertEqual(group["count"], 4)
        self.assertEqual(group["complete_payloads"], 4)
        stats = group["byte_statistics"]
        self.assertEqual([s["offset"] for s in stats], [0, 1])
        self.assertEqual([s["samples"] for s in stats], [4, 4])
        self.assertEqual([s["comparisons"] for s in stats], [3, 3])
        self.assertEqual([s["transitions"] for s in stats], [2, 1])
        self.assertEqual([s["distinct_value_count"] for s in stats], [2, 2])
        self.assertEqual([{int(v, 16) for v in s["values_hex"]} for s in stats],
                         [{0, 1}, {0x80, 0xFF}])
        for key in ("buttons", "axes", "sticks", "triggers", "controller_state"):
            self.assertNotIn(key, group)

    def test_statistics_do_not_compare_different_groups(self):
        group_packets = [usb_packet(b"\x00", endpoint=0x81),
                         usb_packet(b"\xFF", endpoint=0x82),
                         usb_packet(b"\x00", endpoint=0x81),
                         usb_packet(b"\xFF", endpoint=0x82)]
        groups = self.fixture(*group_packets, byte_stats=True)["groups"]
        self.assertEqual(len(groups), 2)
        for group in groups:
            stat = group["byte_statistics"][0]
            self.assertEqual(stat["samples"], 2)
            self.assertEqual(stat["comparisons"], 1)
            self.assertEqual(stat["transitions"], 0)

    def test_zero_length_payload_is_complete_without_byte_statistics(self):
        group = self.fixture(usb_packet(b""), byte_stats=True)["groups"][0]
        self.assertEqual(group["complete_payloads"], 1)
        self.assertEqual(group["byte_statistics"], [])

    def test_capture_truncation_is_flagged_and_never_enters_statistics(self):
        complete = usb_packet(b"\x10\x20\x30")
        truncated = complete[:-2]
        report = self.analyze(pcap_file(pcap_record(complete),
                                       pcap_record(truncated, original_length=len(complete))),
                              byte_stats=True)
        self.assertEqual(report["counts"]["records"], 2)
        self.assertEqual(report["counts"]["selected_records"], 2)
        self.assertEqual(report["counts"]["truncated_selected_records"], 1)
        self.assertEqual(len(report["groups"]), 2)
        by_length = {g["captured_payload_length"]: g for g in report["groups"]}
        self.assertEqual(by_length[3]["complete_payloads"], 1)
        self.assertEqual(by_length[1]["complete_payloads"], 0)
        self.assertFalse(by_length[1]["byte_statistics"])
        self.assertEqual(by_length[1]["declared_payload_length"], 3)

    def test_header_only_capture_truncation_is_valid(self):
        complete = usb_packet(b"\x10\x20", transfer=2, extension=b"\x01")
        report = self.analyze(pcap_file(pcap_record(complete[:28],
                                                  original_length=len(complete))),
                              byte_stats=True)
        self.assertEqual(report["counts"]["truncated_selected_records"], 1)
        self.assertEqual(report["groups"][0]["captured_payload_length"], 0)
        self.assertEqual(report["groups"][0]["control_stage"], 1)

    def test_capture_truncation_before_base_or_extension_is_rejected(self):
        complete = usb_packet(b"\x10", transfer=2, extension=b"\x01")
        for length in (0, 1, 26, 27):
            with self.subTest(captured=length):
                self.assert_capture_error(pcap_file(pcap_record(
                    complete[:length], original_length=len(complete))))

    def test_payload_length_filter_uses_declared_length_for_truncated_records(self):
        complete = usb_packet(b"\x10\x20\x30")
        data = pcap_file(pcap_record(complete[:-2], original_length=len(complete)))
        for length, expected in ((3, 1), (1, 0)):
            with self.subTest(payload_length=length):
                report = self.analyze(data, selection=capture_parser.Selection(
                    BUS, DEVICE, payload_length=length))
                self.assertEqual(report["counts"]["selected_records"], expected)

    def test_file_truncation_is_an_error_not_a_partial_report(self):
        complete = pcap_file(pcap_record(usb_packet()))
        # A valid preceding packet must not convert a damaged tail to success.
        tails = [b"\x00", b"\x00" * 15,
                 pcap_record(usb_packet())[:-1]]
        for tail in tails:
            with self.subTest(tail_length=len(tail)):
                self.assert_capture_error(complete + tail)

    def test_short_global_headers_are_rejected(self):
        header = pcap_file()
        for length in (0, 1, 3, 4, 23):
            with self.subTest(length=length):
                self.assert_capture_error(header[:length])

    def test_pcapng_and_non_pcap_magic_are_rejected(self):
        pcapng = bytes.fromhex("0a0d0d0a1c0000004d3c2b1a01000000ffffffffffffffff1c000000")
        for data in (pcapng, b"not a capture" + bytes(24)):
            with self.subTest(magic=data[:4]):
                self.assert_capture_error(data)

    def test_wrong_linktype_version_and_zero_snaplen_rejected(self):
        for kwargs in ({"linktype": 1}, {"version": (2, 3)},
                       {"version": (3, 4)}, {"snaplen": 0}):
            with self.subTest(kwargs=kwargs):
                self.assert_capture_error(pcap_file(**kwargs))

    def test_timestamp_fraction_must_fit_resolution(self):
        for nano, fraction in ((False, 1_000_000), (True, 1_000_000_000)):
            with self.subTest(nanoseconds=nano):
                self.assert_capture_error(pcap_file(
                    pcap_record(usb_packet(), fraction=fraction), nanoseconds=nano))

    def test_captured_length_cannot_exceed_original_or_snaplen(self):
        packet = usb_packet()
        self.assert_capture_error(pcap_file(pcap_record(packet,
                                                       original_length=len(packet) - 1)))
        self.assert_capture_error(pcap_file(pcap_record(packet), snaplen=len(packet) - 1))

    def test_declared_header_and_payload_must_equal_original_length(self):
        for declared in (0, 2, 0xFFFFFFFF):
            with self.subTest(declared=declared):
                self.assert_capture_error(pcap_file(pcap_record(
                    usb_packet(b"\x10", declared_length=declared))))
        for header_length in (0, 26, 29, 65535):
            with self.subTest(header_length=header_length):
                self.assert_capture_error(pcap_file(pcap_record(
                    usb_packet(b"\x10", header_length=header_length))))

    def test_original_length_cannot_include_unaccounted_trailing_bytes(self):
        packet = usb_packet(b"\x10") + b"\x99"
        self.assert_capture_error(pcap_file(pcap_record(packet)))

    def test_record_limit_counts_ignored_records_and_fails_closed(self):
        data = pcap_file(pcap_record(usb_packet()),
                         pcap_record(usb_packet(bus=BUS + 1)))
        self.assert_capture_error(data, limits=capture_parser.Limits(max_records=1))

    def test_group_limit_fails_instead_of_dropping_groups(self):
        data = pcap_file(pcap_record(usb_packet(endpoint=0x81)),
                         pcap_record(usb_packet(endpoint=0x82)))
        self.assert_capture_error(data, limits=capture_parser.Limits(max_groups=1))

    def test_record_bound_applies_to_captured_and_original_lengths(self):
        complete = usb_packet(b"\x10\x20")
        limit = capture_parser.Limits(max_record_bytes=28)
        for packet, original_length in ((complete, len(complete)),
                                        (complete[:27], len(complete))):
            with self.subTest(captured=len(packet), original=original_length):
                self.assert_capture_error(pcap_file(pcap_record(
                    packet, original_length=original_length)), limits=limit)

    def test_oversized_record_is_rejected_before_requesting_its_body(self):
        class BoundedReadStream(io.BytesIO):
            def read(self, size=-1):
                if size < 0 or size > 1024:
                    raise AssertionError("Parser attempted an unbounded fixture read")
                return super().read(size)

        # The declared body is absent; the parser must apply its allocation
        # bound before attempting to read a hostile length from the stream.
        data = pcap_file(struct.pack("<IIII", 100, 0, 0x40000000, 0x40000000),
                         snaplen=0xFFFFFFFF)
        with self.assertRaises(capture_parser.CaptureError):
            capture_parser.analyze_capture(
                BoundedReadStream(data), capture_parser.Selection(BUS, DEVICE),
                limits=capture_parser.Limits(max_record_bytes=1024),
                label="generated parser fixtures")

    def test_exact_record_file_group_and_profile_limits_are_inclusive(self):
        packet = usb_packet(b"\x00\xFF")
        data = pcap_file(pcap_record(packet))
        limits = capture_parser.Limits(max_record_bytes=len(packet),
                                        max_file_bytes=len(data), max_records=1,
                                        max_groups=1, max_profile_bytes=2)
        report = self.analyze(data, limits=limits, byte_stats=True)
        self.assertEqual(report["counts"]["selected_records"], 1)
        self.assertEqual(len(report["groups"][0]["byte_statistics"]), 2)

    def test_file_limit_includes_headers(self):
        data = pcap_file(pcap_record(usb_packet()))
        self.assert_capture_error(data, limits=capture_parser.Limits(
            max_file_bytes=len(data) - 1))

    def test_profile_limit_fails_instead_of_summarizing_a_prefix(self):
        data = pcap_file(pcap_record(usb_packet(b"\x00\xFF")))
        self.assert_capture_error(data, byte_stats=True,
                                  limits=capture_parser.Limits(max_profile_bytes=1))

    def test_large_snaplen_does_not_allocate_or_reject_small_records(self):
        packet = usb_packet()
        report = self.analyze(pcap_file(pcap_record(packet), snaplen=0xFFFFFFFF),
                              limits=capture_parser.Limits(max_record_bytes=len(packet)))
        self.assertEqual(report["counts"]["selected_records"], 1)


if __name__ == "__main__":
    unittest.main()
