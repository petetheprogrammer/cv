# Security and recovery

## Current customer security boundaries

Apollo now includes online accounts, device registration, diagnostic collection,
licensed script execution, PS5 Remote Play and a signed application updater.
The older transport-specific notes below do not describe the entire product.
See the [October 13 local security review](docs/security-review-2026-10-13.md)
for fixes, validation and remaining release checks.

- Sign-in uses browser OAuth with PKCE and a temporary loopback callback.
  Remembered sessions and PS5 pairing credentials use Windows per-user DPAPI;
  device proofs use a Windows CNG key. Same-user malware is outside that boundary.
- Auto Swing, Aim Engine and Auto Green have separate product entitlements.
  The backend checks device proofs, assignment generation, package identity,
  expiry and revocation before issuing execution leases or protected model keys.
  Client execution independently checks the signed lease and its deadlines.
  An owner development bypass is restricted to explicitly configured Debug builds.
- Update manifests and script packages require their separate pinned publisher
  signatures. Update bytes must match the approved hashes before installation.
  Beta's Windows signing policy does not remove Apollo's own signature checks.
- Model references must remain inside their manifest directory. Network/device
  paths, traversal and redirected components are rejected. Self-contained ONNX
  files are bounded and hashed, and inference consumes the verified byte snapshot;
  unhashed external tensor sidecars are unsupported. ENNX verifies AES-GCM and
  the plaintext hash in memory after matching-license authorization.
- Native Remote Play adds LAN discovery, TCP/UDP connections and explicit pairing.
  Connection selection and output arming are separate; automated output must
  retain its existing license, freshness and receiver checks.
- Customer builds exclude Dataset Studio and NetX. Python workers and compiled
  `.pyd` modules are not an operating-system permission sandbox. Encryption and
  compilation do not prevent a machine owner from inspecting an authorized
  process's memory.

The backend records account/device information and the observed request IP.
First-launch collection and account diagnostics have their own implementation
and disclosure requirements; they must not be described as absent. Normal desktop
logs are not a guaranteed secret-free export. Keep production credentials, model
keys, pairing records, database dumps and private signing keys out of Git and chat.

## Titan monitoring

Apollo's default path monitors real Titan Two controller input directly through Windows HID, using an original protocol implementation derived from the user's authorized traffic capture. It validates VID/PID and report capabilities, requires exclusive report ownership, reads on a separate worker, and publishes only complete validated input states. Native startup uses the observed read-only device-information request (`01`) and monitor subscribe/unsubscribe commands (`f0`/`f1`). Optional Green Meter feedback uses the verified `60` GCV carrier. All reports are zero-initialized; there is no generic USB-command API, firmware update or device-configuration route. The separate GPC importer uses the official Gtuner compiler/programmer during a deliberate import. See [native input evidence](docs/titan-native-protocol.md) and [GCV carrier evidence](docs/titan-two-gcv-usb-reference.md).

Native input fragments must arrive in order and complete within 5 ms. Input state expires after 250 ms without a valid report; cable/read failure revokes availability. The GUI displays dashes when unavailable. Reads are cancellable; disconnect stops monitoring and releases the HID handle. Pending reads and writes are cancelled and drained before their OVERLAPPED structures, events or buffers are destroyed, including an output error while a read is pending. Gtuner, Python and capture drivers are unnecessary for input monitoring, which runs without administrator privileges. Green Meter uses its own device-side expiry and release-latch rules below; those are not a general console-neutralization guarantee.

## Apollo computer-vision scripts

The modern CV workspace runs explicitly selected, trusted local scripts through an original Apollo API on Python 3.11+. The local tested environment is Python 3.12.10. Its Windows job owns the worker and descendants, bounds their combined committed memory to 4 GiB, and terminates them on host cleanup. This provides fault and lifetime isolation, not filesystem/network permission containment. The plugin metadata catalog still does not activate arbitrary packages.

Worker startup waits for bounded host configuration before loading script code or opening capture. Capture and result queues retain only the latest item. The host validates framing, types, sequence, timestamps, dimensions, preview size and feedback length. Results/previews expire after 250 ms; a one-second result stall stops the worker. Stop has a bounded graceful interval before owned processes are terminated. Output starts disabled, and exceptions, stale capture or malformed feedback do not arm it. Capture arrival time is the driver read-completion time, not sensor/HDMI exposure time.

