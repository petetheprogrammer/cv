# Titan Two native GCV USB reference

Revision 1.2, 2026-09-07. This records the observed Titan Two PROG transport for
delivering a GCV byte buffer from a PC. It is sufficient to implement the
documented carrier without repeating the Wireshark capture. It complements the
[direct input reference](titan-two-usb-reference.md), which describes device
discovery, Windows HID ownership, monitoring and unplug recovery.

This is an interoperability contract established on the connected Titan Two,
whose tested firmware is recorded as 1.12.3.1 in the input reference. It is not
a vendor-issued host SDK or a guarantee for other firmware. The command was
identified from a bounded, user-authorized Gtuner capture and verified against
42 independently known payloads and 42 acknowledgements from an original
receive-only GPC probe. Apollo subsequently delivered and independently
acknowledged all 14 tested boundary lengths through its own Windows HID writer,
with Gtuner closed and all outgoing padding zeroed. A device-information query
before the monitor subscription was necessary in the tested native sequence.
The APMG receiver was then installed and reloaded in slot 3. A separate live
capture confirmed Square output releasing during two physical holds, as detailed
below. The receive-only probe itself does not establish that controller behavior,
and neither test establishes calibrated green-shot timing or HDMI latency.

## Quick implementation recipe

1. Discover the PROG HID interface by VID `0x2508`, PID `0x0032`, usage page
   `0xFFFF`, usage `0x0001`, and 65-byte Windows input/output report lengths.
   Open it using the input reference's exclusive, overlapped Windows HID path.
2. Flush stale HID input. Send the captured **device-information query**: 65
   zero-filled bytes with Windows byte 1 set to **`0x01`**. Check successful
   completion and all 65 bytes written. Then send the input reference's
   zero-filled **`0xF0`** monitor subscription and continuously read reports.
   Keep this order on each newly opened connection. See the initialization
   evidence below; `F0` alone worked for input monitoring but was insufficient
   for acknowledged native GCV delivery on the tested device.
3. Prepare the application byte payload, with a maximum length of 255 bytes.
   Apollo's helper accepts lengths `1..255` and rejects an empty update. The
   captured boundary cases start at 16 bytes; shorter positive lengths are
   covered by software framing tests, not that capture.
4. Split the payload into consecutive chunks of at most 60 bytes. Every report
   carries the same total payload length and its own zero-based fragment index.
5. For each chunk, start with **65 zero-filled bytes**. Leave byte 0 as the
   Windows report ID. Set bytes 1..4 to command, length and fragment index as
   described below, then copy the chunk beginning at byte 5.
6. Write all fragments in order through the same owned HID handle. Verify each
   completed Windows write transfers all 65 bytes. The largest payload needs
   five writes. Do not interleave fragments from different GCV updates.
7. The running GPC script checks `gcv_ready()` and reads the buffer using
   `gcv_read()`. It determines what the bytes mean and whether to change any
   controller output. The carrier itself has no concept of Square, a meter,
   timing adjustment, a shot ID or a session lease.

The implementation is [gcv_protocol.h](../src/titan/gcv_protocol.h) and
[gcv_protocol.cpp](../src/titan/gcv_protocol.cpp). `buildGcvReports(payload)`
returns an optional vector of 65-byte arrays, at most five arrays. It performs
no I/O and leaves authorization, device ownership, freshness, complete writes
and cancellation to its caller. It does not modify the input span.

No Gtuner process, USBPcap handle, replacement USB driver, administrator access
or vendor DLL is required to send a correctly framed update through Windows
HID. Gtuner and capture tools were used to establish the carrier and diagnostic
evidence; their presence is not encoded in the protocol.

## Required initialization observed in the native test

The successful native startup writes these two reports in order, each exactly
65 bytes and zero outside the displayed command:

```python
device_information = bytes([0x00, 0x01]) + bytes(63)
start_monitor      = bytes([0x00, 0xF0]) + bytes(63)
# Windows HID prefixes above; raw USB prefixes are 01 00 00 00 and F0 00 00 00.
```

Command `0x01` has a declared payload length of zero and fragment index zero.
Its captured response is kind `0x01`, declared payload length 34, starting with
firmware bytes `01 0c 03 01` for version 1.12.3.1. The remaining response contains
device information; Apollo does not replay it, use it as a secret, or require
undocumented field meanings to send feedback. The query does not write memory
slots or device configuration.

