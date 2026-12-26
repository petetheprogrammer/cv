# Apollo

Apollo is a Windows desktop workspace for monitoring Titan Two controller input, previewing video, and running Python computer vision scripts. Dockable panels keep the controller monitor, capture controls, scripts, and live preview in one window.

[Quick start](#quick-start) · [Build and test](#build-and-test) · [Architecture](docs/architecture.md) · [Verification status](STATUS.md)

## Capabilities

| Area | What Apollo provides |
| --- | --- |
| Controller monitoring | Read input directly from the Titan Two PROG port and display live controller state. |
| Computer vision | Preview a video source and process frames in a dedicated Python worker. |
| Titan memory slots | Inspect installed scripts and import supported GPC2 source into internal slots. |
| Workspace | Arrange and resize panels. Apollo restores the layout on launch. |

## Quick start

1. Follow [Build and test](#build-and-test), then open `dist/Apollo/Apollo.exe`.
2. For controller monitoring, connect the Titan Two **PROG** port to your PC and connect a controller to the Titan. Close other apps using the PROG port.
3. For video processing, set up the [Python environment](#computer-vision). Open **Tools → Computer Vision**, select a capture source, and try the bundled `scripts/cv/frame_diagnostic.py` script.

Use [Verification status](STATUS.md) for tested hardware and known limitations. See the [Python API reference](docs/apollo-cv-api.md) to write a script.

## Run

Local customer builds now use [separate script licenses](docs/licensed-products.md)
for Auto Swing, Aim Engine and Auto Green. Aim/Green native licensing is locally
tested and staged; host deployment, package registration and physical gameplay
acceptance are still pending. This does not mark the product ready for sale.

[Model encryption and compiled Python](docs/model-and-python-protection.md) now
have a locally tested customer staging path: per-script licensed `.ennx` model
keys and source-free `.pyd` runtime modules. Production model-key activation still
requires reviewed schema maintenance, backend deployment and model registration.

[Xbox through Titan Two](docs/xbox-titan.md) has local preview controls and a
separate MLB timing-calibration profile. Xbox hardware/gameplay acceptance is
still pending; Xbox Remote Play is not implemented.

[Dataset Studio](docs/dataset-studio.md) and [NetX](docs/netx-network-timing.md)
are withheld from normal/customer builds for now. Their menus, panels and launch
options are absent; existing datasets, models and settings are not deleted.
Private Debug builds can explicitly enable the tools as described in
[workspace availability](docs/workspace-and-resources.md#internal-tools-withheld-for-now).

The [aim engine](docs/apollo-aim-engine.md) adds a local CUDA/ONNX detection profile,
live targeting controls and a separate compiled Titan receiver. Its Overwatch
dataset/model and device-output validation are still pending; no trained weights
or simulated detections are bundled. Select `scripts/cv/aim_engine.py` to see its
controls. A trained model manifest is required to start it.

Open `dist/Apollo/Apollo.exe` after building the local bundle. Connect the Titan Two's **PROG** port to this PC and your controller to the Titan. Close Gtuner, Helios or another application using PROG. After any required startup update check, Apollo automatically connects when device discovery finds the Titan, including if you plug it in after opening the app. Apollo owns the HID interface exclusively and reads the monitor stream on a dedicated thread. **Disconnect** stops monitoring and releases the interface; it stays disconnected until you select **Connect Titan** or reopen Apollo. If the initial connection fails or PROG is busy, the connection panel explains the issue and **Connect Titan** retries. Capture and assistance features still require their own Start/Enable actions. No administrator access or capture driver is needed by Apollo.

The current protocol was derived from user-authorized traffic observation on Titan Two firmware **1.12.3.1**, then checked on the real device without Gtuner. The [Titan Two USB input protocol reference](docs/titan-two-usb-reference.md) preserves the connection recipe, exact commands, packet offsets, control map, examples and recovery behavior so another capture is unnecessary for rebuilding the tested reader. Output uses explicit typed profile contracts: Green Meter and the separately gated aim engine. Firmware updates and device configuration are not implemented. Source compilation and internal-slot installation use Apollo's independent toolchain as described below.

The [native GCV reference](docs/titan-two-gcv-usb-reference.md) records the verified direct feedback carrier. Apollo delivered all 14 diagnostic boundary lengths with Gtuner closed and received matching device acknowledgements. That verifies transport; live meter timing and Square-release behavior require their own gameplay check. General script feedback remains local unless it passes an explicitly enabled typed profile route.

## Arrange the workspace

The default layout places the live preview at the center and groups capture, scripts, and device controls around it.

- **Files** in a narrow, full-height column at the far left.
- **Scripts** above **Capture** in the next column, with compact buttons for the built-in scripts.
- **Live view** in the large center area, with **Controller** and **Resources** as tabs.
- **Titan Bridge** above **Memory slots** on the right.
- A shallow **Output** panel beneath Scripts, Live view and Titan, with Connection, Plugins and Event log tabs.

Use **View** to show or close any panel. **Tools > Computer Vision** reveals Scripts, Capture and Live view together; **Tools > Titan memory slots** reveals the connection and slot panels. Double-click a `.py` file in Files to select it while vision is stopped. Drag a `.gpc` file onto an empty memory-slot row to use the existing importer. The folder button changes the file browser's root; browsing never executes a script.

**Start vision** automatically opens a compact, nonmodal controls window named for the selected script. **Open controls** reopens the same window. Closing it leaves the script running; **Stop vision** stops processing. Controls scroll inside the window, and wheel scrolling over a value does not change it accidentally. Runtime and raw script settings remain in its Advanced tab.

For authorized built-in scripts, **Start vision** also equips the matching Titan receiver in **slot 1**. Apollo connects, reads the slots, installs the verified embedded receiver with its native programmer if needed, and confirms that slot 1 is running it before starting vision. Starting a different built-in script replaces slot 1; slots 2 and 3 stay unchanged. An already-installed matching receiver is selected without rewriting it. Capture continues during setup. **Stop vision** cancels a pending startup; an in-progress flash write finishes safely, without starting vision afterward. Output still needs to be enabled in the script controls. Custom Python scripts without a built-in receiver pairing start without automatic Titan programming.

Auto Swing keeps its dedicated licensed, tabbed controls window. Opening that
menu requires a verified Auto Swing entitlement; execution also requires the
protected native engine. The slot-3 preparation workflow does not bypass either
check. The local native engine now requires a signed matching package, registered
server release, device-bound run lease, ball model and reviewed calibration.
Customer release readiness and live gameplay acceptance remain pending. See the
[commercial package boundary](docs/commercial-package-boundary.md).

Drag a panel's title bar toward an edge to move or split the workspace, or over another panel to stack them as tabs. Drag the separators to resize panels. Panels stay docked inside Apollo; dragging does not create a separate floating plugin window.

Moving a panel or switching tabs keeps its work running. Closing **Scripts**, including turning it off in **View**, stops its worker and releases capture. Closing Live view or Capture only hides that view. A busy memory-slot panel cannot close until its current task finishes. **Apollo > Reset layout** restores the arrangement above and stops CV; reset is blocked while a slot task is busy.

Panel positions, sizes, tabs, visibility and window geometry are saved on close. Restoring a layout never starts capture or runs a script. Titan monitoring connects independently through normal startup discovery. Settings and session logs use `%LOCALAPPDATA%/ApolloProject/Apollo/`; `--settings-dir <directory>` selects a separate location.

The version-6 workspace refresh applies these defaults once to older layouts, preserving the old layout and geometry in `layoutBeforeRefresh` and `geometryBeforeRefresh` in `workspace.ini`. Later launches retain your customized arrangement. Script controls also get a compact default once, then remember your resizing.

## Computer vision

Install Apollo's separate modern Python environment once:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup-cv.ps1
```

Select the source in **Capture**, choose or drop an Apollo `.py` script in **Python**, and select **Start vision**. The bundled `scripts/cv/frame_diagnostic.py` shows a clean preview without text overlays in **Video display**. **Stop** releases capture and clears results; closing Python also stops its worker. Starting Apollo does not start capture automatically.

The installed environment uses **Python 3.12.10**, NumPy 2.3.5 and OpenCV 4.13.0. The API requires Python 3.11 or newer and is independent of Gtuner. The actual Elgato 4K S feed was checked at **1920 × 1080, approximately 60 processed frames/s**, including desktop Stop/Restart and process cleanup. This is a capture/processing rate, not console reaction latency.

Scripts export `process(frame, context)` and return `apollo_cv.Result`. The input is a read-only NumPy BGR frame; copy it to annotate a preview. See [the Apollo CV API](docs/apollo-cv-api.md) for settings, lifecycle, feedback bytes, deadlines and an example. Selected local scripts execute with your Windows permissions in a separate process; this is not an untrusted-code sandbox.

The UI and direct Titan reader run independently of Python. Previews target 60 fps; the CV panel reports **Preview** FPS from distinct images painted and **Script** FPS from processed results separately. Slower capture or processing reduces the actual rate. Capture and result queues retain only their newest item. Results and previews expire after 250 ms; a stalled worker is stopped. Green Meter feedback has a separate, shorter source deadline and is transmitted only when auto-release is enabled.

Capture publication wakes processing without a polling delay. The bundled diagnostic returns a smaller, unannotated preview while scripts still receive full-resolution input. **Processing** measures the script callback and validation, not total capture latency; hover over the metrics for the boundary. The [profiling reference](docs/apollo-cv-api.md#measuring-processing-cost) explains how to measure each stage using real capture.

### Green Meter and Square release

Select `scripts/cv/green_meter.py` in the CV panel and use the matching `Apollo Green Meter v1.00` receiver automatically equipped in Titan slot 1. Start vision with Square released, then explicitly enable **Auto-release Square** when the direct connection and matching active receiver are available. Meter detection runs only while physical Square is held; each press starts fresh outline/white-fill tracking, with distance and speed used to predict when the fill reaches the full bar's top. Green does not need to be visible. Releasing Square or losing fresh controller input stops searching while the preview keeps running. Other controls pass through, and the receiver never creates a Square press. After releasing Square, it keeps the output released until you physically let go.

**Timing** accepts **-150 to +250 ms**: negative predicts earlier contact; positive adds delay. Adjust it while vision runs; changes apply to the next shot without restarting capture or disabling auto-release. Stop, panel close, loss of fresh data or disconnect disables auto-release. Missing or expired meter feedback cancels a pending release; it does not undo an already completed release latch. The preview stays free of overlays. See the [vision script](docs/green-meter.md) and [receiver contract](docs/apollo-green-meter.md).

In the earlier green-cap detector benchmark, CPU tracking was faster than the RTX 3070: about **0.21 ms CPU versus 0.49 ms GPU**, including transfers and detector work on offline composed tracking fixtures. These are computation measurements, not live capture-to-console latency. The [CPU/GPU benchmark](docs/gpu-meter-benchmark.md) records the method, complete-script costs and limitations.

## Titan memory slots

Apollo reads and refreshes the slot list **directly over USB**. Connecting the Titan fills the table automatically; **Refresh slots** updates it through the same connection without opening Gtuner or stopping vision. Names, versions, author tooltips and the active-slot marker come from the device. **No script** means no content was reported; it does not confirm that SD storage is available. The [direct slot protocol reference](docs/titan-two-slot-usb-reference.md) preserves the commands, record format, decoder and hardware evidence.

Open **Tools > Titan memory slots** and drop a GPC2 `.gpc` file onto its target slot, or click **Program slot N** for a script in Resources. Apollo compiles custom source/includes with its own GPC2 subset compiler. Bundled Resources receivers are already compiled inside the desktop/native installer, with no source or bytecode files exported. Both paths inspect the real device and install the reviewed image directly over USB. See [controller source protection](docs/controller-source-protection.md). A Resources button names the active slot it will replace; other occupied-slot drops require review. Monitoring pauses for exclusive programming access and reconnects afterward, with automatic output disarmed.

The independent compiler supports the four bundled receivers. Unknown language features fail before writing. Installation requires literal METAINFO metadata, unchanged source/package/compiler/image hashes, and a fresh device/slot fingerprint. Internal slots 1–3 on firmware 1.12.3.1 are supported; SD programming and translators are not. Metadata is checked twice after writing; executable readback is unavailable. Replacing an active slot through Resources also reloads it. See [the independent toolchain reference](docs/titan-independent-toolchain.md) and [programming wire reference](docs/titan-two-slot-programming.md).

## Independent Titan runtime

Gtuner is not required for monitoring, feedback, slot reads, activation, or supported GPC compilation/installation. The former `--gtuner-helper` option has been removed. Historical helper code in `tools/gtuner` is development evidence and is not shipped. The compiler uses Apollo's private modern Python runtime and the standard library; the native USB programmer uses Windows HID and Qt.

## Build and test

Requires Windows 11 x64, Python 3.11 or newer for build bootstrap and adapter tests, CMake 3.24+, Ninja, and Git. No vendor Python runtime is required.

```powershell
./tools/bootstrap.ps1
./tools/build.ps1 -Deploy
```

If PowerShell policy prevents execution, run the individual scripts with `powershell -NoProfile -ExecutionPolicy Bypass -File tools/bootstrap.ps1` and the corresponding `build.ps1 -Deploy` command. No persistent policy change is needed.

Bootstrap downloads the Qt **6.11.3 qtbase** kit and **MinGW-w64 GCC 13.1** into `.deps/Qt` using pinned aqtinstall dependencies in a repository-local environment. CMake and Ninja remain machine prerequisites. No dependency comes from Helios.

`tools/install-qt.py` adapts the pinned installer's MinGW repository lookup for
Qt 6.11.3 while keeping its metadata/archive checksum verification. Model-file
references must stay inside their manifest folder; only self-contained models
are supported. See the [security review](docs/security-review-2026-10-13.md).

The equivalent build commands are:

```powershell
cmake --preset windows-local
cmake --build --preset windows-local --parallel 2
ctest --preset windows-local --parallel 2 --no-tests=error --output-junit test-results.xml
```

The preset sets a process-local compiler and Qt search path. `build.ps1 -Deploy` assembles `dist/Apollo` with `windeployqt` and the original helper scripts; it does not install anything system-wide or bundle the vendor helper dependencies. Qt Network supplies `QLocalServer` and `QLocalSocket` for local named pipes; Apollo does not open a TCP listener.

CI uses a verified C++ compiler cache and displays build, test and bundle progress separately. The full CTest suite runs up to two independent tests at once, with desktop window tests coordinated. Use `build.ps1 -MaxTestJobs 1` for sequential local tests. See [CI caching and test progress](docs/backend-verification.md#c-compiler-cache-and-test-progress) for the cache boundaries and optional local setup.

After merging an identical tested PR, main verification can [reuse its passing suites](docs/backend-verification.md#reuse-passing-pr-verification-after-an-identical-merge), preserving the tested desktop bytes while publishing the backend for the exact main commit and checking fresh licensing contracts. Changed source or unavailable evidence triggers full verification. Host deployment still requires owner approval.

Tests cover the retained core processing library, manifest validation, local bridge framing and expiry, adapter behavior, a desktop with no generated input, and window persistence across processes. Test fixtures do not establish hardware success. Desktop tests briefly display a window and write results and a screenshot under `build/smoke`; CTest results are in `build/test-results.xml`. Git ignores generated test reports, crash dumps, and rotated logs. Real-device evidence is recorded separately in [STATUS.md](STATUS.md).

With a Titan and controller connected and the optional local helper installed, the legacy **helper** lifecycle check is:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/verify-titan-live.ps1
```

This launches its own Apollo window, verifies real input, disconnects, reconnects, and checks helper cleanup after closing. It generates no controller input or output. Results go to `artifacts/titan-lifecycle/lifecycle-results.json`; this opt-in check is not part of CTest.

## Repository

- `src/app`: original Qt workspace, connection lifecycle, logging, and window settings.
- `src/titan`: direct HID monitor, verified GCV carrier and typed meter-feedback router, native slot maintenance, and historical pipe tests.
- `src/cv`, `python/apollo_cv`, `tools/cv`: independent CV host, Python API and worker.
- `scripts/cv`: original CV examples.
- `tools/titan`: independent GPC2 subset compiler and source import coordinator.
- `tools/native-titan-program.cpp`: direct internal-slot programmer.
- `tools/gtuner`: historical development references, excluded from distribution.
- `src/core`: controller values and processing engine retained for development tests and benchmarks; the desktop does not link the simulation runtime.
- `src/devices`: read-only Windows SetupAPI/HID discovery.
- `src/plugins` and `plugins`: manifest validation and development-only built-in descriptors.
- `tests/unit`, `tools`: tests, build scripts, and hardware probes.
- `docs`: architecture, clean-room evidence, hardware integration, and planned extension contracts.

**Application updates:** open **Apollo → Check for updates**. Packaged installations
can show short release notes, download a verified update and restart when active
work is finished. The updater has passed an isolated local two-version test;
this development build has no public feed configured. See the [updater reference](docs/app-updates.md)
for local tests, signing, packaging and remaining public-release requirements.
The explicit [unsigned beta path](docs/unsigned-beta-updates.md) supports your own
signed update feed without Azure publisher signing. It is locally tested; live
hosting and clean customer installer acceptance remain pending.

See [architecture](docs/architecture.md), [script startup](docs/script-startup.md), [changelog](CHANGELOG.md), [marketplace design](docs/marketplace-and-updates.md), [ROADMAP.md](ROADMAP.md), and [SECURITY.md](SECURITY.md). This repository contains no Helios code, assets, schemas, or runtime dependencies.

The user-authorized protocol investigation uses separately installed Wireshark and USBPcap. See [USB capture and offline analysis](docs/titan-usb-capture.md). Capture artifacts stay local; Apollo itself does not capture USB traffic.
