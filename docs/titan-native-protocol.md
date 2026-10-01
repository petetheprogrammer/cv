# Native Titan Two monitoring

**For implementation and future reuse, start with the [Titan Two USB input protocol reference](titan-two-usb-reference.md).** It contains the complete connection recipe, exact byte offsets, command buffers, control map, executable offline example and verification without Wireshark. This page retains the original implementation evidence and summary.

This records the original controller-monitoring implementation derived from the user's explicitly authorized USB observation on **2026-09-07**. No private application binaries were inspected. The current bridge also supports separately validated [GCV feedback](titan-two-gcv-usb-reference.md) and read-only [slot-directory queries](titan-two-slot-usb-reference.md). There is no generic command sender or native firmware/slot/configuration writer. The input-only implementation history below predates those additions.

## Evidence

The user restarted Windows after installation of Wireshark 4.6.8 and USBPcap 1.5.4.0. Windows hub connection metadata identified Titan Two **2508:0032** at port 8, device address **2**. The attached-device topology mapped it to **USBPcap1**. Capture was restricted to address 2, with all-device capture, new-device capture and descriptor injection disabled.

`artifacts/titan-usb/gtuner-controls-01.pcap` contains actual traffic from before Gtuner IV 1.11.3.1 launched through its normal close. It was recorded through USBPcap's published filter API by `tools/usbpcap-bounded-capture.cpp`; the bounded stop completed gracefully. The file is 25,460,366 bytes. Its SHA-256 is recorded in `tests/fixtures/titan-monitor-input.json`. Raw captures remain ignored local artifacts.

The user supplied repeated Cross presses, right-stick movements, a full-left hold and a partial hold. Those observations establish the Cross field, right-stick X field, signedness and scale. Public Gtuner module constants and PlayStation reference headers corroborate the remaining control indices. These are observations of this device/firmware, not a vendor-supported universal API.

The captured stream contains **21,183** input updates at **100.0036 Hz**. Median interval was approximately **10 ms**, maximum **10.295 ms** in that capture. These timestamps describe USB monitor cadence, not physical-input-to-console latency.

## Observed transport

| Field | Observed value |
|---|---|
| VID/PID | `2508:0032` |
| HID usage page / usage | `ffff` / `0001` |
| Windows input/output report size | 65 bytes including leading report ID `00` |
| USB interrupt endpoints | IN `81`, OUT `02` |
| USB payload size | 64 bytes |
| Payload header byte 0 | Message/command kind |
| Header bytes 1–2 | Big-endian total message payload length |
| Header byte 3 | Zero-based fragment index |
| Remaining bytes | Up to 60 payload bytes per fragment |

Gtuner's startup sent zero-length commands `01`, `02`, `03`, `05`, then `f0`. Input/output/status reporting began immediately after `f0`. Normal Gtuner close sent zero-length `f1` and the reporting stopped. Apollo sends only `f0` to subscribe and `f1` to unsubscribe. Each original output buffer is zero-initialized; bytes outside the zero-length message are zero, never copied from Gtuner's captured buffer padding. None of the other startup requests are replayed.

Independent native runs confirmed that `f0` alone starts valid monitoring after Gtuner has closed, and that disconnect/reconnect works without Gtuner. Apollo uses Windows `ReadFile` with overlapped I/O for input, and `WriteFile` only for those two monitor commands. See Microsoft's [HID report guidance](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/obtaining-hid-reports) and [report-size definition](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidpi/ns-hidpi-_hidp_caps).

## Input decoding

Message kind `13` has 172 payload bytes in fragments 0, 1 and 2. Its controls are signed big-endian 32-bit fixed-point values divided by **65536** to obtain Gtuner percentages. A full digital press is `00 64 00 00`, or 100. The last fragment has 52 meaningful bytes; padding is ignored. Other message kinds, including observed kind `14`, never produce Apollo input.

Indices below are zero based within the reassembled payload:

| Apollo control | Index |
|---|---|
| Cross, Circle, Square, Triangle | 15, 14, 16, 13 |
| L1, R1 | 6, 3 |
| Create/Share, Options | 17, 2 |
| L3, R3 | 8, 5 |
| D-pad Up, Down, Left, Right | 9, 10, 11, 12 |
| PS, Touchpad click | 0, 1 |
| Left stick X/Y | 23, 24 |
| Right stick X/Y | 21, 22 |
| Left/right trigger | 7, 4 |

The decoder requires exact 64-byte reports, the observed message size, ordered fragments, and completion within 5 ms. It validates the first 25 control values before publishing a complete state. Observed endpoint quantization slightly exceeds 100, so values within 0.01 of the nominal endpoints are accepted and clamped when normalized. Substantially out-of-range values, malformed fragments, incomplete messages and old assemblies produce no state. Motion/touch-position/vendor status fields are not interpreted.

## Ownership and recovery

Apollo validates VID/PID and HID capabilities before opening an exclusive read/write handle. Another session holding the interface prevents connection. One worker consumes the reports and publishes a latest-state snapshot under a mutex; the GUI samples it at approximately 60 Hz. It does not queue one UI callback per USB report. Fresh input expires after 250 ms without a valid update. A USB read failure clears live state; a reconnect creates a new worker, queue and decoder. After a long read interruption the HID queue and partial message are discarded.

Disconnect cancels pending reads, sends the observed monitor-stop command with a bounded wait, and closes the handle. This does not neutralize physical controller output: Apollo has no output route. Firmware compatibility beyond the tested Titan revision, device-side behavior after process death, and physical round-trip latency are not established by this monitoring implementation.

## Validation

`native_protocol_tests` checks four hardware-derived input payloads plus explicitly generated malformed/drop/order/expiry cases. Fixture wrappers are test data and cannot feed the live desktop. Native hardware evidence is separate: `native_titan_probe` received **979** valid states at **98.410 Hz**, with no helper and a clean disconnect (`artifacts/titan-usb/native-first.json`). The deployed desktop initially received **949** valid states at **98.015 Hz** and rendered approximately **62.14** updates/s (`artifacts/titan-native-desktop/results.json`). Receive rate and GUI rate measure different stages; neither is an end-to-end latency measurement.

The user confirmed the direct-mode controls looked correct. A subsequent physical PROG cable cycle cleared all six UI readings and live-data status, then restored fresh hardware input after reconnect (`artifacts/titan-native-desktop/recovery-results.json`). Automated UI observation recorded actual changing left-stick values separately; the broader face/stick/trigger check was user-confirmed.

The final deployed build received **956** valid states at **98.749 Hz**, with approximately **62.24** displayed updates/s, fresh input and no helper (`artifacts/titan-native-final/results.json`). A second native client was correctly rejected as busy while the first remained connected (`exclusive-ownership.json`). All seven CTest suites passed in the final build.
