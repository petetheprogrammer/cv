# Titan Two integration boundary

Research date: **2026-09-07**. Apollo can independently discover the connected Titan Two and expose its public Windows descriptors. A direct Titan Two host protocol suitable for reading controller state and sending transformed state has **not been established from the official documentation reviewed**. Physical output remains unavailable in Apollo; this is an explicit capability boundary, not a connection failure hidden behind a generic connected status.

## Documented facts

| Topic | Officially documented behavior | Apollo consequence |
|---|---|---|
| PC connection | `PROG` connects to a computer for Gtuner IV; `OUTPUT` connects to the console. Normal/bootloader product IDs are `2508:0032` and `2508:8032`. | Identify the current normal-mode USB device without sending Titan application commands. Presence alone is not a live controller-state connection. [Device guide](https://www.consoletuner.com/wiki/doku.php?id=t2) |
| Gtuner IV | Official software handles programming, configuration, updates, and scripts. | Document the vendor-owned operational path. Do not load Gtuner or Helios private binaries into Apollo. [Titan Two downloads](https://www.consoletuner.com/titan-two-downloads/) |
| KMG Capture | Gtuner IV receives selected PC keyboard/mouse/game-device input over the PROG path while OUTPUT goes to the gaming system. Captured devices cannot serve as the console authentication controller. | A supported vendor workflow exists for PC input; it is not a published direct Apollo host API or proof of a round trip from the user's Titan-attached controller. [KMG Capture guide](https://www.consoletuner.com/wiki/index.php?id=t2%3Ausage_guides%3Acontrollers%3Akmgcapture) |
| GCV feedback | `gcv_ready()` observes updates from Gtuner's computer-vision script; `gcv_read()` reads its feedback array, up to 255 bytes, with documented scalar representations. | A vendor-hosted feedback boundary exists. An independently designed adapter could be evaluated later, but it requires a verified supported entrypoint, latency tests, and device-side watchdog semantics. The documentation does not provide a general external USB packet schema. [gcv_ready](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agcv_ready), [gcv_read](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_read) |
| Computer output | Titan OUTPUT can present a controller/HID device to a PC; the computer guide describes an Xbox 360 output configuration. | This may permit ordinary Windows controller input in a different wiring configuration. It does not preserve simultaneous OUTPUT-to-PlayStation wiring and would require the user's hardware/configuration decision. [Computer guide](https://www.consoletuner.com/wiki/doku.php?id=t2%3Ausage_guides%3Asystems%3Acomputers) |
| Published Device API | The official `gcapi.h` / `gcdapi.dll` Device API page explicitly describes **Titan One**. | Do not assume the API supports Titan Two, copy its command payloads, or substitute its DLL as a Titan Two implementation. [Device API](https://www.consoletuner.com/kbase/device_api.htm) |

The official pages reviewed are the device guide, Titan Two downloads/changelog, KMG guide, computer usage guide, GCV functions, and Device API. Searches of ConsoleTuner documentation for a Titan Two SDK/direct host API did not establish an applicable published contract. This is a scoped research result, not a claim that no vendor or licensed partner interface exists. Some wiki pages returned HTTP 403 to direct retrieval; publicly indexed official page content was available for the cited facts. No access restriction was bypassed.

## Exact missing contract

Windows identifies a vendor-defined HID collection at `2508:0032`, usage `FFFF:0001`, with 65-byte input/output report buffers, plus 64-byte interrupt endpoints. These descriptors do not specify:

- Report IDs, request/response framing, commands, field offsets, checksums, or version negotiation.
- A documented controller-state subscription, timestamp domain, source cadence, or ownership rules when another host application is connected.
- Output enable/disable commands, acknowledgements, watchdog timeout, stale-command behavior, or neutral/passthrough guarantees on PC failure.
- Port identities, downstream VID/PID queries, authentication state, memory-slot operations, or persistent-setting commands for third-party hosts.

Apollo will not infer these from the reference application's binaries, network/device traffic, private headers, or protected configuration. A working reference bridge proves observable capability; it does not provide Apollo an authorized protocol specification.

## Independent Apollo interfaces and lifecycle

Device discovery returns sanitized descriptor records only. A future `TitanTransport` owns asynchronous I/O and cancellation outside the real-time processing thread. A separate protocol codec validates bounded packets against an official versioned contract. Normalization converts supported controller fields to Apollo's controller-state model, while the bridge owns lifecycle, reconnect policy, and output permissions. Persistent memory/slot operations are a separate optional service; they have no implementation until the public API and user authorization cover them.

The initial physical lifecycle is `Not present -> Present, discovery only -> Unsupported host protocol`. A simulated transport can independently support `Disconnected -> Connecting -> Ready -> Output enabled -> Faulted`, allowing neutral-output, stale-input, queue-overflow, disconnect, and stop-all tests without hardware writes. The UI must distinguish simulated readiness, USB presence, actual transport connection, and physical output enabled.

Before any physical-output implementation is enabled, tests must establish bounded queues and scheduling, neutral or configured passthrough recovery, disconnect handling, malformed-data rejection, a watchdog, and a prominent stop-all control. Physical output requires explicit user enablement and a supported device-side fail-safe. A stop-all button cannot promise to neutralize a physical device after cable loss unless that behavior is independently verified.

## Supported alternatives to evaluate

1. **Vendor-provided Titan Two SDK/documentation.** Obtain public or appropriately licensed host documentation and distribution rights, then build a separate transport against that contract. No vendor contact or account creation has been performed.
2. **Gtuner IV hosted integration.** Evaluate a documented GCV or KMG bridge that stays within the vendor's supported host, with an original Apollo IPC protocol. This is a candidate design, not shipped functionality; controller return-path availability and timing remain to be verified.
3. **Windows controller input with changed wiring.** Read a standard controller endpoint when Titan OUTPUT is connected to the PC, or connect a controller directly to the PC and evaluate the documented KMG path. Both differ from the current workflow and require a user decision before reconfiguration.
4. **Simulation.** Continue the full normalized controller graph, ACL semantics, diagnostics, plugin lifecycle, and recovery testing while the physical protocol remains unverified.

No firmware flash, memory-slot write, persistent configuration change, undocumented USB request, physical controller-output command, or physical reconnection is part of the current implementation.
