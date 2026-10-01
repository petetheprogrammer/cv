# Clean-room research record

## 2026-10-01 authorized independent Titan compilation and installation

The user explicitly requested eliminating all Gtuner runtime/compile/install dependencies and authorized temporarily replacing slot 3 with the original Apollo Native Probe, restoring Auto Swing, and a restricted USB capture with administrator approval. This supersedes the older no-slot-write/no-GPC-compiler scope for this interoperability work. The original compiler uses public GPC2 concepts and observed assembly/bytecode from our own sources through the official compiler's public UI. No private vendor executable, DLL, Helios bytecode or protected script was inspected. Apollo's independent writer installed its own probe and restored its own Auto Swing image; other slots were verified unchanged. The old PC-side ACL idea is separate from this newly authorized Titan compiler. See [toolchain evidence and limits](titan-independent-toolchain.md).

## Marketplace and update packaging study - 2026-09-16

The user requested inspecting the installed Helios file organization as a
workflow reference for an independent marketplace and updater. Read-only filename,
size and public Windows version metadata identify `Helios.exe` as a launcher,
`lib/HeliosUpdater.exe` as an updater, and application folders 1.3.0.1 through
1.3.0.3. Public documentation describes resource access and update checks.
Private component metadata, executable internals, settings and account data
were not read. Directory layout does not establish delta transfer or rollback.
The original Apollo proposal is [marketplace and updates](marketplace-and-updates.md).
Evidence: `artifacts/distribution-study/observations.json`. This study added design
documentation only and did not change the running Apollo/Helios installations.

## Updated user authorization: visible workspace layout

On 2026-09-08 the user explicitly requested inspecting Helios and replicating its visible panel arrangement, especially its smaller controller display. This supersedes the earlier restriction on copying the visible layout for this task. The installed Helios 1.3.0.1 window was inspected through normal window controls and a local, window-scoped screenshot. The launched reference instance was then closed. Apollo independently implements the observed files/controller, Python/capture, central-video, right-side Titan and bottom-output arrangement using its existing Qt widgets. No reference source, assets, private binary internals or serialized layout data were incorporated into Apollo. Local screenshots and verification records are under `artifacts/compact-layout`; reference images are not bundled in the product. The older study sections below retain their original scope and date.

## Updated user authorization: Titan USB observation

On 2026-09-07 the user explicitly requested installing Wireshark/USBPcap, capturing their Titan Two's traffic while Gtuner Device Monitor runs, and correlating isolated Cross/right-stick movements with packet bytes. This newer instruction supersedes earlier restrictions on protocol-traffic observation for that specific interoperability investigation. Capture only the verified Titan USB device, retain evidence locally, and distinguish measured fields from hypotheses. This does not authorize private-binary inspection, firmware/slot changes, authentication changes or physical controller-output commands. The historical notes below describe the earlier study boundary; see [native protocol evidence](titan-native-protocol.md) for the completed capture-derived monitor and real-device validation.

The subsequent user request explicitly authorized an independent Apollo CV runtime and drag-and-drop GPC memory-slot imports, with Gtuner acceptable during import. That extends the earlier slot/capture boundary for this implementation. Apollo now runs original scripts on real selected video and has used the official Gtuner UI to install an original receive-only diagnostic into previously empty slot 3. The user's existing slots 1 and 2 were preserved. This uses public compiler/programmer controls, not inspection of a private compiler or bytecode format. See [the importer reference](../tools/gtuner/README-import.md) and [current status](../STATUS.md).

Study date: 2026-09-07. Apollo is an independent Windows application with a temporary, centralized brand. This record establishes engineering boundaries and evidence provenance; it does not claim binary or protocol compatibility.

## Scope and provenance

The user authorized observation of their installed Helios application, ordinary directory/metadata inspection, human-readable configuration and public documentation. They expressly excluded disassembly/decompilation, private bytecode or protocols, copied assets/layouts/source, authentication bypass, private-data collection and external publication. Physical output, firmware and persistent hardware changes require separate explicit enablement; none were performed by this study.