The observed prerequisite is specific and reproducible: without this query,
the native probe completed its first `0x60` write and continued receiving about
98–100 input updates per second, but no APCV acknowledgement arrived. An
additional wait before sending did not correct that result. With the query
inserted before `F0`, all 14 diagnostic payloads were acknowledged, with zero
dropped updates. The firmware mechanism responsible for that difference has
**not** been established. Do not describe `0x01` as an authentication exchange,
GCV-enable opcode or a documented mode switch; retain the observed startup
sequence without assigning it unverified semantics.

The successful sender did not replay Gtuner's other startup queries `0x02`,
`0x03` or `0x05`. It sent `0x01`, then `F0`, then the bounded diagnostic updates,
and used `F1` when disconnecting. The existing input-only reference remains
correct that `F0` alone can start controller monitoring; native GCV delivery has
the additional initialization requirement recorded here.

The sanitized [startup fixture](../tests/fixtures/titan-gcv-startup.json)
preserves the exact zero-filled query and only the captured response header and
firmware prefix. Device-specific response bytes are omitted, not replaced with
invented values or presented as a complete response.

## Report layout

The raw USB interrupt OUT report is exactly **64 bytes**, observed on endpoint
`0x02`. Windows HID prepends the zero report-ID byte and therefore accepts
**65 bytes** through `WriteFile`. Do not prepend another report ID to a USB64
capture or accidentally strip the command byte twice.

| USB offset | Windows HID offset | Size | Meaning |
| --- | --- | --- | --- |
| — | 0 | 1 | Windows report ID, `0x00` |
| 0 | 1 | 1 | GCV command, `0x60` |
| 1 | 2 | 2 | Total application payload length, unsigned big-endian |
| 3 | 4 | 1 | Fragment index, starting at zero |
| 4 | 5 | 0..60 | Payload bytes at offset `60 * fragment` |
| Remaining | Remaining | Remaining | Zero padding |

For the supported 255-byte maximum the high length byte is always zero. Every
fragment repeats the total length, not the remaining size or the chunk size.
The helper implements the following bounds:

```text
fragment_count = (payload_length + 59) // 60
offset         = fragment_index * 60
chunk_size     = min(60, payload_length - offset)
```

| Payload length | Fragment indices | Useful bytes per fragment |
| --- | --- | --- |
| 16 | 0 | 16 |
| 59 | 0 | 59 |
| 60 | 0 | 60 |
| 61 | 0, 1 | 60, 1 |
| 120 | 0, 1 | 60, 60 |
| 121 | 0, 1, 2 | 60, 60, 1 |
| 180 | 0, 1, 2 | 60, 60, 60 |
| 181 | 0, 1, 2, 3 | 60, 60, 60, 1 |
| 240 | 0, 1, 2, 3 | 60, 60, 60, 60 |
| 241 | 0, 1, 2, 3, 4 | 60, 60, 60, 60, 1 |
| 255 | 0, 1, 2, 3, 4 | 60, 60, 60, 60, 15 |

There is no additional checksum or terminator in this observed carrier header.
Application payloads may define their own integrity and freshness checks. Do
not invent a checksum byte outside the declared application length.

**Always initialize the whole outgoing report to zero.** Captured Gtuner
reports sometimes retain unrelated bytes after the declared final chunk,
including bytes from an earlier chunk. The probe confirms that these bytes are
not part of the GCV payload. They are not a required trailer and must not be
copied into Apollo. Fixture extraction erases all such padding while preserving
every meaningful header and payload byte.

## Worked payload

The first independently acknowledged diagnostic payload was 16 bytes:

```text
41 50 43 56 01 10 00 01 00 00 01 7e 28 4d 72 97
```

Its raw USB report begins with:

```text
60 00 10 00 41 50 43 56 01 10 00 01 00 00 01 7e 28 4d 72 97
```

Append 44 zero bytes to reach USB64. The corresponding Windows HID report is a
leading `00`, the 20 bytes shown above, then the same 44 zero bytes: 65 total.
The received probe fields were sequence `1`, length `16`, body checksum `382`,
tail `151`, and `okay = 1`.

An equivalent standalone packer for reference is:

