# Apollo

An original Windows controller laboratory. This first working milestone provides a Qt 6 dockable workspace, independent controller simulation, plugin catalog validation, read-only Windows device discovery, diagnostics, and saved window layouts.

**Physical controller output is unavailable.** Titan Two presence is identified, but a documented Titan Two host protocol has not yet been established. Video capture, external plugin execution, and ACL compilation are future milestones. See [STATUS.md](STATUS.md) for tested behavior and limitations.

## Run

Double-click `dist/Apollo/Apollo.exe` after building the local bundle, or run:

```powershell
./tools/run.ps1
```

Select **Start simulation** to monitor generated controller input and simulated output. **Stop All Output** or **Ctrl+Shift+Space** disables output on the next engine tick while input monitoring continues. **Disconnect simulation** stops the source. Hardware discovery refreshes every five seconds; it does not read controller input reports or write output. Drag panel title bars to dock/float them, use **Panels** to reopen hidden panels, and **Workspace** to save/restore the layout. Closing saves the layout. Output never resumes automatically after restart.

Layouts and local session logs use `%LOCALAPPDATA%/ApolloProject/Apollo/`. `--settings-dir <directory>` selects a separate location. Layout uses Qt's own INI encoding; future profiles/manifests use Apollo JSON schemas.

## Build and test

Requires Windows 11 x64, Python 3.11 or newer **for build bootstrap**, CMake 3.24+, Ninja, and Git. The first session found Python 3.12.10, CMake 3.29.2 and Ninja 1.12.0 already installed. The eventual plugin worker remains targeted at Python 3.11; bootstrap Python is independent.

```powershell
./tools/bootstrap.ps1
./tools/build.ps1 -Deploy
```

If the local PowerShell policy prevents script execution, invoke these individual repository scripts with `powershell -NoProfile -ExecutionPolicy Bypass -File tools/bootstrap.ps1` and the corresponding `build.ps1 -Deploy` command. No persistent policy change is necessary.

Bootstrap downloads an independent **Qt 6.10.3 qtbase** kit and **MinGW-w64 GCC 13.1** into `.deps/Qt` using pinned aqtinstall dependencies in a repository-local virtual environment. No admin installer or Qt account is required. CMake/Ninja remain explicit machine prerequisites: install their official Windows distributions if `Get-Command cmake,ninja` does not find them. No dependency comes from Helios.

The equivalent build commands are:

```powershell
cmake --preset windows-local
cmake --build --preset windows-local
ctest --preset windows-local
```

The preset sets a process-local compiler/Qt search path. `build.ps1 -Deploy` assembles a local runnable directory with `windeployqt`; it does not publish or install anything system-wide. Clean-machine installer validation is Phase 7.

Tests cover transforms, malformed state, bounded queues, producer/consumer behavior, neutral-output recovery, manifest rejection, a deliberately blocked UI, and layout persistence in a fresh process. Desktop tests display an Apollo window briefly and write `build/smoke/results.json`, `restart-results.json`, and `apollo.png`. `build/test-results.xml` holds CTest results.

## Repository

- `src/app`: centralized branding, original Qt workspace, UI-only logging/layout.
- `src/core`: fixed controller-state value types, bounded processing graph, queue and engine thread.
- `src/devices`: read-only SetupAPI/HID discovery.
- `src/plugins` and `plugins`: independent manifest validation and built-in simulation descriptors.
- `tests/unit`, `tools`: runtime/catalog tests, desktop smoke entrypoint, build and hardware probes.
- `docs`: architecture, reference capability matrix, clean-room evidence, hardware and Titan boundaries, plugin API and ACL direction.

Planned components receive directories when implemented. [ROADMAP.md](ROADMAP.md) tracks all phases and dependencies. [SECURITY.md](SECURITY.md) describes trust boundaries. This repository contains no Helios code, assets, schemas, or runtime dependencies.