The reference was already running from `C:\Users\Peter\Desktop\versions\1.3.0.1\lib\HeliosApp.exe`. Ordinary version resources identify Helios 1.3.0.1. Its Titan Bridge was already connected. The study reused that session instead of launching a competing instance or restarting the existing bridge.

Evidence classifications are maintained in [the capability matrix](reference-capability-matrix.md): UI observations, filename/version metadata, filtered bundled configuration, public documented facts, unknowns and independent Apollo decisions. All public sources have URLs and an access date. Documented rates and sampled UI counters are not Apollo measurements or verified reference latency claims.

## Actions performed

1. Listed installation directories, plugin filenames, potential human-readable config filenames and normal executable/DLL version information. Inspected process module names and versions with `Get-Process.Modules`; inspected child process names/IDs through `Win32_Process`, without reading command lines, memory or handles carrying user data.
2. Read public Input Sense overview, installation, workflow and plugin pages. Requirements were paraphrased, not copied as product copy, source, schemas or examples.
3. Used Windows UI Automation to read menus, loaded panel names and relevant hardware/capture status. Opened and canceled the plugin file picker without selecting a library. Expanded View/Tools menus without triggering updates or preference changes.
4. Floated the idle Video Display panel and restored it. Native top-level window enumeration confirmed the separate window's appearance/removal. Switched the Titan KMG tab to inspect controls, then restored Device Config without starting capture or changing any selection.
5. Read a filtered subset of bundled `lib/setups/Default.ini`: selected plugin names and simple activity-bar options. Excluded opaque serialized layout values. No other configuration content was required.

No third-party scripts or plugins were executed for this research. The user's pre-existing running Helios bridge was left running; its presence is not authorization for Apollo to enable physical output.

## Verified dependencies and limits

| Dependency/boundary | Evidence | What it establishes | What it does not establish |
|---|---|---|---|
| Qt 6 | Loaded `Qt6Core.dll`, `Qt6Gui.dll`, `Qt6Widgets.dll`, `Qt6Network.dll`, `Qt6OpenGL.dll`, `Qt6Svg.dll`, normal file version 6.11.1.0 | This installed process uses Qt 6.11.1 components; conclusion is not based on appearance | Reference architecture, custom docking implementation or a requirement that Apollo copy its layout |
| Native plugins | 26 flat DLL filenames; selected loaded modules include TitanBridge, CvCpp and CvPython, metadata 1.3.0.1 | DLL-based packaging and presence in the process | Private plugin ABI, manifest schema, API safety or crash boundaries |
| Python | UI indicator reports Python 3.11.16; `lib/py` contains PYD/runtime filenames | Python-related functionality and reported configured version | Successful execution, selected interpreter path or Python worker process isolation |
| OpenCV | Files named `opencv_core500.dll`, `opencv_imgproc500.dll`, `opencv_videoio500.dll` and related modules in `lib`; public CV C++ requirements describe OpenCV 5 | Packaged OpenCV dependencies and public integration requirements | These modules were not listed as loaded in the sampled idle state; performance and exact executed path unknown |
| GPU/inference | Loaded DirectML.dll 1.15.4, ONNX Runtime metadata 1.24.20260316.9.2d92497 and NVIDIA CUDA driver module names | Inference/graphics components present in process | Active inference, selected backend, GPU utilization accuracy or usable model performance |
| Windows media/device facilities | Loaded MFPlat.DLL, HIDAPI metadata 0.15.0 and graphics modules | Those runtime facilities are loaded | Titan host protocol, USB endpoint semantics or any private transport definition |
| Separate worker processes | No direct child process present during sampled idle capture/CV session | No worker process was observed at that moment | Absence of workers during active CV, worker lifecycle/IPC design or containment guarantees |

