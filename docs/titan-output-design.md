# Titan Two output and reusable scripts

Research date: **2026-09-07**. This document records the original output proposal.
The first implementation now uses [verified native GCV delivery](titan-two-gcv-usb-reference.md)
and an opt-in [Square-release receiver](apollo-green-meter.md), installed in slot 3.
Broader output modules below remain proposals. Live shot timing is a separate
validation step; transport acknowledgements do not establish gameplay accuracy.
This document separates vendor documentation, measured behavior, and proposed
engineering decisions, and complements the [USB input reference](titan-two-usb-reference.md).

## Recommendation

Build a single **Titan Output** component that all Apollo processing profiles and future scripting runtimes share. Keep the native connection independent of Gtuner at runtime. Reuse the existing Titan/P5 General console connection. Establish the native output transport and its failure behavior before promising a particular GPC integration.

Investigate the documented **KMG controller-output function** as one native transport candidate, and **GCV feedback into an original GPC2 receiver** as another. KMG may avoid installing a receiver script; GCV gives us a place to implement a device-side lease and explicit control ownership. Public documentation establishes these functions, but neither establishes the native USB write contract Apollo needs. Select the carrier only after confirming delivery, merge behavior, and recovery on the attached device.

For many scripts, use a shared processing API and profile format. A PC script should submit a bounded control patch to Apollo, not open the Titan, choose a memory slot, or implement USB. Simple timing-sensitive transforms can optionally run in GPC2 on the device. The original PC scripting language, ACL, remains a separate future runtime; this work does not require building that compiler first.

## What is established

| Layer | Evidence | Practical consequence |
|---|---|---|
| Apollo native input | Actual Titan firmware 1.12.3.1; approximately 98 updates/s; user control verification and PROG cable recovery passed | Reuse the working connection and control map. These tests establish reading only. |
| PS5 accessory path | Besavior's administrator announced Titan Two 1.12.3.0 support for P5General on December 13, 2025 | The recorded Titan firmware is newer than that announcement. Exact accessory identity and sustained PS5-game operation still need confirmation. |
| GPC2 processing | ConsoleTuner documents input readers, output modification, timing, includes and compilation | Original Titan-side code can perform remapping and receive feedback. It is different from PC-executed ACL. |
| GCV feedback | Documented receive API, at most 255 bytes, typed big-endian reads | A compact versioned Apollo message can fit; this does not identify its USB envelope. |
| KMG capture | Documented PC-input-to-Titan-output feature over PROG | A receiver GPC is not inherently required for every possible output route. Its native transport and timeout semantics remain unverified. |
| Plugin framework | Current catalog validates descriptors only | Adding a JSON output manifest alone cannot implement or safely run this feature. |

