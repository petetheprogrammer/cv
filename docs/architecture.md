# Architecture

Apollo 0.4 is an original C++20/Qt 6 Windows application with direct Titan Two input monitoring, an independent modern Python computer-vision host, and a GPC2 import workflow in one dockable workspace. Gtuner IV supplies its compiler and public programming interface for device maintenance; Apollo's native monitoring and computer vision run independently of it. The desktop does not instantiate or link the simulation runtime. [STATUS.md](../STATUS.md) records hardware verification.

## Current data path

```text
Titan Two PROG HID (observed monitor cadence ~100 Hz)
    -> exclusive Windows HID handle, cancellable worker reads
    -> ordered report reassembly and fixed-point control validation
    -> mutex-protected latest-state snapshot; 250 ms freshness expiry
    -> Qt desktop (~60 Hz display refresh)
```

The native monitoring transport sends only the capture-validated monitor subscribe/unsubscribe commands. It routes no controller output. The reader and GUI have separate schedules; UI rendering does not drive USB reads. This input path needs no vendor helper, Python process, capture driver or administrator privilege. Slot programming is a separate maintenance operation described below. Native protocol evidence and limits are in [the native guide](titan-native-protocol.md).

Normal startup schedules one automatic connection when background discovery
finds a Titan Two, after the startup update gate has allowed the workspace to
open. `titan::StartupConnection` owns only this pending intent; the existing
native bridge remains the sole USB owner. Device maintenance or update
preparation defers the attempt. An explicit connection, Disconnect, or an
already-active session consumes the pending intent, so an error or later
disconnect cannot trigger a retry loop. Absent devices leave the intent pending
until discovery finds one. `--connect` uses the same intent but can attempt
connection before discovery completes. Smoke/layout checks and
`APOLLO_TEST_NO_HARDWARE=1` disable both discovery and connection. Capture and
assistance are not started by this connection policy.

## Apollo computer vision

```text
Selected DirectShow video device
    -> Python capture thread -> one replaceable pending BGR frame
    -> original Apollo process(frame, context) script callback
    -> validated Result: optional preview + at most 255 feedback bytes
    -> one replaceable pending event, bounded local process pipes
    -> C++ worker host: validate framing, values, sequence and source age
    -> Python controls + independent Video display dock: preview and metrics
```

`src/cv` supervises a separate Python process; `tools/cv/worker.py` owns capture and script execution. The API in `python/apollo_cv` requires Python 3.11 or newer. The tested project-local environment is CPython 3.12.10, NumPy 2.3.5 and OpenCV 4.13.0.92. Dependency installation is pinned and hash-checked by `tools/setup-cv.ps1`. This API does not emulate Gtuner's `GCVWorker` or load its `gtuner` module. [The CV API reference](apollo-cv-api.md) defines the source contract, dependencies and wire format.

The desktop enumerates DirectShow devices without opening them, preserving their native enumeration indices and checking the selected identity again before Start. The worker receives configuration only after it belongs to the supervised Windows job. It then imports dependencies and the explicitly selected local module, calls optional configuration, and opens the requested device. Capture requests specify width, height and FPS; actual received frame dimensions and measured result cadence establish observed behavior. The attached Elgato 4K S provided real 1920-by-1080 frames at approximately 60 results/s through the original diagnostic script. This is capture/processing evidence, not a measured PS5 input-to-display round trip.

Frames are read-only NumPy BGR arrays. Context carries capture sequence, deeply immutable settings and a Windows uptime timestamp taken when the driver read completes. It is an arrival timestamp, not exposure or HDMI presentation time. Capture and result queues each retain only one pending item. Preview JPEGs retain up to 1920 by 1080 at quality 92 and target 60 updates/s; inference uses the original frame in Python. The JPEG is bounded to 3 MiB and the base64 JSON event to 4 MiB plus 64 KiB. Script output and native stdout writes go to diagnostics while framed JSON uses a separate saved pipe descriptor.

The worker and C++ host reject or expire results at 250 ms against the original source timestamp. Preview images retain their own timestamp and expire independently, including when later results contain no image. The host allows one second without a fresh result before stopping a stalled worker, 60 seconds for startup, and two seconds for graceful Stop. A delayed GUI watchdog turn allows one 100 ms timer interval to drain queued results before declaring a worker stalled; this does not extend result/feedback validity. A Windows job bounds aggregate process committed memory to 4 GiB and terminates owned descendants during cleanup. These process limits do not bound dedicated GPU memory or establish real-time scheduling.

