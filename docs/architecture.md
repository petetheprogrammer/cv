# Architecture

Apollo is an independently designed C++20/Qt 6 Windows application. Branding lives in `src/app/branding.h`. This document distinguishes implemented boundaries from the intended extension architecture.

## Implemented milestone

```text
Qt main thread (~30 Hz snapshots)
  workspace / layouts / catalog / events / device table
                ^
                | bounded SPSC snapshots (256, reject newest on full)
                |
C++ processing thread (1 ms target, monotonic steady_clock)
  generated input -> bounded linear DAG -> simulated output value
                ^
                | atomic simulation/output control flags
                |
Qt main thread, including prominent Stop All Output

Separate asynchronous discovery task
  Windows SetupAPI / HID descriptor metadata -> device table
```

The engine owns its controller state and immutable graph. It performs no logging, file/device I/O, Qt calls, video work, or plugin execution. Graph storage is a fixed array of at most 16 nodes. An empty graph is passthrough; available operations include remap, per-axis deadzone, scale, inversion and response curve. The current desktop selects the empty passthrough graph; configuring transformations in the desktop is next work.

This first graph is the linear subset of a DAG. Branches, merges, typed video/controller ports, validation of arbitrary topology, run groups, and graph hot-swap are not implemented. No full scripting compiler begins until those controller semantics and recovery contracts are proven.

Windows uses a high-resolution waitable timer created once per worker, with `sleep_until` fallback. Timer wait is scheduling, not blocking device I/O. Runtime counters use atomic integers; snapshots use an SPSC ring with release/acquire publication. A slow UI loses telemetry snapshots without delaying the producer. These are dropped **UI snapshots**, not claims of dropped controller transport frames. UI disk logging and catalog reads can pause the UI; they cannot stall the engine. Metrics separate processing time from loop frequency and missed scheduling deadlines. Windows is not a hard real-time OS; 1000 Hz is measured rather than guaranteed.

## State and failure contract

Controller values use left/right X/Y in [-1,1], up as negative Y, two triggers in [0,1], and 16 named digital buttons. Sequence and monotonic nanoseconds accompany each snapshot. Finite values and bounds are checked before and after processing. Disconnected input yields neutral values; malformed input yields neutral values plus fault. Fault disables simulated output. Neutral retains sequence, timestamp, and input connection metadata but clears all output controls.

Start enables only compiled-in simulation components after manifest acceptance. Stop disables output on the next engine tick; the UI distinguishes request from observed neutral output. Disconnection clears input connectivity and disables output. Every restart starts stopped. Shutdown requests engine termination and joins it. There is no physical transport, so no software control here asserts device-side neutralization after unplug or application death.

## Extension architecture (planned)

| Boundary | Responsibility | Isolation and contract |
|---|---|---|
| Device discovery | Identities, descriptors, OS status | Read-only enumeration off engine thread; no serial/device paths in retained inventory |
| Device transport | Async I/O, timeouts, cancellation | Bounded queues; separate from vendor protocol |
| Titan protocol | Version negotiation, packet validation | Only a supported documented contract; no implementation yet |
| Bridge lifecycle | Presence, connection, output permissions, recovery | Device-side watchdog and explicit physical enable required |
| Capture | Media Foundation sources, formats, buffers, timestamps | Separate capture thread/process; bounded frame pool; independent of controller queue |
| Plugin catalog | Manifest validation, API compatibility | Implemented metadata only; no external code loaded |
| Plugin supervisor | Start/stop/restart, permissions, health | Future capability broker plus OS containment; declarations alone are not enforcement |
| Python worker | Python 3.11 + OpenCV frame processing | Out of process, bounded/versioned IPC, deadline and memory limits, worker termination |
| Native plugin worker | Versioned C ABI and frame/overlay handles | Out-of-process default for third-party code; no user plugin on engine thread |
| ACL | Original source, types, compiler, versioned bytecode, deterministic VM | Fixed storage and per-frame instruction budgets; no blocking or ambient capabilities |
| Profiles | Versioned JSON graph/settings/workspaces/run groups | Atomic writes, schema migrations, never auto-enable physical outputs |
| Diagnostics | Structured events, telemetry, opt-in export | Redact secrets and identifiers; no telemetry/network by default |

Video frames will have an explicit monotonic timestamp, ownership/lifetime, pixel format, stride, sequence and bounded pool index. Controller and video clocks remain distinct; stale CV results expire. Python garbage collection, capture stalls and GPU synchronization cannot enter the controller loop. Full process IPC, allocator accounting, watchdogs, and capability enforcement are later acceptance gates.

## Dependency evidence

Qt's [CMake guide](https://doc.qt.io/qt-6/cmake-get-started.html) supports the Widgets/CMake setup. Qt 6.10's [Windows matrix](https://doc.qt.io/qt-6.10/windows.html) lists Windows 11 x64 with MinGW-w64 13.1. Qt supplies [dock widgets](https://doc.qt.io/qt-6/qdockwidget.html) and [main-window layout persistence](https://doc.qt.io/qt-6/qmainwindow.html); Apollo uses its own panel arrangement. Microsoft documents [Media Foundation video source enumeration](https://learn.microsoft.com/en-us/windows/win32/medfound/enumerating-video-capture-devices), the intended Phase 4 entrypoint. [OpenCV modules](https://docs.opencv.org/4.x/) were reviewed for later image/frame work; OpenCV is not linked in this milestone.