```python
def gcv_windows_reports(payload: bytes) -> list[bytes]:
    if not 1 <= len(payload) <= 255:
        raise ValueError("GCV payload must contain 1..255 bytes")
    reports = []
    for index, offset in enumerate(range(0, len(payload), 60)):
        report = bytearray(65)
        report[1] = 0x60
        report[2:4] = len(payload).to_bytes(2, "big")
        report[4] = index
        chunk = payload[offset:offset + 60]
        report[5:5 + len(chunk)] = chunk
        reports.append(bytes(report))
    return reports
```

This example only constructs bytes. It does not acquire a device or transmit.
Do not send arbitrary bytes to an active controller script whose payload
contract is unknown.

## Diagnostic acknowledgement framing

The [original APCV probe](../gpc/apollo_gcv_probe.gpc) reads the received buffer,
checks each deterministic body byte and its checksum, and prints five values.
It contains no controller override. The known sender is
[gcv_transport_probe.py](../tools/gtuner/gcv_transport_probe.py). Its `APCV`
payload is distinct from the production meter's `APMG` payload.

The probe's print arrives on USB interrupt IN endpoint `0x81` as kind `0x16`,
using the same length and fragment-header layout. The exact payload length for
this particular print is **61 bytes**, so two USB64 reports carry 60 and 1
useful bytes. The last useful byte is the format string's terminal zero.

| Payload offset | Size | Meaning |
| --- | --- | --- |
| 0 | 1 | Argument count, exactly `5` |
| 1 | 4 | `okay`, unsigned big-endian, 0 or 1 |
| 5 | 4 | Last received payload byte, unsigned big-endian |
| 9 | 4 | Received body checksum, unsigned big-endian |
| 13 | 4 | Received payload length, unsigned big-endian |
| 17 | 4 | Diagnostic sequence, unsigned big-endian |
| 21 | 40 | Exact ASCII format including terminal zero |

The format is `APCV seq=%u len=%u sum=%u tail=%u ok=%u`. The five arguments are
stored in **reverse source order**. Treating them as formatted ASCII text, or
reading the sequence from the first word, produces incorrect diagnostics.

`GcvProbeAckDecoder` accepts USB64 reports after the Windows report ID has been
checked and removed. It uses a fixed 61-byte buffer, requires indices 0 then 1,
requires the same declared length, rejects backward time and assembly taking
over 5 ms, and tolerates interleaved non-`0x16` monitor reports. It validates
the exact argument count, format, terminator and APCV numeric ranges. A
well-formed `okay = 0` is returned as a failed acknowledgement so the caller
can report it. Incoming padding is ignored beyond the declared useful bytes.

This narrow parser does not evaluate arbitrary format strings or provide a
general GPC `printf` decoder. The acknowledgement comes from the diagnostic
GPC program; it is **not** a built-in `0x60` transport acknowledgement. Normal
GCV receivers may consume data without printing anything, and a successful USB
write alone does not prove that the intended GPC receiver accepted it.

## Evidence and regression checks

The capture exercised lengths `16, 59, 60, 61, 119, 120, 121, 179, 180, 181,
239, 240, 241, 255`, three complete cycles, with distinct sequences `1..42`.
For all 42 updates the GPC probe reported the expected sequence, total length,
sum, final byte and `okay = 1`. This independently tests both sides of each
60-byte fragment boundary and the maximum 255-byte buffer.

The subsequent direct run is recorded in `direct-identity.json`: **14 queued,
14 sent, zero dropped**, with every APCV acknowledgement reporting the expected
sequence, length, body checksum, final byte and `okay = true`. It used Apollo's
own Windows HID writer, the `01` then `F0` initialization sequence, and zero
padding in every outgoing report. The receive-only GPC probe was active in
slot 3; it performed no controller overrides. Input monitoring continued during
the short run. Reported `observedAckMs` values range from approximately 1.97 to
8.01 ms across the 16–255 byte payloads. They include submission, writes,
receiver printing and the diagnostic's polling interval; they do not measure
controller-to-console or camera-to-release latency.

The capture and analysis remain local in `artifacts/titan-gcv-native/`:

- `gcv-wire-02.pcap`: raw USB capture; retain privately because captures can
  contain unrelated device data and vendor padding.
- `verified-wire.json`: 42 reassembled outbound bodies and matching probe
  acknowledgements; `passed` is true.