Scripts run with the user's normal Windows access to files, network and subprocesses. This is supervised execution of **trusted, explicitly selected local scripts**, not a security sandbox. Neither the virtual environment nor the manifest catalog enforces a restricted capability system. Untrusted third-party activation remains separate work. Script failure, blocked capture or worker termination does not enter the native Titan monitoring thread.

Feedback is validated and available locally but remains **unsent**. The native USB carrier, receiver acknowledgement, device-side expiry and PS5 output behavior still require verification. The diagnostic CV script processes real frames without generating controller output.

## GPC2 compilation and slot import

Ordinary slot listing is native. A zero-payload `03` query shares the existing HID worker with monitoring and optional GCV feedback. Its bounded decoder validates all nine records before publishing an expiring snapshot. Connect triggers one query; Refresh queues one coalesced read without releasing USB or stopping CV. The table's active marker comes from passive runtime identity. The [directory reference](titan-two-slot-usb-reference.md) distinguishes no reported script from available storage and records the hardware evidence.

Native display metadata is separate from the importer's verified slot fingerprints. Reading a directory cannot authorize a write. Since October 1, compilation and installation use Apollo's independent GPC2 subset compiler and native HID programmer. See the [current toolchain reference](titan-independent-toolchain.md); the retired Gtuner importer is historical development evidence.

The Titan memory slots dock accepts `.gpc` files. Dropping onto a numbered slot drives preparation, compilation, fresh inspection and installation, with replacement review for occupied slots. Resources can program the displayed active slot. **Start vision** now explicitly targets slot 3 for the four bundled receiver pairings, retaining source/artifact/fingerprint verification and waiting for the actual running receiver before starting vision. See [startup and cancellation](script-startup.md).

Apollo stages source and permitted local dependencies without changing the originals, records source/package/compiler hashes, independently compiles the supported GPC2 subset, and retains the bytecode. A literal `METAINFO` title/version enables post-install metadata verification. Compilation alone never counts as installation, and bytecode hashes are provenance rather than device readback.

Before inspection/programming, Apollo enters maintenance mode and releases its exclusive PROG connection. The dedicated programmer binds its operation to current device/slot metadata. Only verified internal slots 1 through 3 are writable; translator or otherwise unsupported contents are rejected. Occupied replacement requires the expected old title, slot fingerprint and verified artifact hashes. Slots 4 through 9 require microSD and are not supported for direct writing by this implementation.

The October 3 startup test installed Fishing and restored Auto Swing v1.04 in slot 3 while preserving slots 1 and 2. The startup coordinator requests native slot activation after verified installation and waits for runtime metadata. This is real installation and runtime-identity evidence, not byte-for-byte flash readback or gameplay accuracy. Installation does not enable automatic controller output, change output protocols or update firmware.

Compiler and inspection processes are normally owned and cleaned up by the helper. Before an actual possible write, kill-on-close is disabled for the programmer so an Apollo/helper failure cannot forcibly interrupt it. An uncertain programming result retains the programmer, keeps Apollo in maintenance mode and waits for that process to exit. Native input can resume only after the programmer releases PROG. The CV worker has separate process ownership and does not compete for Titan USB access.

## Historical helper data path (`--gtuner-helper`, retired)

The following describes the earlier prototype. The current desktop does not
launch this helper; direct monitoring and the independent installer supersede it.

```text
Titan Two on PROG USB
        |
        v
Dedicated Gtuner IV host
  public connection status -> original PowerShell supervisor
  documented Python GCV API -> original Apollo adapter in Gpython
    get_actual(): controller input
    get_val(): reported device output
        |
        | Apollo JSON, bounded latest-sample sender
        | unique local named pipe, same user + expected process ID
        v
Apollo C++ receiver (Qt event loop)
  framing / schema / sequence / value / freshness checks
        |
        v
Qt desktop (~60 Hz display refresh)
  Titan connection card + controller input card
  connection details / plugins / events hidden under View
```

Windows SetupAPI/HID discovery runs in a separate asynchronous task and refreshes Titan presence approximately every three seconds. Presence alone does not enable live readings. The UI requires both detected hardware and valid connected data from the helper. Session activity is distinct from a confirmed hardware connection, allowing **Disconnect** to cancel an incomplete connection without showing it as connected.

