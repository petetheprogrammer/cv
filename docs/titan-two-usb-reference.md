# Titan Two USB input protocol reference

**Revision 1.0 — 2026-09-07. Tested on Windows with Titan Two firmware 1.12.3.1.**

This is the implementation reference for Apollo's working direct Titan Two input reader. It preserves device identification, commands, packet framing, control offsets, numeric decoding and recovery. **Gtuner, Wireshark, USBPcap, the original capture and this conversation are unnecessary for implementing the documented reader.**

The Titan-specific contract was established through user-authorized traffic observation and independent hardware tests with Gtuner closed. It is an observed interoperability contract for the tested firmware, not a vendor-issued SDK. It covers controller input monitoring through **PROG**, not physical output, firmware/slot programming or authentication.

## Contents

- [Quick recipe](#quick-recipe)
- [Device discovery and opening](#device-discovery-and-opening)
- [Exact start and stop commands](#exact-start-and-stop-commands)
- [Packet framing and reassembly](#packet-framing-and-reassembly)
- [Numeric decoding](#numeric-decoding)
- [Complete control map](#complete-control-map)
- [Worked examples](#worked-examples)
- [Reader lifecycle and timing](#reader-lifecycle-and-timing)
- [Verification without Wireshark](#verification-without-wireshark)
- [Troubleshooting](#troubleshooting)
- [Evidence and preservation](#evidence-and-preservation)

## Quick recipe

1. Connect the Titan's **PROG** port to the PC and the controller to the Titan.
2. Find HID VID `0x2508`, PID `0x0032`, usage page `0xFFFF`, usage `0x0001`, with 65-byte Windows input and output reports.
3. Open that HID interface exclusively for read/write with overlapped I/O. Disconnect other applications using PROG first.
4. Flush queued HID input. Write **65 zero-filled bytes with byte 1 set to `0xF0`**; byte 0 remains the zero report ID.
5. Read 65-byte Windows HID reports continuously. Check/remove the zero report ID. Assemble `0x13` fragments 0, 1 and 2 into **172 payload bytes**.
6. Decode controls as **signed big-endian 32-bit integers / 65536**, then divide those percentages by 100. Publish only complete validated states.
7. On shutdown, cancel/complete pending reads, write the same zero-filled buffer with byte 1 set to **`0xF1`**, then close the handle. Revoke stale/disconnected readings.

Working source: [Windows transport](../src/titan/native_bridge.cpp), [decoder](../src/titan/native_protocol.cpp). A runnable [Python decoding example](examples/titan_monitor_decode.py) needs only the standard library and saved input fixtures; it performs no USB I/O.

## Device discovery and opening

| Property | Verified value |
|---|---|
| Physical Titan port | PROG |
| Vendor ID | `0x2508` / 9480 decimal |
| Product ID | `0x0032` / 50 decimal |
| HID usage page / usage | `0xFFFF` / `0x0001` |
| Windows input / output report lengths | 65 bytes each, including report ID |
| Windows report ID | `0x00` |
| Feature report length observed | 0; feature reports are unused |
| USB interrupt IN endpoint observed | `0x81`, 64-byte packets |
| USB interrupt OUT endpoint observed | `0x02`, 64-byte packets |

Do not hard-code bus numbers, USBPcap interfaces, USB device addresses, serials or machine-specific HID paths. Those capture-time identifiers can change on reconnect. Re-enumerate and select by identity/capabilities. Apollo refuses multiple matching Titans rather than choosing arbitrarily.

Windows enumeration uses `HidD_GetHidGuid`, `SetupDiGetClassDevsW`, `SetupDiEnumDeviceInterfaces` and `SetupDiGetDeviceInterfaceDetailW`. Open a temporary descriptor handle with zero requested access and `FILE_SHARE_READ | FILE_SHARE_WRITE`. Match `HidD_GetAttributes`, then use `HidD_GetPreparsedData` / `HidP_GetCaps` to verify capabilities. Free preparsed data and close the temporary handle.

The report handle is opened as follows:

```cpp
HANDLE device = CreateFileW(
    selectedHidPath.c_str(),
    GENERIC_READ | GENERIC_WRITE,
    0,                         // Apollo's exclusive sharing policy.
    nullptr,
    OPEN_EXISTING,
    FILE_FLAG_OVERLAPPED,
    nullptr);
// Check INVALID_HANDLE_VALUE before using device.
```

Apollo uses Windows' existing HID stack and links `setupapi` and `hid`. No administrator access, USBPcap handle, WinUSB/libusb replacement driver or vendor DLL is needed. Windows HID routes `ReadFile` and `WriteFile` to the endpoints; endpoint numbers are not arguments to these calls.

The 65-byte buffer convention here is specifically Windows HID. Windows lengths include the report-ID byte, including zero for an unnumbered report. Other libraries/platforms may expose it differently; check their API before adapting these offsets. [Microsoft HIDP_CAPS reference](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidpi/ns-hidpi-_hidp_caps)

## Exact start and stop commands

| Purpose | Titan kind | Message payload length | Windows buffer |
|---|---|---|---|
| Start monitoring | `0xF0` | 0 | 65 zero bytes; set byte 1 to `F0` |
| Stop monitoring | `0xF1` | 0 | 65 zero bytes; set byte 1 to `F1` |

Exact construction, without sending anything:

```python
start_monitor = bytes([0x00, 0xF0]) + bytes(63)
stop_monitor = bytes([0x00, 0xF1]) + bytes(63)
assert len(start_monitor) == len(stop_monitor) == 65
```

Windows prefix: `00 F0 00 00 00 ...`. Wire prefix: `F0 00 00 00 ...`. The first Windows byte is the HID ID; the four-byte Titan header is kind, two zero length bytes, then zero fragment index. All remaining bytes are zero padding. The stop command changes only `F0` to `F1`.

Use overlapped `WriteFile` and check successful completion plus **65 bytes written**. Apollo gives command completion 500 ms, then cancels/completes a pending operation. Successful writing alone does not establish live input: wait for a complete validated `0x13` message. The reader requires no separate acknowledgment and does not resend `F0` for every sample.

The original input-only probe worked with `F0` alone after Gtuner closed and in the tested PROG reconnect lifecycle. The current bridge first sends the separately validated read-only `01` device-information query, as documented in the [GCV initialization reference](titan-two-gcv-usb-reference.md), and supports the read-only `03` [slot-directory query](titan-two-slot-usb-reference.md). Captured startup commands `02` and `05` remain unnecessary and are not replayed. Never copy Gtuner's captured padding. Zero initialization follows Microsoft's [HID initialization guidance](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/initializing-hid-reports).

## Packet framing and reassembly

All offsets below are **zero based and decimal** unless written with `0x`. Packet byte values are hexadecimal.

| Layer | Size | Contents |
|---|---|---|
| Windows HID report | 65 bytes | Zero report ID plus one Titan packet |
| Titan packet / USB payload | 64 bytes | Four-byte header plus up to 60 message bytes |
| Reassembled input payload | 172 bytes | Meaningful message data, with no IDs, headers or padding |

### Header offsets

| Field | Titan packet offset | Windows HID offset | Size | Interpretation |
|---|---:|---:|---:|---|
| HID report ID | Not present | 0 | 1 | `00` |
| Message kind | 0 | 1 | 1 | `13` for input consumed by Apollo |
| Total message length | 1 | 2 | 2 | Big-endian `00 AC` = 172 |
| Fragment index | 3 | 4 | 1 | `00`, `01`, `02` |
| Fragment data | 4 | 5 | Up to 60 | Copy only meaningful bytes |

```text
USB payloads:
13 00 AC 00  [first 60 input bytes]
13 00 AC 01  [next 60 input bytes]
13 00 AC 02  [last 52 input bytes] [8 padding bytes]

Windows adds a leading 00 report ID to EACH packet.
```

The length is the whole message payload length, not one packet or the Windows buffer length. The fragment index is not a state sequence counter. No checksum field is verified or required by this implemented subset.

### Copy ranges

| Fragment | Reassembled destination | Meaningful bytes | Titan packet offsets copied |
|---:|---|---:|---|
| 0 | 0–59 | 60 | 4–63 |
| 1 | 60–119 | 60 | 4–63 |
| 2 | 120–171 | 52 | 4–55 |

Destination offset is `60 * fragment`; copy count is `min(60, 172 - destination)`. Ignore offsets 56–63 of packet 2. Never decode padding as controls.

Validate/reassemble in this order:

1. Require a 65-byte Windows report and zero HID ID, then remove that one byte. A malformed report clears partial assembly.
2. Ignore kinds other than `0x13`.
3. Require `00 AC` and fragment index 0–2; otherwise clear assembly.
4. Fragment 0 starts/restarts assembly and records host monotonic time.
5. Require the next expected fragment. Complete within 5 ms of fragment 0; missing/misordered/repeated nonzero fragments, backward time or expiry discard the partial state.
6. Only after fragment 2, validate all required control values and publish one state. Reset assembly for the next message.

**The 5 ms assembly limit is Apollo policy, not a wire field or firmware timeout.** It is shorter than the observed 10 ms update period to reduce mixing fragments from different updates after loss. Host scheduling delays can consequently drop updates. Do not simply concatenate any three reports.

### Other observed messages

| Kind | Payload length | Treatment |
|---|---:|---|
| `0x13` | 172 | Validated controller input |
| `0x14` | 172 | Companion stream consistent with output monitoring; native input reader leaves it unused |
| `0x15` | 80 | Companion telemetry; opaque |
| `0x11` | 26 | Seen near startup; opaque |
| `0x12` | 24 | Seen near startup; opaque |

Unsupported kinds never produce input or refresh its freshness. Three `0x13` packets represent **one input update**, regardless of companion traffic.

## Numeric decoding

Field index `i` starts at **reassembled payload offset `4 * i`**:

```python
raw = int.from_bytes(payload[4 * i:4 * i + 4], "big", signed=True)
percent = raw / 65536.0
normalized = percent / 100.0
```

This is signed fixed-point with 16 fractional bits. It is not an IEEE float, little-endian number, one percentage byte or a 0–255 raw controller stick value.

Arithmetic illustrations (actual capture examples follow later):

| Four bytes | Signed integer | Percentage | Normalized |
|---|---:|---:|---:|
| `00 00 00 00` | 0 | 0 | 0 |
| `00 64 00 00` | 6553600 | 100 | 1 |
| `FF 9C 00 00` | -6553600 | -100 | -1 |
| `00 32 00 00` | 3276800 | 50 | 0.5 |
| `FF CE 00 00` | -3276800 | -50 | -0.5 |
| `00 00 80 00` | 32768 | 0.5 | 0.005 |

Apollo range-checks indices **0–24**, the first 100 bytes. Indices 0–20 accept percentages `[-0.01, 100.01]`; sticks 21–24 accept `[-100.01, 100.01]`. Reject the whole state if a value is outside these ranges. The small tolerance preserves observed endpoint quantization slightly exceeding 100.

Mapped digital buttons are pressed when their value exceeds zero. Normalize/clamp sticks to `[-1, 1]` and triggers to `[0, 1]`. Negative Y is up. No dead zone, smoothing, inversion or calibration is added: small real stick drift stays visible.

Bytes **100–171** remain opaque to the native input reader. Do not assume all 172 bytes represent 43 verified controls; extra motion/touch/trailing fields are outside this established mapping.

## Complete control map

Public `BUTTON_n` names are one based; wire field indices are zero based. Order agrees with Gtuner's public identifiers and PlayStation headers. Cross/right-X were isolated during capture; broader direct-mode controls were user-confirmed. Every mapping row has not been isolated in its own capture.

### Digital controls

| Apollo control | Public GPC identifier | Field index | Payload byte offset | Apollo mask bit |
|---|---|---:|---:|---:|
| Cross / South | `BUTTON_16` | 15 | 60 | 0 |
| Circle / East | `BUTTON_15` | 14 | 56 | 1 |
| Square / West | `BUTTON_17` | 16 | 64 | 2 |
| Triangle / North | `BUTTON_14` | 13 | 52 | 3 |
| L1 | `BUTTON_7` | 6 | 24 | 4 |
| R1 | `BUTTON_4` | 3 | 12 | 5 |
| Create / Share | `BUTTON_18` | 17 | 68 | 6 |
| Options | `BUTTON_3` | 2 | 8 | 7 |
| L3 | `BUTTON_9` | 8 | 32 | 8 |
| R3 | `BUTTON_6` | 5 | 20 | 9 |
| Up | `BUTTON_10` | 9 | 36 | 10 |
| Down | `BUTTON_11` | 10 | 40 | 11 |
| Left | `BUTTON_12` | 11 | 44 | 12 |
| Right | `BUTTON_13` | 12 | 48 | 13 |
| PS / Home | `BUTTON_1` | 0 | 0 | 14 |
| Touchpad click | `BUTTON_2` | 1 | 4 | 15 |

Set bit `b` with `mask |= 1 << b` when its field is positive. Finger contact is distinct from touchpad click. Fields 18–20 are range-validated but not exposed in Apollo's button mask.

### Analog controls

| Apollo control | Public GPC identifier | Field index | Payload byte offset | Destination |
|---|---|---:|---:|---|
| Left stick X | `STICK_2_X` | 23 | 92 | `sticks[0]` |
| Left stick Y | `STICK_2_Y` | 24 | 96 | `sticks[1]` |
| Right stick X | `STICK_1_X` | 21 | 84 | `sticks[2]` |
| Right stick Y | `STICK_1_Y` | 22 | 88 | `sticks[3]` |
| Left trigger / L2 | `BUTTON_8` | 7 | 28 | `triggers[0]` |
| Right trigger / R2 | `BUTTON_5` | 4 | 16 | `triggers[1]` |

**GPC stick 1 is right; GPC stick 2 is left.** Triggers are analog despite their `BUTTON_` identifiers.

## Worked examples

### Cross held

The saved `cross_held` payload contains `00 64 00 00` at offsets 60–63: field 15, 100 percent, Apollo mask bit 0. These are the first four data bytes of **fragment 1**:

```text
USB packet prefix:   13 00 AC 01 00 64 00 00 ...
Windows HID prefix:  00 13 00 AC 01 00 64 00 00 ...
```

Cross occupies USB packet offsets **4–7**, or Windows offsets **5–8**, in that fragment. It is not at raw packet offset 60. The ellipsis represents other message bytes; the report is still full length.

### Right stick at its limits

The saved `right_stick_right` payload contains `00 64 00 3E` at offsets 84–87:

```text
signed integer = 6553662
6553662 / 65536 = 100.000946044921875 percent
percent / 100  = 1.0000094604492187
clamp to [-1, 1] -> 1.0
```

This is field 21 in fragment 1. Its within-fragment data offset is `84 - 60 = 24`, giving USB offsets **28–31** or Windows offsets **29–32**.

The saved `right_stick_left` payload contains `FF 9C 00 00` at the same location: -100 percent, normalized -1.0. An unsigned decoder would produce a huge positive number.

### Saved payloads and executable example

[titan-monitor-input.json](../tests/fixtures/titan-monitor-input.json) retains four full real 172-byte input payloads: `released`, `cross_held`, `right_stick_right`, `right_stick_left`. It includes expected observations, provenance and the full capture's SHA-256. The released sample includes real stick drift; it was not replaced with synthetic zeros.

Run the [offline example](examples/titan_monitor_decode.py) from the repository root:

```powershell
python docs/examples/titan_monitor_decode.py
```

It creates explicitly generated packet headers/padding around the preserved payloads, assembles them and checks known Cross/right-X values. It opens no USB device and injects nothing into Apollo. Its reusable functions are `monitor_command`, `decode_input_payload` and `WindowsInputAssembler.accept`. Actual Windows device opening and cancellation remain in the C++ transport.

## Reader lifecycle and timing

Use a dedicated reader worker and a latest-state snapshot. Process each HID read promptly, then issue the next. Use `ReadFile` for streaming instead of repeatedly polling with `HidD_GetInputReport`; Microsoft documents the streaming path and warns about missed reports or unsupported polling with the latter. [Microsoft HID report guidance](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/obtaining-hid-reports)

Language-neutral implementation outline:

```text
enumerate and validate HID collection
open exclusive overlapped handle
flush queued input
write complete 65-byte F0 buffer and check completion
try:
    until stop requested:
        read one 65-byte HID report and complete the operation
        on USB failure: revoke live state and end this connection
        on long read interruption: reset assembly, flush queue, skip old report
        assemble input with host monotonic receive time
        if one complete state passes validation:
            publish latest controls and increment local sequence
finally:
    cancel pending reads and complete their cancellation
    attempt bounded F1 write
    close handle and revoke live state
```

Keep each overlapped operation's event, buffer and `OVERLAPPED` storage alive until completion, including cancellation. A stop write can fail after cable loss; close the handle anyway. Re-enumerate on reconnect. Apollo waits for an explicit reconnect rather than silently attaching to another device.

### Apollo policies versus wire facts

| Setting | Meaning |
|---|---|
| 5 ms assembly limit | Host policy for incomplete input messages |
| More than 250 ms without valid input | Host policy: `status()` returns stale with no usable controller state |
| More than 250 ms between completed reads | Host policy: reset assembly, flush queued input and skip the resumed report |
| 500 ms command wait | Host policy for subscribe/unsubscribe completion |
| 10 ms checks while a read is pending | Stop responsiveness; not a USB polling-rate setting |
| 5 s connection timeout | GUI policy; `NativeBridge` itself does not enforce this startup deadline |
| About 100 input updates/s | Observed Titan monitor cadence, about 10 ms per input message |
| About 98–99 valid states/s | Observed native reader throughput on this PC |
| About 60 displayed updates/s | Independent GUI presentation cadence |

Other message kinds, rejected input and an open handle do not count as fresh data. Presence alone must not enable live readings. The native `connected` flag means the PROG monitor stream supplied valid data; this reader does not independently decode attached-controller-presence status bits.

`ControllerState.sequence` is an Apollo counter advanced only for complete valid input. `timestampNs` is a **host receive timestamp**, derived here from millisecond-resolution `GetTickCount64` multiplied by 1,000,000. Neither is a decoded firmware counter/timestamp. Average receive rate is `(sequence - 1) / seconds_between_first_and_latest_valid_state`.

The GUI samples a mutex-protected latest state rather than queuing a callback per USB packet. Expired input becomes unavailable, not apparently live zeros. The monitor does not guarantee capturing very short presses between updates, measure controller-to-console delay or implement output recovery.

## Verification without Wireshark

### Run Apollo

Open `dist/Apollo/Apollo.exe`, connect PROG and select **Connect Titan**. Direct HID is the default. `--gtuner-helper` explicitly selects the separate legacy route.

### Build and check decoding offline

After the normal Qt/compiler bootstrap, run these from the repository root:

```powershell
cmake --preset windows-local
cmake --build --preset windows-local --target native_protocol_tests native_titan_probe
ctest --preset windows-local -R '^native_protocol$' --output-on-failure
python docs/examples/titan_monitor_decode.py
```

The C++ decoder suite has 57 checks: hardware-derived payloads plus malformed lengths/values, missing/misordered fragments, assembly expiry, recovery, ignored kinds and sequence behavior. No connected Titan or original `.pcap` is needed.

### Optional direct hardware probe

Close/disconnect applications holding PROG first. The probe opens the actual Titan and sends only monitor start/stop commands. It saves actual samples and enables no controller output. Duration is 1–120 seconds; its output directory must exist and its filename must be new.

```powershell
$repoRoot = (Get-Location).Path
$priorPath = $env:PATH
$reportPath = Join-Path $repoRoot ('artifacts/titan-reference-' + [guid]::NewGuid().ToString('N') + '.json')
New-Item -ItemType Directory -Path (Join-Path $repoRoot 'artifacts') -Force | Out-Null
try {
    $env:PATH = "$repoRoot/.deps/Qt/Tools/mingw1310_64/bin;$repoRoot/.deps/Qt/6.10.3/mingw_64/bin;$priorPath"
    & ./build/native_titan_probe.exe 10 $reportPath
    if ($LASTEXITCODE -ne 0) { throw 'Direct Titan probe failed; inspect its JSON detail.' }
    Get-Content -LiteralPath $reportPath -Encoding UTF8
} finally {
    $env:PATH = $priorPath
}
```

Expect `source: "direct Windows HID"`, `freshControllerData: true`, `helperUsed: false`, increasing sequences and `disconnectedCleanly: true`. The measured 98–99 Hz is a comparison, not a fixed pass threshold. Probe snapshots occur about every 100 ms; its receive counter measures validated states consumed by the faster worker.

### Reuse the current C++ reader

[NativeBridge](../src/titan/native_bridge.h) exposes `connect()`, `status()`, `receivedHz()` and `disconnect()`. Create a `QCoreApplication` and use this class as [native-titan-probe.cpp](../tools/native-titan-probe.cpp) does to reuse Windows discovery/I/O. Link the `apollo_titan` CMake target for its Qt/Windows dependencies. A Qt-free port can use the same wire contract, but is not an already-tested artifact.

## Troubleshooting

| Symptom | Check first |
|---|---|
| No matching Titan | PROG cable/port, VID/PID and capabilities; re-enumerate instead of retaining a stale path |
| Busy / access denied | Another Apollo/Gtuner/Helios owns PROG; disconnect that session |
| Writes succeed, no live input | Exact 65-byte F0 buffer, report ID, completion, collection and firmware; wait for input, not an assumed acknowledgment |
| Huge values or wrong direction | Signed big-endian decoding; divide by 65536, then 100 |
| Shifted fields | Remove the HID ID once and every packet header; use reassembled offsets |
| Cross missing | Cross starts fragment 1 at payload offset 60; do not publish fragment 0 alone |
| Sticks swapped | GPC stick 1 is right; stick 2 is left |
| Full stick slightly above 1 | Validate small tolerance, then clamp |
| Frequent incomplete-state drops | Fragment order, `00 AC` length, 5 ms assembly policy and host scheduling |
| Hundreds of packets but about 100 inputs/s | Count completed `0x13` messages, not fragments or companion traffic |
| Old values after disconnect | Revoke state, expire freshness, cancel reads and reset assembly/queue |
| Offline example passes but probe fails | Offline decoding does not test device availability or ownership; inspect probe detail |

Use saved fixtures, the reader and the ordinary hardware probe before considering another capture. A new capture is an investigation option if a different firmware/device demonstrably changes the contract; it is not routine setup or reconnection work.

## Evidence and preservation

### Verified observations

On 2026-09-07 a device-restricted capture recorded Gtuner IV 1.11.3.1 startup, user-operated controls and normal close against Titan Two firmware **1.12.3.1**. Windows hub metadata and topology selected USBPcap1 / bus 1 / device address 2 for that session. All-device capture, new-device capture and descriptor injection were disabled. No private application binary was inspected.

The capture contains **21,183** input updates at **100.0036 Hz**, median interval about 10 ms, maximum 10.295 ms. Subsequent native runs required no Gtuner/Python host:

| Check | Result |
|---|---|
| First standalone native read | 979 valid states, 98.410 Hz, clean disconnect |
| Final deployed desktop | 956 valid states, 98.749 Hz; about 62.24 displayed updates/s |
| User control check | Direct display confirmed correct after requested face/stick/trigger checks |
| Independent UI observation | Changing physical left-stick values; broader confirmation supplied by the user |
| Physical PROG cable cycle | Six axes cleared on loss; live input returned after explicit reconnect |
| Second native client | Rejected as busy while the first remained connected |

Other firmware revisions, non-Windows HID wrappers, opaque messages, factory-reset/full-power-cycle combinations and behavior after abrupt process death have not all been established. A working monitor connection is not evidence of controller-output forwarding.

### Files to preserve

Keep these source-tree files together in the project's backup/version history. They live outside ignored build/capture directories and explain the implemented reader without a new capture:

| File | Purpose |
|---|---|
| [This reference](titan-two-usb-reference.md) | Standalone wire contract, offsets and lifecycle |
| [Offline Python example](examples/titan_monitor_decode.py) | Executable reassembly/decoding explanation |
| [Saved input payloads](../tests/fixtures/titan-monitor-input.json) | Four real samples, expected observations and capture hash |
| [Decoder header](../src/titan/native_protocol.h) / [implementation](../src/titan/native_protocol.cpp) | Working fixed-buffer decoder |
| [Native bridge header](../src/titan/native_bridge.h) / [implementation](../src/titan/native_bridge.cpp) | Working Windows discovery, commands, reads and cleanup |
| [Controller model](../src/core/controller_state.h) | Axis ordering and button mask |
| [Shared bridge header](../src/titan/bridge.h) / [implementation](../src/titan/bridge.cpp) | Status types and monotonic clock used by the native class |
| [Decoder tests](../tests/unit/native_protocol_tests.cpp) / [hardware probe](../tools/native-titan-probe.cpp) | Offline regression checks and live verification |
| [CMake targets](../CMakeLists.txt) / [Windows preset](../CMakePresets.json) | Rebuild/link configuration; bootstrap in [README](../README.md) |

Raw capture/run artifacts are additional local evidence, ignored by Git and unnecessary for the reference example or decoder tests:

```text
artifacts/titan-usb/gtuner-controls-01.pcap
    size:   25460366 bytes
    SHA256: e5a2a27729e85cc7865862e893b5a8ef0600c4b8f99d2c34856ca0b62b294ba5
artifacts/titan-usb/native-first.json
artifacts/titan-native-final/results.json
artifacts/titan-native-final/exclusive-ownership.json
artifacts/titan-native-desktop/recovery-results.json
```

[Implementation history](titan-native-protocol.md) and the original [capture workflow](titan-usb-capture.md) are supplementary. Update this reference and its saved examples when changing decoder assumptions or validating another firmware revision.