- `probe-06/expected-2980-16198593.jsonl`: independently generated expected
  payloads from the bounded sender run.
- `wire.tsv`: timestamped endpoint reports used for cross-checking framing.
- `startup-wire-01.pcap`: capture including the read-only `0x01` query before
  Gtuner's `F0` subscription; its firmware response establishes the query's
  observed identity-reporting behavior.
- `direct-delayed.json`: native input and one completed feedback write without
  the identity query, but no matching probe acknowledgement.
- `direct-identity.json`: all 14 native diagnostic acknowledgements after the
  identity query was inserted. This is separate evidence from the earlier
  Gtuner-originated 42-payload capture.

The permanent sanitized fixture is
[titan-gcv-feedback.json](../tests/fixtures/titan-gcv-feedback.json). It includes
the capture SHA-256, all 42 known diagnostic payloads, sanitized outbound and
acknowledgement reports, and expected received fields. It excludes device
identity, paths, serials, other controller packets, memory-slot data and
outside-payload padding. Implementers need this fixture and the reference, not
the raw capture or a repeat of the controller exercise.

[gcv_protocol_tests.cpp](../tests/unit/gcv_protocol_tests.cpp) compares generated
Windows reports against those independently captured bytes. It also exercises
every permitted length `1..255`, zero padding, input immutability, empty and
oversized rejection, malformed diagnostics, incomplete and expired assemblies,
interleaved monitor messages, negative acknowledgements and recovery. The
initial standalone MinGW/QtCore run passed **35,195 checks** without opening a
device. Software tests for all lengths extend coverage beyond the 14 sizes
actually transmitted in the recorded hardware run.

## Live Square input/output proof

The separate `artifacts/green-meter/live-feedback-wire-01.pcap` capture records
about 60 seconds of actual Apollo operation, including two physical Square
holds. Its SHA-256 is
`0dfda57404a0c9260f98667363d4e0bd38186cff46373c2a143c53ef613dd8eb`.
`artifacts/green-meter/analyze_feedback_capture.py` reads that saved capture,
reassembles the messages, and writes `live-feedback-analysis.json` plus a full
event list. It performs no USB I/O or controller actions.

Kind **`0x13`** carries the monitored input and kind **`0x14`** the monitored
output. Both observed messages have a 172-byte payload in three fragments. For
this test, **Square** was independently read at zero-based control index **16**,
payload byte offset **64**, using signed big-endian Q16.16. In fragment 1 this
is USB report bytes **8..11**, or Windows HID bytes **9..12** after its report-ID
prefix. A pressed value is 100; the release override is zero.

The analysis completed 6,000 input and 6,000 output messages, with no assembly
errors, and paired each output with the preceding input only when their packet
times differed by at most 5 ms. This field-specific output verification does
not establish every control field in the `0x14` payload.

| Hold | Physical press, s | First release packet, s | First output zero, s | Physical release, s |
| --- | --- | --- | --- | --- |
| First | 53.848082 | 54.510656 | 54.528826 | 56.378450 |
| Second | 56.898430 | 57.597356 | 57.618418 | 59.137904 |

Times are relative to the capture's first packet. The monitored output stayed
zero while physical input remained 100 for another 1.850 and 1.519 seconds,
respectively: **337 paired input-held/output-released samples**. Both holds
contained visible/unscheduled APMG observations before the release request.
Across 3,596 captured APMG packets there were no invalid checksums, repeated or
decreasing device sequences, or inter-packet gaps exceeding the preceding lease.

The configured timing was +20 ms. Each hold's first release packet carried a
remaining 13 ms after host source-age adjustment; output zero was first observed
about 18–21 ms after the packet. This capture's input/output updates run at
approximately 100 Hz; other native runs measured about 98–100 Hz. Thus each
transition is observed at roughly 10 ms granularity despite the packet
timestamps having finer precision. These numbers are not exact actuation time,
HDMI latency, PS5 reception latency, or a measured green-window result. The
user's late-shot report still requires separate game/capture timing
investigation despite the two verified Titan releases; a negative timing value
targets earlier release than the +20 ms test setting.

## Operational limits

### Windows overlapped write completion (2026-09-12)