The supervisor launches the dedicated vendor host, selects Apollo's adapter and **Null Video Input** through the host's public UI, and identifies the Gpython child process. The null source schedules the GCV callback without a camera. The adapter reads `get_actual` and `get_val`, retains at most one pending sample, and performs named-pipe I/O in a separate sender thread. Its callback returns `frame, None`: it supplies no GPC feedback. Receiving reported device output is observation, not permission for Apollo to write controller output.

The host setup is isolated in `.deps/GtunerIV` and `.deps/GtunerPython38`. Its Python 3.8.10, OpenCV 4.2.0.34, and NumPy 1.19.5 versions serve this optional Gtuner compatibility route only. Apollo's independent CV worker uses the modern environment described above. See [Titan host research and setup](titan-host-research.md) for the vendor evidence and reproduction procedure.

## Optional helper connection and failure contract

Each connection creates a unique `apollo-titan-v1-*` local endpoint. Qt's `UserAccessOption` restricts the named pipe to the local user; Windows additionally checks the connecting process ID against the Gpython worker identified by the supervisor. Desktop startup rejects clients until that identity is established. This is process identity checking within the same user account, not containment of arbitrary code running as that user.

Frames have a four-byte little-endian length followed by an original versioned JSON object. Payloads are limited to 4096 bytes, receive buffering to 8192 bytes, and receiver work is bounded between event-loop turns. The schema carries version, sequence, timestamp, connection state, input, and reported output. It accepts only the expected fields and normalized finite controls: four stick axes in [-1,1], two triggers in [0,1], and a 16-bit button mask. Up is negative Y. Sequences must increase within a helper connection.

The helper and receiver use Windows' monotonic tick-count clock for frame age. Samples at least 250 ms old are rejected, timestamps more than 50 ms ahead are rejected, and the accepted sample expires against its original timestamp. A 25 ms receiver timer checks expiry; querying receiver status also checks it. These are freshness limits, not a measured USB latency or controller polling rate.

Gtuner can retain cached control values after a device disconnects, so recurring Python callbacks cannot establish liveness on their own. The supervisor separately observes the vendor host's public connection status approximately every 250 ms and writes a timestamped local status record. The adapter marks data disconnected if that status is absent, negative, or older than 1250 ms. This separate host-status allowance means the 250 ms sample budget must not be described as a complete hardware-disconnect detection guarantee.

Invalid framing, malformed values, an unexpected peer, expired data, or a lost connection clears displayed controller data. Unavailable controls show dashes, not apparently live zero values. No generated fallback feeds the desktop. The historical helper receiver stopped its adapter on Disconnect. Current native monitoring releases its HID session on Disconnect or exit; each normal launch has a fresh automatic connection intent as described above. Capture and assistance sessions are not restored by this intent.

The dedicated supervisor owns a Windows job that terminates its Gtuner/Gpython descendants when the supervisor exits. It refuses a preexisting helper to avoid stale session inheritance. Before running the adapter it explicitly selects the public Computer Vision tab, whose inactive state can otherwise prevent callbacks. GUI control identities and this startup sequence are dependencies of the tested vendor release.

## Desktop and dependencies