Local evidence: [STATUS](../STATUS.md), [native protocol reference](titan-two-usb-reference.md), [host research](titan-host-research.md), [plugin API](plugin-api.md). Vendor evidence: [P5General support announcement](https://forum.besavior.com/forum.php?mod=viewthread&tid=5186), [GPC scripting](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting), [GCV reads](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_read), [KMG guide](https://www.consoletuner.com/wiki/index.php?id=t2%3Ausage_guides%3Acontrollers%3Akmgcapture).

## PS5 connection: preserve the existing path

The intended arrangement is:

```text
Controller ---------------------> Titan INPUT A
P5 General ---------------------> Titan INPUT B
Apollo PC <---------------------> Titan PROG
                                  Titan OUTPUT ----------> PS5
```

The vendor permits the accessory and controller in either input port. Its support announcement specifies **USB PlayStation 5** output mode; `AU` means the required accessory is missing from the expected authentication path. Apollo's earlier reference-UI observation already showed PlayStation 5 output. No configuration change or firmware update is proposed merely because a guide mentions one. [Besavior support announcement](https://forum.besavior.com/forum.php?mod=viewthread&tid=5186)

Besavior's product page identifies P5General as model **B009**, and its homepage links to the support forum. Windows cannot identify the user's downstream accessory from the Titan's PROG descriptor, so B009 is a vendor product identification, not a verified inventory result. [Product page](https://www.besavior.com/products/besaviorp5general.html), [vendor homepage](https://www.besavior.com/), [local inventory](hardware-inventory.md)

Confirm ordinary control in an actual **PS5-version game**, not just the system menu or a PS4 game on PS5. Sony documents different controller compatibility for those cases. Record the controller, adapter model/firmware when available, Titan firmware, PS5 system version, game version and wiring. [PlayStation compatibility guidance](https://www.playstation.com/en-us/support/games/ps5-backward-compatibility-games/)

A proposed baseline is 30 minutes of ordinary passthrough before adding Apollo transformations. This is an engineering test duration, not a vendor guarantee. The vendor support thread includes unverified reports of degradation over several minutes, including firmware 1.12.3.1; their explanations are not established diagnoses. The baseline lets us distinguish existing hardware behavior from a new bridge issue. [Support discussion](https://forum.besavior.com/forum.php?mod=viewthread&tid=5186)

Apollo should produce controller values and let Titan firmware and the existing accessory handle the console connection. Implementing PS5 authentication in Apollo is outside this design.

## Output route choices

| Route | What it supplies | Benefits | Missing evidence / costs |
|---|---|---|---|
| Native KMG controller output | PC controller injection through Titan PROG | Potentially no receiver slot; suitable for a general output sink | Native command, encoding, controller merge/priority, stop command, stale-input release and compatibility with concurrent monitoring are unknown. |
| Native GCV carrier + Apollo GPC2 receiver | Compact PC message read by `gcv_ready` / `gcv_read`, applied using GPC | Explicit device-side validation, lease and selective overrides; one common receiver for many PC scripts | Native carrier is unknown; requires compiling and deliberately loading a receiver; an existing slot script cannot be assumed to coexist unchanged. |
| Gtuner-hosted GCV | Official Python callback returns frame plus feedback data | Documented reference path for testing a receiver | Gtuner owns PROG exclusively; cannot run alongside Apollo's native handle. Current helper cadence is unsuitable as the assumed low-latency final path. |
| Standalone GPC2 | Controller logic runs inside Titan | Avoids a PC round trip for local remaps and sequences | Does not itself connect Apollo output. Device-side changes require compilation/loading; language and resources are constrained. |

The [official KMG guide](https://www.consoletuner.com/wiki/index.php?id=t2%3Ausage_guides%3Acontrollers%3Akmgcapture) documents the PROG/OUTPUT topology. The [downloads changelog](https://www.consoletuner.com/titan-two-downloads/) records gamepad/joystick capture and GCV support. The vendor's [GCV example](https://github.com/J2Kbr/GtunerIV/issues/406#issuecomment-797575167) demonstrates the Python return pair. These are functional interfaces, not a published standalone Titan Two USB SDK; the [Device API request](https://github.com/J2Kbr/TitanTwo/issues/61) remains open at this review.

**Selection rule:** prefer a native carrier whose disconnect and stale-output behavior can be demonstrated. KMG is attractive if it provides the required control semantics and recovery. Otherwise prefer the shared GPC receiver, provided its native carrier can be established. Do not select KMG solely to avoid a slot if a lost PC can leave a held control active.

The carrier trial must also establish **input provenance**: determine whether injected KMG values reappear in monitor message `0x13` or GPC `get_actual()`. That function reads original mapped input, not a guaranteed raw stream from a particular physical port. Do not feed Apollo's own injected result back into its processing chain or treat an injected button as a physical bypass gesture. If the sources cannot be distinguished, change the carrier or processing topology. [Input semantics](https://www.consoletuner.com/wiki/index.php?id=t2%3Aget_actual), [port-query API](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aget_port)

The existing input capture contains monitoring traffic, not an Apollo/GCV/KMG output experiment. `F0`/`F1` start and stop monitoring. Message kind `0x14` is an observed companion report, not a known write command. None should be repurposed for output by analogy.

Look for a public, attributable host contract first. If none supplies the missing carrier, one narrowly scoped output-specific interoperability investigation may still be necessary under the user's existing Titan capture authorization. It would preserve an exact write reference and fixtures, as the input work already does. There is no need to repeat the Cross/stick discovery for the reader. Receiver installation and an actual physical-output test are separate later actions after the processing and failure checks are ready.

## Proposed architecture

```mermaid
flowchart LR
    C[Physical controller] --> T[Titan Two]
    T -->|Native monitor| S[Single Titan session]
    S --> P[Apollo processing profiles]
    P --> A[Output arbiter]
    A -->|Bounded latest intent| S
    S -->|Verified native carrier| T
    G[Optional shared GPC2 receiver] --- T
    T --> PS[Existing P5 General / PS5 path]
    P -. snapshots .-> U[UI and diagnostics]
```

The lower-rate PC monitor must not unnecessarily replace the controller's direct device path. Default to **selective overrides**: preserve physical controls that the active profile does not own. A full replacement mode is a distinct capability with stricter input freshness and short-press tests. This distinction is particularly relevant for buttons sampled only about every 10 ms by the existing monitor.

Proposed responsibilities:

| Component | Responsibility |
|---|---|
| `TitanSession` | Own the single exclusive HID handle; schedule cancellable reads and bounded writes; discard pending output on faults. Evolve the existing native bridge rather than opening another client. |
| `TitanOutputSink` | Validate transport readiness and output state; encode only the selected, verified carrier. No profile logic. |
| `OutputArbiter` | Accept bounded patches; apply declared order and ownership; reject conflicting writers unless composition is explicit. Produce one final intent per update. |
| Processing profile | Select ordered transforms, settings, owned controls, dependencies and failure behavior. No direct device access. |
| Optional GPC receiver | Validate complete messages, enforce the device lease, apply only owned controls and cancel its own actions on expiry. |
| Plugin supervisor | Contain future third-party Python/native workers and expire their results. This is additional work beyond the metadata catalog. |
| UI | Present connection, profile, output state and a prominent Stop Output action. Put timings and transport details under existing diagnostics. |

These names are design targets, not existing APIs. The desktop currently does not link `apollo_core`; its `Runtime` generates development simulation. Reuse the validated `ControllerState` and transformation logic through a new live engine entrypoint. Do not attach `startSimulation()` to a physical sink. [Current architecture](architecture.md), [processing graph](../src/core/processing_graph.h), [runtime](../src/core/runtime.h)

Prefer one built-in, trusted physical transport first. A future `apollo.output.titan` registration requires host support and tests; dropping that ID into a manifest cannot bypass the catalog's current builtin restrictions. Script workers receive controller snapshots and submit patches through bounded IPC. They do not own USB or load arbitrary code into the GUI.

## Shared script contract

Separate three version numbers: **plugin API**, **profile/settings schema**, and **device receiver protocol**. Changing a script's sensitivity should not require a new transport or receiver revision.

Each profile should identify its stable ID/version, runtime, ordered modules, required input fields, declared output controls, settings schema, resource budget, expiry policy and compatible receiver major version when applicable. Store profiles atomically and migrate settings explicitly. Initially switch profiles only while output is stopped.

The host contract should carry:

- A read-only input snapshot with source identity, sequence and receive time; device sample time remains unknown for today's native reader.
- Validated typed settings, bounded persistent script state, and monotonic elapsed time.
- An output patch with a control mask, absolute or relative operation, values, source-sample dependency and expiry. Do not infer ownership from nonzero values: zero is a legitimate override.
- Explicit stop/fault events that reset state and cancel scheduled work.

Use the existing normalized units: sticks `[-1,1]`, triggers `[0,1]`, and the current 16 button bits. Preserve the existing PlayStation map. Convert to Titan percentages only at the transport/receiver boundary. Touch coordinates, motion sensors, LEDs, adaptive triggers and rumble are separate capabilities; the current controller structure does not support them merely because the device does.

An ordered chain is sufficient for the first release. Reject ambiguous ownership instead of depending on plugin discovery order. For an explicitly composed chain, define whether a module reads immutable physical input or the preceding module's result. This avoids accidental feedback loops and double application of curves.

Put deterministic remaps, hold/toggle behavior and short timed actions near the device when required by latency or edge fidelity. Put UI, storage, capture and expensive processing on the PC. Vision results need their own source-frame age and expiry; a new controller packet must not make an old vision result fresh.

## GPC2 engineering conventions

Use **Gtuner IV / Titan Two GPC2** for a device receiver or device modules. ACL remains an independently designed PC runtime. Helios GPC 3 is not the compiler or bytecode format for this work.

ConsoleTuner supports `.gph` includes. Use one top-level `.gpc` with shared modules and one explicit execution order. Separate transport decoding, ownership/lease logic, and game/profile behavior. Treat a selected slot as one deployed program, not a service that automatically runs multiple independently compiled scripts. [GPC scripting guide](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting)

Recommended source layout, to create as actual implementation arrives:

```text
gpc/apollo_receiver.gpc       # common entry point, when GCV is selected
gpc/include/apollo_wire.gph   # original versioned field definitions
gpc/include/apollo_guard.gph  # lease, ownership and stop behavior
gpc/modules/                 # reusable device-side transforms
profiles/                    # host profile instances and schemas
tests/fixtures/titan-output/  # verified packets and expected results
```

For the GCV variant, call `gcv_ready()` before reading an update. Feedback is limited to **255 bytes**. Typed 16-bit and 32-bit reads use **big-endian** order; the scalar-byte overload has compile-time offset constraints. These facts concern GCV payloads; they do not define raw HID report framing. [GCV read reference](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_read), [ready reference](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_ready)

Prefer explicit `uint8`, `int16`, `uint32`, or `fix32` where width matters; GPC2's default `int` is 16-bit. Specify signedness, units, range, conversion and overflow behavior in the protocol. Do not memcpy a C++ struct into feedback or assume Python/native host byte order. [GPC2 data types](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting%3Adata_types)

Use `get_actual` for the original mapped controller input and `get_val` only when intentionally inspecting the evolving output. An existing input translator may already affect that baseline; record it to prevent applying the same remap twice. Apply owned values using `set_val`. Define module order centrally so later code or combos cannot silently overwrite an earlier module. Use elapsed-time APIs for timeouts rather than counting main-loop iterations; the loop is not an exact PC clock. [Input reader](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aget_actual), [output reader](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aget_val), [output setter](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aset_val), [elapsed time](https://www.consoletuner.com/wiki/doku.php?id=t2%3Aelapsed_time)

Keep main-loop work bounded. Avoid busy waits and per-cycle logging; gate optional diagnostics. Use non-blocking timing for actions and make every owned action cancellable. Persistent memory is 128 bytes per slot; load configuration at initialization and save deliberate changes, not each controller cycle. Volatile feedback and heartbeat state do not belong in persistent memory. [Persistent memory guide](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting%3Apersistent_memory)

For combo cleanup, use `combo_stop(ComboIdentifier)` for each Apollo-owned combo: it stops and resets the action. Pausing retains resumable state and is not fault cleanup. Confirm actual emitted controls when stopping; cancellation alone is not a console-neutralization acknowledgement. [Combo stop reference](https://www.consoletuner.com/wiki/doku.php?id=t2%3Acombo_stop)

The verified compilation workflow is **F7 Compile** in Gtuner IV. **F5 Test and Debug executes on the device**, even without permanent slot installation; it is a hardware action, not an offline unit test. No supported headless compiler was established in this research. Start with host-side tests plus recorded Gtuner compile results; do not label an uncompiled `.gpc` template working. Record compiler version, source revision, settings schema and compiled artifact hash per release. [Official development workflow](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting)

Use one generic receiver for many PC profiles when possible, so switching a PC script does not reprogram Titan. A device-only module change still requires compilation and deliberate deployment. Document the affected slot and rollback artifact; an existing script or input translator must not be overwritten implicitly.

## Proposed message semantics, not a USB packet specification

If GCV is selected, design one fixed-size message comfortably below 255 bytes. Freeze the actual offsets only after verifying the carrier and compiler behavior. Its logical fields should include:

| Field | Purpose |
|---|---|
| Magic, protocol major/minor, declared layout length | Reject the wrong receiver/layout. Unsupported majors fail closed. |
| Session ID and monotonically advancing sequence | Distinguish sessions and reject duplicates or old updates; specify wrap handling. |
| Command / mode | Explicit disarm, arm request, update and selective/full-replacement mode. |
| Profile/configuration generation | Prevent an old profile's message from being applied after a switch. |
| Control mask and bounded values | Identify exactly which controls Apollo owns. |
| Lease request | Device clamps it to tested limits; the host cannot request an indefinite hold. |
| Integrity field / completion marker | Detect malformed or incomplete application messages; not a security or authentication mechanism. |

Decode to temporary state, validate all fields and ranges, then commit the whole update. Do not partly apply a frame. A declared length alone is not proof that all new bytes arrived; truncation and stale-buffer-tail tests are required. Versioned C++/Python/GPC fixtures should establish identical encodings, including negative sticks and partial triggers.

The GCV read API does not itself establish an Apollo acknowledgement channel. Investigate a supported receiver-status path separately. A successful Windows `WriteFile` is only **submitted to transport**, not proof the GPC applied it or the PS5 consumed it. The interface should distinguish Submitted, Receiver verified, and Console behavior verified. Do not synthesize acknowledgements from the existing input sequence or assume the opaque companion monitor packet contains one.

## Output lifecycle and device recovery

Proposed states: **Disconnected -> Monitoring -> Ready, output off -> Armed -> Fault, output off**. Arming requires an explicit user action, a compatible prepared route, current profile and fresh dependencies. Startup, cable reconnect, process restart, profile change and receiver reload begin with output off. Stop Output must remain available without opening diagnostics.

The watchdog must execute on the Titan if the selected route needs an Apollo receiver; a Windows timer cannot release controls after Windows or the process stops. If using KMG without a receiver, equivalent device behavior must be demonstrated before enabling it.

An initial test candidate is a **50 ms output lease**, subject to measured native delivery jitter and device scheduling. It is not an established performance guarantee. The existing 250 ms monitor-display expiry is a separate policy and should not become the output hold time by accident.

Only a fully valid new update can renew the lease. Repeated sequences, invalid packets or expired upstream results cannot. Reject old host samples before writing and retain at most the latest unsent intent; do not drain a backlog after a stall. Device time alone cannot establish when a delayed host packet was originally generated. If timing/sequence checks cannot bound queued stale delivery, require a verified receiver challenge/acknowledgement or an equivalent freshness mechanism before claiming that guarantee.

On expiry or disarm: cancel Apollo-owned timed actions, clear overrides and require rearming. For selective mode, the intended recovery is **physical passthrough** for the affected controls. For a wholly synthetic/full-replacement source, specify neutralization of all owned values. Verify what the firmware actually emits when overrides cease, a combo stops, or the controller disappears. Do not assume that stopping the host writer clears the device's last state.

Malformed input, a transport fault, an expired worker or an unsupported profile must also stop contributing output. A sender heartbeat cannot keep a failed script's last patch alive. Define whether unrelated healthy modules may continue; the first release should stop the armed profile as a whole to make recovery predictable.

## Implementation order and acceptance

| Stage | Deliverable | Exit evidence |
|---|---|---|
| 1. Console baseline | Confirm current P5 General/controller/PS5 chain | Native PS5-game passthrough and sustained baseline, with device versions recorded. |
| 2. Live processing foundation | Real-input engine, versioned profiles, bounded patches, output arbiter and explicit lifecycle | Deterministic trace tests; stale dependencies and stopped profile replacement tested. Local preview remains labeled preview. |
| 3. Carrier decision | Document KMG or GCV native delivery contract and select one | Exact commands, framing, ownership, stop behavior and input provenance; no injected-output feedback loop or guessed opcodes. Preserve reusable fixtures and a write reference. |
| 4. Device guard | Implement/compile shared GPC receiver if needed, or demonstrate equivalent KMG recovery | Invalid/partial/duplicate updates rejected; lease expiry, cancellation and controller-loss behavior verified at the device. |
| 5. First output plugin | One trusted sink and one simple explicit profile, such as a button remap | Input -> processed intent -> receiver/device output -> actual PS5 control checked, with intentional enable. |
| 6. Reliability and timing | Fault/recovery tests and measured latency | Process termination, PROG unplug, controller unplug, worker stall, queue pressure, profile swap, slot change and busy-device checks; recovery requires rearm. |
| 7. Reusable script packages | Author template, settings validation, module composition and release records | Second independent profile uses the same output bridge; no duplicated transport or unnecessary receiver rewrite. |

Stages 1 and 2 can proceed independently; 3 and device-guard design can be researched alongside them. Physical output tests follow the processing/failure proofs required by the original project brief. A console test must not overwrite an occupied slot or silently change the known working setup.

Use meaningful offline tests for value conversion, conflicting ownership, expiry, sequence/session changes, malformed frames, rollback and bounded scheduling. Use real hardware for USB delivery, device watchdogs and console effects. A synthetic fixture or local preview is not hardware success. Once a carrier is known, capture a small hardware-derived corpus and preserve its provenance and hashes alongside the input fixtures.

## Latency measurements to keep separate

The current native monitor is approximately **100 Hz**, or 10 ms between device-monitor updates. Running an Apollo timer at 1000 Hz would repeat data; it would not create 1000 independent observations. A device-side remap can preserve short input events that never appear in that monitor stream. The old helper's roughly 5-13 displayed updates/s are not a benchmark for every Gtuner transport feature. [Local measurements](../STATUS.md)

Measure host receive-to-processing and processing-to-write times with a high-resolution monotonic host clock. Record delivery intervals, p50/p95/p99/max, superseded/dropped intents and expiry counts. The existing millisecond-resolution receive timestamp is not enough for sub-millisecond claims. If a receiver clock or acknowledgement is added, establish how it relates to host time; do not subtract unrelated clocks.

Receiver application, console polling and input-to-visible-response are separate measurements. A GPC acknowledgement would establish receiver processing only. HDMI/capture latency belongs to the video path, and a video-derived reaction includes frame acquisition and processing age. A marketing polling-rate number or a successful USB write does not establish end-to-end latency.

## Current result and open decisions

This research produced a design and implementation sequence, not an enabled output plugin. The exact P5 General/controller baseline, native KMG/GCV write framing, receiver acknowledgement method, device recovery semantics and real end-to-end timing remain open. No firmware, slot, output protocol or physical controller output was changed for this research.

The next coding task is the live processing/profile/output-lifecycle foundation, while establishing the carrier. The first hardware feature should be one simple, verifiable output profile using the shared sink. Additional script languages and game-specific features then build on the same tested contract.