Only video is acquired from the selected DirectShow source; Apollo does not select an audio source. General feedback remains local. The optional Green Meter route accepts only validated 24-byte APMG messages while explicitly enabled, with fresh input/CV and the matching active receiver. See [CV API and boundaries](docs/apollo-cv-api.md).

### Optional Square release

**Auto-release Square** is off on startup and worker restart. Stop, panel close, lost availability and disconnect clear it. Dock/tab movement does not change enablement. The sender validates APMG magic/version, length, flags, checksum, nonzero session, increasing sequence, shot identity, remaining delay and heartbeat lease. Windows QPC and Python `perf_counter_ns()` share the source clock; source age is capped at 75 ms and deducted from the remaining timing allowance. Invalid or expired data is not forwarded.

Native feedback keeps one latest pending message and clears it on stop/disconnect. A wake event sends it on the existing HID thread without waiting for the next input-monitor burst. A complete fragment batch has a 20 ms write budget and source deadline. Expiry before any write is a drop; failure or expiry after a partial message faults the connection. Already-issued USB writes cannot be recalled, and no queued message survives reconnection.

The paired GPC receiver can only set an already physically held Square to zero; it never presses Square or changes another control. A new sender session is accepted with Square up, and a visible unscheduled observation during the hold must arm the current shot before a release deadline is accepted. The receiver bounds the heartbeat lease to 150 ms (sender default 75 ms). Before release, missing/invalid/expired feedback cancels the pending action and leaves physical input alone. After release, Square stays released until the user lets go physically, even if CV stops, so loss of feedback cannot create a new press.

Direct transport acknowledgements are verified. Live USB input/output also showed Square released during two physical holds. The receiver's validation and recovery rules have automated fixture coverage; actual game timing and console-path recovery require separate validation. See the [receiver contract](docs/apollo-green-meter.md). Session numbers/checksums prevent accidental replay or malformed data; they are not authentication against other code running with the user's permissions.

Docking does not change service ownership. Moving a panel or switching tabs keeps its worker running; explicitly closing the CV panel stops it. Both title-bar and menu close requests use the same guard. Busy Titan imports prevent their panel from closing and block layout reset. Restored layouts never start capture, script execution or a Titan connection automatically.

## GPC slot imports

Dropping source onto a numbered slot authorizes an import into that target when it is verified empty. Apollo stages bounded local source/includes, records their hashes and the compiler identity, and uses a dedicated Gtuner copy through public UI controls. Compilation occurs without a connected programmer; installation rechecks the device and every slot fingerprint plus pinned inputs. Occupied slots remain refused by default. An explicitly authorized replacement requires `-AllowReplace`, the exact reviewed existing title and a fresh target fingerprint; translated or unknown targets still fail. Installation does not invoke Run, Test and Debug, or a slot-selection action.

Reviewed compilation artifacts are retained independently of later builds. Identical inputs produced different artifact hashes with the tested compiler, so Apollo does not require byte-identical rebuilds or claim a device readback hash. Success requires the expected reported script title and unchanged metadata for the other slots. Replacement requires a distinct new title/version and archives immutable before-install metadata. It does not back up device bytecode, persistent configuration or translator contents. The user-requested slot 3 replacement is recorded in `artifacts/green-meter/program.json`; the original probe receipts remain untouched.

Native PROG ownership stays suspended until the owned programmer has exited. Before a possible device write, the helper disables its job's kill-on-close behavior so a desktop failure does not forcibly terminate a writer. If completion cannot be established, Apollo keeps monitoring disconnected, preserves the programmer for inspection and reports uncertainty. It never retries a possibly completed write automatically. Process identity uses executable path and creation time as well as PID. See [import and recovery details](tools/gtuner/README-import.md).

## Optional Gtuner helper path