The main window contains eight `WorkspaceDock` panels: Files, Controller, Python, Capture, Video display, Titan connection, Memory slots and Output. The visible arrangement follows the user's requested Helios reference: files/controller at the far left, Python/capture beside them, large video in the center, connection/slots on the right, and output below. Plugin content is an ordinary child `QWidget`. Nested splits and tabs allow rearrangement; floating is disabled so plugins remain in one window. All panels open by default with services idle. View menu actions and the title-bar context menu share guarded panel actions; Tools reveals the corresponding groups. These use Qt's public [dock widget](https://doc.qt.io/qt-6/qdockwidget.html) and [main window](https://doc.qt.io/qt-6/qmainwindow.html) APIs.

`CvWindow` retains the single worker host and owns its control state; its capture controls and preview are reparented into separate docks. Closing Python stops the worker. Hiding Capture or Video display, tab occlusion, resize and dock movement do not stop it. Preview resize events update the image independently of the Python control panel. The memory-slot panel uses a scrolling container at smaller heights and refuses closure while its importer is busy. Reset layout checks all close guards before changing anything, stops CV, and restores the default visible panels. The main-window close guard still waits for a programmer and stops capture before shutdown.

Files uses a read-only `QFileSystemModel` filtered to Python and GPC source/header files. It emits standard local-file URL drags into the existing importer; double-clicking Python selects a script only while the worker is idle. Browser navigation does not execute code. The compact controller renders physical input with two stick plots, trigger bars and numeric/button values; it does not create a second USB reader.

Layout schema 4 saves main-window geometry and Qt dock state, including split sizes, tab groups and open panels. Schemas 2 and 3 retain window geometry while adopting the new default docks. Initial default sizing runs after the first layout pass; saved schema-4 proportions remain user controlled. All panel names are stable before the final state restore; stored floating layouts are normalized back into the workspace. Restoring an open Python panel does not start capture. Plugin discovery validates metadata only and never starts code; explicit CV script selection is a separate execution path.

Qt Core, Gui, and Widgets provide the application shell. Qt Network is linked specifically for `QLocalServer` and `QLocalSocket`; the bridge uses Windows named pipes, not TCP. UI logging and catalog reads remain on the UI thread. A stalled UI cannot establish fresh readings from old queued packets because packet age is validated after delivery, but this architecture makes no hard real-time claim.

`src/core` still contains the fixed controller-state model, bounded processing graph, SPSC queue, and synthetic runtime used by unit tests and benchmarks. Its engine is separate development infrastructure; the Apollo executable does not link `apollo_core`. Historical simulated-loop measurements are not evidence for the Gtuner connection.

## Planned extension boundaries

| Component | Intended contract | Current boundary |
|---|---|---|
| Direct Titan transport | Validated protocol, cancellation, bounded I/O | Capture-derived native monitoring implemented on firmware 1.12.3.1; broader firmware compatibility unverified |
| Physical output | Explicit enable, device watchdog, disconnect recovery | Not implemented; CV feedback is available locally but not transmitted |
| Processing graph | Validated controller transforms, bounded work | Core library exists; desktop monitor does not route hardware through it |
| Capture | Selected device, bounded frame handoff, timestamps and recovery | DirectShow/OpenCV capture implemented; actual Elgato 1080p approximately 60 results/s validated |
| Plugin supervisor | Versioned IPC, health and process ownership; future enforced capabilities | Bounded CV host and owned Windows job implemented for trusted local scripts; catalog remains metadata only; no security sandbox |
| Python worker | Python 3.11+ and OpenCV, outside the controller loop | Original Apollo API implemented and tested on Python 3.12.10; separate from Gtuner compatibility |
| GPC2 import | Pinned compiler inputs, verified empty target, retained programmer on uncertainty | Actual Gtuner compilation and slot 3 install verified; table-row drop chain tested separately; replacement and direct native programming unavailable |
| Native plugin worker | Versioned C ABI, out-of-process third-party execution | Planned |
| ACL | Original compiler and deterministic VM with instruction budgets | Planned |
| Profiles | Versioned JSON, atomic writes, no automatic physical enable | Geometry and CV source/script/settings persist in Qt INI; general processing profiles remain planned |

Controller and video schedules are already distinct, and stale CV results expire. Capture stalls, Python garbage collection, and GPU synchronization must remain outside a future physical controller loop. Device watchdogs, receiver acknowledgements and output recovery need their own acceptance evidence before that routing is enabled.

The output design is detailed in [Titan output and reusable scripts](titan-output-design.md). The user's chosen direction is Apollo-owned CV and direct delivery to a shared GPC2 receiver, with one exclusive Titan session and one output arbiter. Native GCV delivery remains pending protocol evidence; KMG is retained as a researched alternative. GPC2 device modules are separate from the planned original PC ACL runtime. A successfully loaded diagnostic script does not establish a verified native output command or PS5 watchdog behavior.


## Native MLB customer execution (local implementation)

The raw ball-detection adapter supplies bounded measurements to the compiled
`src/mlb` engine through the existing supervised worker pipe. `ProtectedExecution`
owns native configuration and decisions, independently verifies the pinned signed
package/run lease and local CNG key, and checks expiry for every frame. Main routes
only its validated output to the existing Titan swing router. There is no engine
DLL/Python export in customer artifacts. Signed descriptors identify the compiled
implementation; see [the runtime contract](commercial-package-boundary.md) for
package registration, calibration, validation and remaining release limitations.
