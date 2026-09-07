# Apollo roadmap

Status key: complete, partial, deferred. Current implementation is a first local development milestone, not the complete product.

| Phase | Dependencies | Acceptance criteria | State |
|---|---|---|---|
| 0: Reference and environment | Authorized local access, public documentation, Windows build tools | Builds/launches independently; hardware inventory, capability matrix, architecture and clean-room notes exist; missing dependencies have instructions | Complete; acceptance evidence in STATUS |
| 1: Shell | Phase 0 | Dockable original workspace; valid/rejected manifests; source lifecycle; live simulation; device/log/performance panels; layout persists across restart; tests pass | Complete for built-in simulation; external execution belongs to Phase 5 |
| 2: Controller engine | Phase 1, defined state semantics | Complete simulated processing graph, passthrough/remap/deadzone/scale/invert/curves, deterministic tests, UI independence, neutral faults, measured frequency/latency | Partial: bounded linear graph and engine implemented/tested; graph configuration, general DAG and watchdog work next |
| 3: Titan bridge | Phase 2 safety tests + supported official Titan Two host contract | Reliable identity, documented transport, normalized monitoring, lifecycle/reconnect, tested disconnect safe behavior, explicit physical enable | Read-only discovery complete; physical protocol/output deferred pending contract; simulated transport pending |
| 4: Video capture | Phase 1 shell, independent capture service | Capture source selectable, formats/FPS, live preview, timing, restart/recovery, visible camera activity, responsive controller engine | Deferred; Elgato discovery complete, feed/format support not verified |
| 5: Python/C++ plugins | Phase 2 graph + Phase 4 frames + OS containment | Python 3.11 SDK/OpenCV, bounded IPC, native C ABI, diagnostic/overlay samples, crash/slow/malformed containment, enforced capabilities | Manifest catalog/API proposal complete; worker execution deferred |
| 6: ACL | Proven Phase 2 semantics; budgets and recovery | Direct C++ scripting API, independent spec, lexer/parser/types, compiler/bytecode/VM, non-blocking timers, deterministic replay, invalid bytecode rejection, fault neutrality, editor diagnostics | C++ state foundation only; compiler deferred intentionally |
| 7: Profiles/recovery/package | Earlier schemas/lifecycles stable | Complete graph/workspace/profile/run-group save/restore, migrations, corrupt-data safety, safe mode, recovery, redacted export, clean-system Windows package | Window layout and local runnable bundle only; complete workflows/installer deferred |

## Completed implementation items

- [x] Initialize local Git repository and independent Qt/CMake build.
- [x] Read-only reference UI/menu/docking observation and public source research.
- [x] Verify reference runtime dependencies through metadata; inventory plugin filenames without code/schema reuse.
- [x] Read-only Titan/Elgato/PnP/HID/endpoint inventory.
- [x] Original dockable shell, panel visibility, saved geometry/layout and stop control.
- [x] Strict, bounded manifest discovery and malformed/incompatible/duplicate rejection.
- [x] Compiled-in simulation start/stop/disconnect and live input monitoring.
- [x] Background device refresh and structured UI-thread logs.
- [x] Separate engine, bounded queue, normalized state and fixed transformation chain.
- [x] Core/catalog tests plus visible desktop smoke and fresh-process layout check.

## Next executable milestone

Implement a versioned JSON simulated graph profile and editor controls for the already tested transformation nodes. Compile the profile into a fixed graph off the engine thread; hand it over at an explicit stopped boundary. Add deterministic recorded traces, stale-input timeout and a simulated Titan transport with disconnect/reconnect/fault acknowledgements before any physical output work.

## Deferred work and boundaries

Physical output must wait for an applicable public/licensed Titan Two interface and explicit user enablement. No firmware or persistent device settings are changed. Do not change the user's wiring to resolve an API gap without asking. P5 General remains behind the observed Windows boundary. Capture and external plugin execution can progress independently once their own lifecycle/containment work is ready. Safe tasks do not require repeating authorization.