With `--gtuner-helper`, Apollo instead reads the vendor-hosted `gtuner.get_actual()` input and `gtuner.get_val()` reported output. The adapter returns no GPC feedback. The following pipe, supervisor and compatibility-runtime details apply to this optional path. [Vendor API statement](https://github.com/J2Kbr/TitanTwo/issues/61#issuecomment-594069664)

The desktop executable does not link or instantiate the simulation runtime. Synthetic traces remain in separate core tests and benchmarks; they cannot become a live desktop fallback. Plugin manifests are inspected as metadata only. The one external script executed by this workflow is Apollo's original GCV adapter inside the vendor's Gpython worker.

The helper runs as the current Windows user. A separate process and a same-user pipe are **not an OS sandbox**: Gtuner and its Python runtime retain that user's filesystem and network access. Apollo does not load vendor DLLs into its process. Gtuner, CPython 3.8.10, NumPy 1.19.5, and OpenCV 4.2.0.34 are separate compatibility dependencies under `.deps`. Python 3.8 has reached end of support; this compatibility environment is not the planned general-purpose Apollo plugin runtime. [Python release/support status](https://www.python.org/downloads/release/python-3810/)

The optional Gtuner adapter uses Qt's `QLocalServer`/`QLocalSocket` for a Windows named pipe. Each connection creates a unique endpoint, restricts access with `UserAccessOption`, and checks the client process ID against the Gpython child identified by the supervisor. The desktop rejects clients until that PID is known and accepts only one client. These checks do not isolate Apollo from arbitrary code already running under the same user account. Account sign-in and Remote Play use additional network endpoints described above. [Qt local server permissions](https://doc.qt.io/qt-6/qlocalserver.html#SocketOption-enum)

The original IPC schema permits at most 4096 payload bytes, an 8192-byte receive buffer, a strictly increasing session sequence, a 16-bit button mask, four finite stick axes in [-1,1], and two finite triggers in [0,1]. Sender and receiver use Windows monotonic uptime for sample age. Packets at least 250 ms old or more than 50 ms in the future are rejected; accepted samples expire using their original age. Malformed frames, disconnect, and expiry clear both normalized states and their availability flags. The UI shows unavailable controls as dashes. These limits describe the application protocol, not measured USB latency.

Gtuner getters can retain cached values after disconnection. An independent supervisor reads the host's public connection status through Windows UI Automation approximately every 250 ms. Its timestamped local record is valid for at most 1250 ms; absent, negative, malformed, or expired status prevents the adapter from asserting a connected device. This separate allowance means the 250 ms packet-age limit is not an end-to-end hardware-disconnect deadline. UI Automation failure and supervisor termination also revoke live display data.

Connect starts the dedicated helper with the null video source, which schedules callbacks without opening a camera. The helper's own desktop configuration selects Apollo's adapter and compatibility Python path. An already-running dedicated helper is refused instead of reusing a process with a different session environment. Disconnect closes the receiver, invalidates displayed data, and requests supervisor cleanup. A fresh Apollo process starts disconnected. This helper path sends no controller output and makes no device-side neutralization guarantee.

The supervisor holds the only handle to a Windows job configured with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`. Gtuner and Gpython inherit that job, so supervisor exit also terminates those owned descendants. Graceful stop, forced supervisor termination and actual Apollo close were checked. This is process-lifetime cleanup, not an execution sandbox or device-side watchdog.

Windows PnP discovery uses zero-access HID descriptor handles. The native worker retains its selected HID path only for opening the device; serials and paths are not logged by that monitor. The independent CV workspace opens only its explicitly selected video source. These are monitor-specific properties; the current app also has accounts, device diagnostics and updates as described above. Separately installed investigation tools and optionally running vendor software have their own capabilities.

Session logs contain local application events and validation messages, rotate at startup above 1 MiB, and retain 400 on-screen lines. Controller payloads, serials, and HID paths are not logged. Supervisor exception messages can contain local filesystem context, so these logs are not a completed redacted-export format. Session/status JSON files and optional hardware evidence remain local; the hardware report records connection flags and update counts, without saving controller samples.

Qt's runtime plugins remain separate from Apollo's manifest catalog, which never scans Helios installations. No private application binary or copied reference asset is used for the Titan monitor. The native Titan implementation uses the user's authorized observation of USB traffic; that newer instruction superseded the historical protocol-observation restriction recorded in [clean-room notes](docs/clean-room-notes.md). Full USB captures stay local and ignored. Explicit hardware probes can save local controller samples or CV previews; the normal desktop event log does not. Untrusted plugin containment remains unimplemented; paid output and Remote Play have separate contracts and tests.
