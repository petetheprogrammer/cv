# Titan Two: direct memory-slot directory reads

Verified **2026-09-08** on firmware **1.12.3.1**. Apollo lists stored scripts
through its own Windows HID connection. Gtuner, Wireshark, USBPcap, Python and the
original captures are unnecessary to run this reader. This is an observed
interoperability contract, not a vendor SDK. It does not read bytecode, select a
slot, program a slot, or establish whether removable storage is present.

Runtime selection uses a separate [slot activation command](titan-two-slot-activation.md).

## Request and framing

Use the same exclusive PROG interface as the [controller reader](titan-two-usb-reference.md):
VID `2508`, PID `0032`, usage page `FFFF`, usage `0001`, 65-byte Windows input/output
reports. Reuse the existing USB owner when monitoring runs. Normal initialization
sends the read-only device-information query `01`, then monitor subscription `F0`.

Send one **zero-initialized 65-byte Windows HID report**:

| Windows offset | Value | Meaning |
|---|---|---|
| 0 | `00` | HID report ID |
| 1 | `03` | Directory read |
| 2–3 | `00 00` | Zero request payload length |
| 4 | `00` | Fragment index |
| 5–64 | All zero | Padding |

Equivalent construction: `bytes([0x00, 0x03]) + bytes(63)`. Send the full report
with the existing overlapped HID writer. Captured vendor padding contained stale
buffer data; do not replay anything outside the declared payload.

Remove the leading Windows report ID from each received packet. The remaining
64 USB bytes use this framing:

| USB offset | Meaning |
|---|---|
| 0 | Response kind `03` |
| 1–2 | Total payload length, unsigned big endian |
| 3 | Fragment index, starting at zero |
| 4–63 | Up to 60 payload bytes |

Each fragment repeats the length. Concatenate useful bytes in order, trimming the
last fragment to the declared length. Other input/output/GCV/runtime packets may
interleave and belong to their separate decoders. Saved observations include a
50-byte one-fragment directory and a 113-byte two-fragment directory. There is no
request transaction identifier in this observed format; allow only one
outstanding directory request.

## Record format

The payload contains **nine records, ordered by slot number**, without an extra
prefix or trailing declared bytes. Each begins with:

| Relative offset | Size | Meaning |
|---|---|---|
| 0 | 1 | Slot number, 1–9 |
| 1 | 1 | Observed content form: `00` absent, `01` script |
| 2 | 1 | `00` in the supported forms |

An absent record consists of those three bytes. For example, `04 00 00` means no
content was reported for slot 4. It **does not distinguish an empty SD slot from
unavailable storage**. Apollo displays **No script** and does not use this to
authorize programming.

For a script record (`01 00`), continue with four opaque bytes, a NUL-terminated
title, one major-version byte, one minor-version byte, and a NUL-terminated author.
Then the next slot record begins. The four opaque bytes are not interpreted as a
date, checksum or storage capability.

Apollo accepts nonempty, valid UTF-8 titles/authors of at most 255 bytes each,
rejecting control characters and malformed text. Unknown secondary forms,
duplicate/reordered slots, truncated fields, or extra declared bytes reject the
entire directory. Translator-bearing formats remain unverified.

The active slot comes separately from passive message kind `11`; see
[runtime metadata](titan-two-gcv-usb-reference.md#active-script-metadata-observed-after-subscription).
Directory reads do not select a slot. Stored metadata may differ from a loaded
runtime after programming; neither source establishes bytecode identity.

## Implementation and lifetime

[slot_protocol.h](../src/titan/slot_protocol.h) and
[slot_protocol.cpp](../src/titan/slot_protocol.cpp) build the request and validate
the response. Assembly uses a fixed 4,096-byte buffer and a 100 ms deadline.
[NativeBridge](../src/titan/native_bridge.cpp) performs the read on its existing
HID thread, with one coalesced request and priority for queued GCV feedback.

A directory transaction expires after one second. Incomplete/unsupported replies
produce a retry message rather than guessed entries or a Gtuner fallback. The
snapshot expires after 60 seconds and clears on disconnect. The desktop renews
it automatically after 45 seconds, keeping the verified rows visible while
the new response arrives. The response timestamp is not extended by a pending
read, and activation waits until that read completes. Missing or failed lists
retry after five seconds, with no overlapping read or activation transaction.
Actual errors or an expired snapshot still clear unverified entries.
**Refresh slots** remains available for an immediate read and can connect a
disconnected Titan. Directory refresh does not stop CV, toggle aiming, change
the active slot, or reopen the existing HID connection. Disconnect and importer
maintenance cancel background refresh intent.

Native directory data is for display. It never generates programming fingerprints
or establishes writable storage. GPC compilation/installation now use the [independent Apollo toolchain](titan-independent-toolchain.md)
and its separate fresh native pre-install inspection. An occupied
native result also vetoes an older empty-slot inspection in the UI.

## Evidence and reproduction

Preserve [titan-slot-directory.json](../tests/fixtures/titan-slot-directory.json)
with the decoder. It contains sanitized hardware-derived payloads, USB fragments,
expected titles, frame numbers and capture hashes:

| Capture | Response frames | Installed scripts |
|---|---|---|
| `gtuner-controls-01.pcap` | 37 | Creative GPC |
| `startup-wire-01.pcap` | 47, 49 | Creative GPC; Apollo Import Probe; Apollo GCV Probe |

An independent native test then read **Creative GPC**, **Apollo Import Probe** and
**Apollo Green Meter** from slots 1–3. The changed slot-3 title shows that the
native results came from the current device, not the old fixture. Three queries
completed in **0.5435, 0.8358 and 0.5080 ms**, from native submission to complete
decoded response. Input continued at approximately **99.26 states/s**, with the
active slot/script unchanged. These measurements exclude UI presentation and are
not gameplay-latency guarantees. Receipt: `artifacts/native-slots/direct-first.json`.

Run CTest's `slot_protocol` test for offline coverage. For an explicit read-only
device check, close/disconnect the current USB owner, then run:

```powershell
./build/native_slot_probe.exe artifacts/native-slots/new-direct-check.json
```

The output path must be new. The probe reads three times, records input progress
and active identity, then disconnects. It has no slot-writing, slot-selection or
controller-output operation. Reconnect Apollo afterward. Other firmware and
translator-bearing records need separate validation.
