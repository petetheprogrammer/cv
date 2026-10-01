# Titan Two internal-slot programming reference

Observed **2026-10-01** on Titan Two PROG, firmware **1.12.3.1**, VID `2508`, PID
`0032`, HID usage page `ffff`, usage `1`, 65-byte Windows reports. The user
authorized temporarily replacing **slot 3** with original pass-through source
and restoring Auto Swing. Gtuner public UI supplied the initial reference write;
subsequent probe installation and restoration used Apollo alone.

## Connection and preflight

Use the same exclusive HID interface as [monitoring](titan-two-usb-reference.md).
Flush stale reports, issue zero-payload `01`, and require the observed 34-byte
identity response beginning `01 0c 03 01`. The full identity is hashed into a
device fingerprint, without printing its raw identity. Subscribe with `f0`,
query directory `03`, and parse the complete [directory](titan-two-slot-usb-reference.md).
Unsubscribe with `f1` on exit. No output-protocol or firmware command is needed.

## Programming message

| Windows HID buffer offset | Meaning |
|---:|---|
| 0 | Report ID, zero (not part of the captured 64-byte USB payload) |
| 1 | Kind `30` |
| 2–3 | Total logical payload length, unsigned big endian |
| 4 | Fragment index, starting at zero |
| 5–64 | Up to 60 bytes of logical payload; zero-pad the final report |

The logical payload is **one slot byte followed by the complete GBC image**.
Every fragment repeats the *total* payload length. Only internal slot values
1–3 are enabled in the implementation; 3 was exercised on hardware.

The captured pass-through probe was a 38-byte image. The USB report started:

```text
30 00 27 00 03 10 00 24 6a be 82 f6 41 70 6f ...
^^ length=39 ^  ^  \------ GBC bytes, including metadata stamp ------
kind          slot
```

Capture frame 6091 is the reference write. Frames 6191/6193 contain the new
directory. `programming-events.json` and `programming-reference.pcap` in
`artifacts/titan-independent-20261001` retain the local evidence. Ignore bytes
beyond declared payload length in reference captures; Apollo zeroes that padding.

## Image envelope

For the observed programs: byte `10` plus a two-byte big-endian address jumps
over metadata and constant data to startup code. At offset 3 are four metadata
stamp bytes, UTF-8 title + NUL, major/minor bytes, then UTF-8 author + NUL.
Optional constant data follows before the entry point. Apollo's reproducible
stamp of zero was accepted in both independent hardware writes. The remaining
image is VM bytecode, not source text. See the independent compiler and golden
fixtures; an envelope check is not a general bytecode validator.

## Confirmation and failure handling

There is no separately established write ACK in this capture. Apollo waits for
the updated `03` directory, compares exact new metadata and all untouched slot
records, then queries `03` again and requires the same directory. This proves
reported metadata persistence, **not executable readback or end-to-end gameplay**.
The standalone writer does not select the newly installed slot. The desktop
can subsequently reload a replaced active slot using its separately verified
[activation protocol](titan-two-slot-activation.md).

Each HID write has a 500 ms wait, the report batch a 3-second budget, the initial
directory a 2-second budget, installation confirmation 3 seconds and final query
2 seconds. Failed overlapped operations are cancelled/drained; device-driver
teardown can still affect wall time. Never kill a writer or automatically resend
an uncertain transaction. A changed device/slot fingerprint, unsupported
firmware, translator entry, changed artifact or invalid envelope stops preflight.

Implementation: `src/titan/program_protocol.*`, `tools/native-titan-program.cpp`,
`tools/titan/import_gpc.py`. Offline `program_protocol` tests cover the observed
header, all four receiver images, report reassembly, padding and rejected inputs.
Preserve these fixtures; another Wireshark session is unnecessary for this
tested path. Different firmware, SD programming or new language instructions
need their own evidence and regression tests.
