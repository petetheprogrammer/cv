# Apollo status

Updated: 2026-09-07. Current phase: **Phase 0 and Phase 1 complete; Phase 2 in progress**. Local milestone: **0.1.0**.

## Work completed

Independent C++20/Qt 6 Git repository created. Original dockable application builds and runs with catalog, read-only devices, events, measured runtime performance, simulation lifecycle, stop output, and saved layout. Fixed controller values, bounded queue, a separate engine thread and bounded transformation chain are implemented. Reference study covers 31 workflows and 26 reference plugin DLLs, with direct observations and public claims distinguished. Hardware, architecture, clean-room, plugin/API, ACL direction and ADR documents are complete for this milestone.

Runnable local bundle: `dist/Apollo/Apollo.exe`. Apollo was launched and left open with simulation/output stopped; choose Start simulation to see live generated controls. Helios's existing bridge was left unchanged.

## Build and test evidence

- Toolchain: CMake 3.29.2, Ninja 1.12.0, Qt 6.10.3, MinGW-w64 GCC 13.1, Windows x64 RelWithDebInfo.
- Final `tools/build.ps1 -Deploy`: **build, tests and local deployment passed**. CTest **4/4 passed**, no skipped suites: controller runtime, plugin catalog, desktop smoke and fresh-process layout restart. Evidence: `build/test-results.xml`, `artifacts/final-build.log`.
- Catalog: **177 checks, zero failures**, including Windows symlink escape/no-follow tests. Malformed, oversized/deep, incompatible, duplicate, unavailable architecture/capability and unsafe entrypoints are rejected.
- Core: expected controller traces, invalid-state neutrality, 16-node graph bounds, **200,000 concurrent queue transfers**, overflow, stop/restart/disconnect acknowledgements and a warmed C++ allocation probe passed. The allocation probe intercepts C++ new/new[] forms, not OS heap or C malloc; no broader heap audit is claimed.
- Final desktop test: two accepted builtins; 27 device records; **358 engine frames** while the UI deliberately slept 350 ms (actual sleep can exceed the request); **130 dropped UI snapshots**; safe stop; layout round-trip; off-screen floating dock recovery. Evidence: `build/smoke/results.json` and `apollo.png`.
- Fresh-process test restored hidden-panel layout and confirmed output stopped on startup: `build/smoke/restart-results.json`.
- Five-second simulation benchmark: **999.446 Hz**, 5007 ticks / 5.00977 seconds; processing P50 **0.2 µs**, P99 **0.3 µs**, maximum **8.8 µs**; two missed deadlines, zero dropped UI snapshots and zero faults. Evidence: `artifacts/runtime-benchmark.json`. These are the simulated engine's timings, not USB, capture, physical-output or end-to-end latency.
- Local bundle smoke passed with PATH restricted to Windows directories and Qt plugin overrides cleared. Final visible launch was responsive; all **77 loaded modules** were checked and **zero** originated from the reference installation. Qt Core/Gui/Widgets/qwindows came from Apollo's bundle. Evidence: `artifacts/bundle-smoke`, `bundle-modules.json`, `final-launch.json`.
- Nonfatal build/deploy notices: optional Vulkan headers absent; intentionally omitted Qt translations; compiler runtimes found on the explicit project toolchain PATH and copied successfully. This Widgets build uses neither Vulkan nor translated UI catalogs.

## Hardware observations

Titan Two `2508:0032`, vendor usage `FFFF:0001`, 65-byte HID input/output buffers; interrupt IN `81`, OUT `02`. Elgato 4K S `0FD9:00AF` and one PC desktop monitor identified. P5 General and the Titan-attached controller are not separately exposed to Windows. No physical reports, firmware updates, reconfiguration or cable changes occurred. The active reference bridge was left unchanged.

## Known limitations and blockers

No Titan Two host-protocol compatibility claim: a documented suitable interface is not established. Physical output unavailable. No live capture, Python/C++ external execution, ACL compiler, arbitrary DAG, complete profiles or run groups. The desktop currently uses passthrough; transforms are tested C++ nodes without profile/editor controls. Simulation loop frequency is a measurement on this PC, not transport latency or guaranteed 1000 Hz. UI logs/catalog work can briefly pause the UI but not the engine. A pending Windows metadata query can delay app shutdown because the discovery future is joined; a cancellable process boundary is future recovery work. Full plugin sandbox, device watchdog, complete release-license packaging and clean-machine installer verification remain future gates.

## Phase 0 acceptance evaluation

| Criterion | Evidence/state |
|---|---|
| Builds and launches | Passed independent Qt executable and visible desktop test |
| Hardware inventory | Passed `docs/hardware-inventory.md`, sanitized local probe artifacts |
| Reference capability matrix | Passed `docs/reference-capability-matrix.md`; 31 workflows and explicit unverified behaviors |
| Architecture / clean-room docs | Passed `docs/architecture.md`, `docs/clean-room-notes.md`, two ADRs |
| Actionable missing dependency steps | `README.md`, `tools/bootstrap.ps1`, pinned packages and preset |
| No proprietary runtime dependencies | Passed independent Qt/compiler provisioning plus all-module check on final visible launch |

Phase 0 reference launch criterion was met by interacting with the already-running installation; no conflicting second bridge instance was started. Existing reference Start/Stop and failure/reconnect paths were not disturbed; their observable controls/documented behavior and verification limits are recorded.

## Phase 1 acceptance evaluation

| Criterion | Evidence/state |
|---|---|
| Valid and invalid plugin discovery | Passed 177 catalog checks; two builtins discovered in desktop |
| Live simulated controller state | Passed desktop smoke and independent loop tests |
| Layout persists across restart | Passed fresh-process restart and floating-panel recovery checks |
| Lifecycle and manifest tests | Passed builtin start/stop/restart/disconnect plus malformed catalog checks; external runtime execution deliberately unavailable |
| Dock/catalog/devices/log/performance shell | Built, visually inspected and launched; read-only device polling runs asynchronously |

## Exact next executable task

Create `src/core/graph_profile.h/.cpp` with an original versioned JSON schema for the existing bounded transformation nodes and validation that compiles profiles off the engine thread. Add expected-trace/profile corruption tests in `tests/unit/graph_profile_tests.cpp`, then expose transform controls and stopped-boundary graph replacement in the desktop. Continue with stale-input timeout and a simulated Titan transport/lifecycle before physical integration. Build and verify with `./tools/build.ps1 -Deploy` (close the running Apollo window before replacing its executable).
