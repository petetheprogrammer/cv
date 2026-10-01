"""Offline Titan Two monitor reference; Python standard library only.

This example opens no USB device and sends no commands. Its main function checks
four saved, hardware-derived input payloads. Live Windows HID I/O is implemented
in src/titan/native_bridge.cpp; the complete contract is documented alongside.
"""
import json
from pathlib import Path
import struct


# Values are zero-based indices into the reassembled 172-byte input payload.
BUTTON_FIELDS = (
    ("Cross", 15), ("Circle", 14), ("Square", 16), ("Triangle", 13),
    ("L1", 6), ("R1", 3), ("Create/Share", 17), ("Options", 2),
    ("L3", 8), ("R3", 5), ("Up", 9), ("Down", 10),
    ("Left", 11), ("Right", 12), ("PS", 0), ("Touchpad", 1),
)
STICK_FIELDS = (23, 24, 21, 22)  # Left X/Y, right X/Y.
TRIGGER_FIELDS = (7, 4)  # Left, right.


def monitor_command(enable):
    """Return a Windows 65-byte HID buffer; caller would perform the I/O."""
    report = bytearray(65)  # HID report ID 0, zero-length command, zero padding.
    report[1] = 0xF0 if enable else 0xF1
    return bytes(report)


def decode_input_payload(payload):
    """Decode a complete input payload; metadata/padding are already removed."""
    if len(payload) != 172:
        raise ValueError("Expected exactly 172 input payload bytes")
    # Read only the 25 fields used/validated by Apollo. The remaining 72 bytes
    # are intentionally opaque; do not assume all of them are controller axes.
    values = [word / 65536.0 for word in struct.unpack_from(">25i", payload)]
    for index, value in enumerate(values):
        minimum = -0.01 if index < 21 else -100.01
        if not minimum <= value <= 100.01:
            raise ValueError("Out-of-range control field {}".format(index))

    def normalized(index, minimum):
        return min(1.0, max(minimum, values[index] / 100.0))

    return {
        "buttons": [name for name, index in BUTTON_FIELDS if values[index] > 0],
        "button_mask": sum(1 << bit for bit, (_, index) in enumerate(BUTTON_FIELDS)
                           if values[index] > 0),
        "sticks": [normalized(index, -1.0) for index in STICK_FIELDS],
        "triggers": [normalized(index, 0.0) for index in TRIGGER_FIELDS],
    }


class WindowsInputAssembler:
    """Assemble complete Windows HID reports, with Apollo's 5 ms assembly limit.

    accept() receives exactly what a successful Windows ReadFile returns: one
    65-byte HID report plus a host monotonic receive timestamp in nanoseconds.
    It yields a new state only on the third valid input fragment. Call reset()
    on disconnect/queue flush. A live caller must separately expire its latest
    published state after 250 ms without a valid update.
    """
    def __init__(self):
        self.reset()

    def reset(self):
        self.payload = bytearray()
        self.next_fragment = 0
        self.started_ns = 0

    def accept(self, hid_report, now_ns):
        if len(hid_report) != 65 or hid_report[0] != 0:
            self.reset()
            return None
        report = hid_report[1:]  # Exactly one removal of the Windows report ID.
        if report[0] != 0x13:
            return None
        if report[1:3] != b"\x00\xac" or report[3] > 2:
            self.reset()
            return None
        fragment = report[3]
        if fragment == 0:
            self.reset()
            self.started_ns = now_ns
        if (fragment != self.next_fragment or now_ns < self.started_ns
                or now_ns - self.started_ns > 5_000_000):
            self.reset()
            return None
        count = min(60, 172 - fragment * 60)
        self.payload.extend(report[4:4 + count])
        self.next_fragment += 1
        if self.next_fragment != 3:
            return None
        try:
            return decode_input_payload(self.payload)
        except ValueError:
            return None
        finally:
            self.reset()


def main():
    fixture = Path(__file__).resolve().parents[2] / "tests/fixtures/titan-monitor-input.json"
    cases = json.loads(fixture.read_text(encoding="utf-8"))["cases"]
    for case in cases:
        payload = bytes.fromhex(case["inputPayloadHex"])
        assembler = WindowsInputAssembler()
        state = None
        for index in range(3):
            # Generated wrapper/padding around a preserved real input payload.
            # These bytes are offline examples, never a live input source.
            part = payload[index * 60:(index + 1) * 60]
            report = bytes((0, 0x13, 0, 0xAC, index)) + part.ljust(60, b"\x00")
            state = assembler.accept(report, 100_000_000 + index * 100_000)
        if (state is None or ("Cross" in state["buttons"]) != case["crossPressed"]
                or not case["rightXMinimum"] <= state["sticks"][2] <= case["rightXMaximum"]):
            raise RuntimeError("Reference example failed: " + case["name"])
        print("{}: Cross={}, right X={:.6f}".format(
            case["name"], "Cross" in state["buttons"], state["sticks"][2]))
    print("PASS: {} saved hardware payloads; no USB access.".format(len(cases)))


if __name__ == "__main__":
    main()