Apollo must obtain its own Qt, Python, OpenCV and other dependencies through independently licensed, reproducible distribution channels. No library from the reference installation may be used to satisfy an Apollo build/runtime dependency.

## Data minimization and artifacts

An initial broad accessibility enumeration incidentally returned account display, local folder, script-slot and device-identifier text in transient tool output. Those values are not retained in this repository or used as requirements. Subsequent reads targeted permitted panels and public status labels. No credentials, tokens, authentication stores, private file contents or network payloads were sought or read.

A temporary screenshot captured only the native Load Plugin dialog to resolve an accessibility timeout. It was reviewed locally and deleted afterward. No reference screenshots, logos, icons or assets are shipped with Apollo. No full desktop screenshot was taken.

The reference's `helios-components.bin`, private DLL/PYD bodies, GPC binaries, protected models, SDK source/examples and user scripts were not opened, decoded, copied or loaded into Apollo. Listing their filenames does not permit interpreting their internals. Opaque setup serialization was excluded before output and never decoded. Human-readable data access was restricted to the minimal bundled settings needed to identify organization.

## Exploration boundaries and unresolved observations

- The native Load Plugin dialog opened successfully, but UI Automation Invoke/FindAll calls timed out while it was modal. Native window enumeration plus a scoped screenshot established its behavior; normal window close canceled it. This is a tooling observation, not evidence that Helios froze or cannot load plugins.
- No malformed plugin was loaded and no intentional worker crash was induced against the user's active installation. Rejection and isolation behavior remain unknown.
- Reference Start/Stop, bridge reconnect, physical output, device protocol changes, memory-slot writes, capture activation, firmware, driver repair and authentication were not exercised. There was enough existing UI/public evidence to proceed with Apollo simulation without those actions.
- The visible accessibility snapshot exposed three Titan slot cards; public documentation describes nine. The reason for that difference was not established. No private slot data is needed to implement Apollo.
- Complete setup save/reload, run-group start/stop, close-panel hide/unload behavior and lost-device recovery are documented but not independently tested in Helios.
- Titan and P5 General identity/protocol findings are tracked separately in [hardware inventory](hardware-inventory.md). A product label is not proof of a documented host-write interface or PS5 compatibility.

## Independent Apollo decisions

Apollo uses original terminology, source code, visual composition, settings, manifests, data models and interfaces. Familiar concepts such as docks, graphs, plugins, source/process/sink workflows and status panels are requirements, not copied implementations.

The user-directed stack is Windows x64, C++20, Qt 6 and CMake, with Python 3.11/OpenCV added when needed. Reference dependency versions do not override Apollo's independently chosen, pinned versions. Controller processing is isolated from UI, video, Python, logging and slow plugins. Python plugins run out of process with bounded IPC; capability declaration alone will not be represented as an OS sandbox.

Plugin categories are Input, Processing, Output, Capture, Scripting, Display and Utility. Stable IDs, API compatibility, architecture, entrypoint, dependency and capability metadata use a new JSON manifest design. No Helios manifest or ABI was discovered or reused. Network access is off unless declared and expressly enabled.

ACL will be a new PC-side language, not a GPC dialect, binary reader or firmware compiler. The normalized controller pipeline and safe runtime semantics come first; grammar, types, compiler, bytecode, VM and diagnostics are independently designed afterward. Reference script syntax, private tests and bytecode formats are unnecessary and prohibited inputs.

Physical output remains disabled during initial development. Simulated traces, neutral recovery, disconnects, overflow, malformed plugin data and stop-all behavior must pass before any supported physical route can be explicitly enabled. A documented API boundary must be established independently of Helios; no undocumented USB transfers, firmware changes or copied protocols are acceptable fallbacks.

Future research entries should name the source, observation method, date, evidence class and any untested inference. Build/test status and phase acceptance are recorded in `STATUS.md`, rather than inferred from this reference study.
