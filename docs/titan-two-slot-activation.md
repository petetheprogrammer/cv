# Titan Two: activating a stored memory slot

Verified vendor operation on firmware 1.12.3.1, Gtuner IV 1.11.3.1. This changes
the running slot; it does not compile, install, erase or copy stored scripts.

Use Apollo's existing exclusive PROG HID owner (VID 2508, PID 0032, usage
FFFF/0001, 65-byte Windows reports). Do not open a competing device handle.

| Windows report offset | Value | Meaning |
|---|---|---|
| 0 | 00 | HID report ID |
| 1 | A0 | Runtime control command |
| 2–3 | 00 02 | Two-byte payload length, big endian |
| 4 | 00 | Fragment index |
| 5 | 03 | Select stored memory slot |
| 6 | 01–09 | One-based slot number |
| 7–64 | 00 | Zero padding |

Example for slot 2: `00 A0 00 02 00 03 02`, padded with 58 zero bytes.
The observed operations selected slots 2, 3 and 1, with the Device Monitor
reporting the corresponding installed script after each action. The outbound
reports were observed at Gtuner's Windows `NtWriteFile` boundary, filtering
65-byte writes to handles whose HID attributes identified this Titan. This was
a bounded, local development trace; no vendor instructions or bytecode were
copied. Trace evidence: `artifacts/slot-activation/vendor-writes-v2.jsonl`.
The USBPcap attempt could not open its driver in this session and captured no data.

Apollo sends only this specific command through `NativeBridge::activateSlot`.
It requires live native input and a directory less than 60 seconds old containing
an installed script in the requested slot. Empty/unavailable, disconnected,
out-of-range and already-pending requests cannot queue a future switch.
The desktop refreshes the directory after 45 seconds without clearing visible
rows. Double-click activation waits for an in-flight directory read to complete;
cached display data never extends the 60-second activation requirement.
Slots 4–9 are guarded by reported installation; this session verified only 1–3.

A completed HID write means the command was sent, not that the slot loaded.
After sending, Apollo waits up to two seconds for the passive kind `11` runtime
identity report to match the installed slot, script title, version and author.
An old runtime in the same slot cannot confirm a new installation. Only that report updates the Active
indicator. A timeout shows an error without automatically retrying. Disconnect
discards pending activation. Apollo never replays it on reconnect.

Double-clicking any cell in an installed row invokes this operation. A single
click only selects the row. Double-clicking the already-active slot reloads its
installed script. Switching disables all automated controller output, clears queued feedback and rejects new feedback
while activation is pending. Capture continues independently.

After verified programming of the active slot, Apollo waits for the importer to
exit, reconnects, reads a fresh directory, and activates that slot once. The new
directory must match the installed title/version. Failed or unverified installs,
changed contents, choosing another active slot, or an eight-second handoff timeout
cancel this automatic step. No later refresh replays it. Installing into another
slot does not switch the currently running script. Activation does not enable
Auto-fishing or other automation; enable the selected script's control afterward.

This handoff fixes a hardware-observed case where slot 3 reported **Apollo Fishing
v1.00** in flash while the passive runtime still reported **Apollo Auto Swing
v1.01**. Merely reconnecting PROG did not reload it. Activating slot 3 changed the
runtime to Fishing and made the fishing toggle available without reflashing.

Implementation: `src/titan/slot_protocol.cpp`, `src/titan/native_bridge.cpp`,
`src/app/titan_slots_window.cpp`, `src/app/main.cpp`.
The user verified the deployed Apollo double-click on slot 2: the physical Titan
display changed to 2 and Apollo marked the row Active, with Gtuner closed.
Five relevant offline suites passed (`build/slot-activation-tests.xml`).
Related references: [directory reads](titan-two-slot-usb-reference.md) and
[controller/runtime metadata](titan-two-usb-reference.md).