`src/titan/overlapped_write.h` owns each write's event and OVERLAPPED until its
final completion has been drained. A wait timeout alone is not a failed USB
write: `CancelIoEx` can race successful completion. Apollo cancels only that
write and checks `GetOverlappedResult` before classifying the outcome. A full
successful completion remains success even when the initial wait timed out.
This follows Microsoft's [CancelIoEx contract](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelioex)
and [GetOverlappedResult contract](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-getoverlappedresult).

For a single-report GCV message, a confirmed deadline cancellation with zero
reported bytes drops that update and leaves input monitoring open. There is no
retry; the next fresh update supersedes it. Cancellation is not proof of the
device's application state, so receiver leases remain required. Short writes,
actual driver/device errors, and uncertain multi-report messages still end the
connection. Existing source-age and receiver checks are unchanged.

Connection details shows `USB deadline drops` and `writes completed after wait`.
The session log records connection-state transitions; write/read faults include
their Windows error code. These distinguish transport failure from a disabled
aim checkbox or an expired directory. Forty injected Windows-outcome checks in
`overlapped_write_tests` cover completion races, cancellation lifetime, partial
writes and device errors. They do not simulate successful Titan communication.

Keep application freshness checks separate from the carrier. Old capture data
can be perfectly well-framed and still be inappropriate to act on. A controller
receiver should validate its payload identity, version, session, sequence and
lease before acting. The meter's [APMG contract](apollo-green-meter.md) provides
those rules independently of `0x60` fragmentation.

Do not queue an unbounded stream of feedback or retry a partially written
multi-fragment update after ownership or device state becomes uncertain.
Serialize outbound updates, retain only current data, and stop transmission on
disconnect, import maintenance or an explicit stop. Re-enumerate on reconnect;
capture-time bus addresses are not stable identifiers.

This reference does not describe GPC compilation, memory-slot programming,
slot selection, PS5 authentication, game timing calibration or arbitrary device
commands. Those operations use separate APIs and evidence. Future firmware
support should first pass the receive-only APCV probe, keeping carrier changes
separate from controller behavior.

## Active-script metadata observed after subscription

The recorded startup also supplies a kind **`0x11`** input report after `F0`.
For the active Apollo GCV Probe in slot 3 it declares a 33-byte payload, with
fragment index zero. This provides an independent way to check the reported
active script using the existing input stream; no slot-selection command is
needed. The observed layout is:

| Payload offset | Observed field |
| --- | --- |
| 0 | Active memory slot, `3` |
| 1..2 | Fixed observed bytes `01 00`; meaning otherwise unverified |
| 3..6 | Four opaque bytes; not interpreted as a code hash |
| 7 onward | NUL-terminated ASCII title, `Apollo GCV Probe` |
| Immediately after title NUL | One major-version byte, then one minor-version byte: `1`, `0` |
| Immediately after version | NUL-terminated ASCII author, `Apollo`, ending at the declared payload boundary |

Bytes outside the declared payload are padding and are ignored. A bounded
parser can require the observed fixed prefix, one complete fragment, printable
ASCII and both terminators within the declared length. It should discard old
metadata on disconnect, a stale input stream or a malformed replacement report.
Other layouts have not been established by this diagnostic example.

Apollo's meter output gate can compare the reported slot, title, version and
author against its intended receiver. These identifiers are metadata, not
cryptographic proof of the installed bytecode. The probe's captured metadata
establishes this field layout for the diagnostic. After installing and reloading
slot 3, `artifacts/green-meter/native-reloaded.json` independently reported
slot **3**, title **Apollo Green Meter**, version **1.0**, author **Apollo**, with
fresh native input at **98.26 Hz**. The desktop gate requires that exact identity
and rechecks it under the USB queue lock and before the first write. A new or
invalid metadata report invalidates queued work. The separate two-hold APMG
Square output test is documented above; identity metadata alone does not prove
that behavior.

The Green Meter route additionally binds non-neutral feedback to the current
physical Square press. `NativeBridge::controllerInput()` exposes a separate QPC
arrival timestamp and observed-press generation from valid `0x13` input reports,
with a 75 ms lease; the older monitor/UI timestamp remains in its original
uptime-clock domain. Python returns the input identity used for each video
frame. Apollo verifies it before queueing, and the native bridge checks the
expected press generation again before writing. This is an application guard;
it does not change the captured USB envelope, APMG payload, or Titan firmware.
