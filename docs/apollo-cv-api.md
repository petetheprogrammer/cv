# Apollo Computer Vision API 1

### Live processing performance

Preview compression runs on a separate thread with one pending image, capped
at 60 FPS. Capture and script processing may run faster. Feedback is queued
before preview work; old preview images keep their own capture timestamp and
expire independently. Source frames and results remain latest-only, not a FIFO
that accumulates latency.

`Context.preview_requested` tells scripts whether a preview is due. It defaults
to `True` for older callers. A script may skip drawing and return
`Result(preview=None, feedback=...)` when false; detection and feedback must
still run. MLB Auto Swing uses this hint.

The Script FPS indicator covers approximately the most recent second of
accepted vision results and resets when vision changes. It does not count
preview-only time before the script started. Processing time covers the
script callback; it excludes asynchronous JPEG compression, desktop delivery
and hardware capture latency. The selected capture FPS is a request, not proof
of the rate delivered by the video device.

For a bounded real-device measurement, stop capture in Apollo and run
`tools/cv/profile_capture.py --device N --seconds 15 --fps 120 --script PATH
--api-path PATH --settings SETTINGS_JSON --output REPORT_JSON`. This tool
discards controller feedback and never opens Titan. The report separates
capture read rate, result rate and worker timing; it does not measure HDMI or
console latency. Use only local trusted scripts/settings.

Apollo's Computer Vision worker runs your selected local Python script using
Python **3.11 or newer**, independently of Gtuner. It captures real frames from
the selected Windows video device and runs an original Apollo API. This is not
Gtuner's `GCVWorker` API and does not import the `gtuner` module.

Apollo 0.4 provides live capture, Python processing, a bounded preview and
timing. The original green-meter profile additionally has a typed, opt-in APMG
feedback route; returning feedback bytes alone does not enable it. The native
carrier passed 14 acknowledged diagnostic cases with Gtuner closed. The new
receiver is installed and its active metadata verified in slot 3. A separate
USB capture verified output Square releasing during two physical holds.
**Actual game timing still needs calibration.** These results do not measure
capture-to-console latency. Memory-slot imports use the separate
[Gtuner import workflow](../tools/gtuner/README-import.md). Direct Titan input
monitoring remains independent of the CV worker.

## Setup and operation

Clicking **Start vision** checks the selected script's access, starts the selected
capture source if needed, prepares its controller connection/receiver, and opens
the script's settings window. The dedicated **Start MLB vision** action follows
the same flow. Automatic gameplay output remains off until separately enabled.
See [startup and cancellation](script-startup.md).
Aim Engine opens its aim controls, Green Meter opens meter controls, and scripts
without a built-in control panel open the Advanced JSON settings/log tab. This
uses one modeless window; repeated starts reuse it, and closing it leaves vision
running. **Open script settings...** remains available to bring it back. An
automatic vision resume after changing capture mode does not reopen hidden settings.

The Capture dock offers resolution presets **1080p (1920 x 1080)**,
**720p (1280 x 720)** and **480p (640 x 480)**, plus frame-rate presets
**15, 30, 60 and 120 FPS**. 1080p and 720p are widescreen; 480p is 4:3.
The dropdowns remain usable during capture. Changing either briefly reopens
the selected card automatically; vision resumes after fresh frames return if
it was running. Rapid selections coalesce for 300 ms. Stop capture or closing
the app cancels any pending switch. The mode is passed
to DirectShow and saved using the existing width/height/fps settings. Unsupported
legacy settings select the 1080p/60 defaults. Closed dropdowns ignore the mouse
wheel so scrolling does not change capture settings.

For requested rates above 60 FPS, if DirectShow initially selects YUY2, Apollo
tries NV12 **after** setting the frame rate. This order matters because OpenCV's
DirectShow FPS setter rebuilds the graph and can reset the pixel format. On the
Elgato 4K S, 1080p YUY2 is limited to 60 FPS while NV12 supports 120 FPS over
USB 3; the driver can report a requested 120 FPS even while delivering YUY2 at
60. If NV12 is unsupported, Apollo restores the original format. The negotiated
format is recorded in the worker log and `ready.pixelFormat`; a requested or
driver-reported rate is still not evidence of delivered cadence. See
[Elgato's format table](https://www.elgato.com/us/en/explorer/products/capture/4k-s-supported-resolutions-and-frame-rates/).

Mode changes disarm Titan output immediately. Vision settings and the selected
model are retained, but enabling aim or meter output remains an explicit action
after the restart. Source identity is checked again before reopening; a missing
or replaced source cancels the switch and leaves capture stopped. Capture faults
do not trigger automatic restart loops.

These are requested hardware modes. The driver and connected video source
determine what is actually delivered; the footer shows received frame dimensions
and the selected FPS target. A smaller capture frame also reduces the pixels
passed to Python, though a model with a fixed inference size may take similar
inference time. Changing resolution can require retuning controls expressed in
capture pixels, such as aim radius or meter regions.

From the repository root:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup-cv.ps1
```

The setup creates `.deps/ApolloPython` using the selected installed Python.
Use `-PythonPath C:/path/to/python.exe` to select a different interpreter, or
`-Destination C:/path/to/new/environment` for a separate dependency environment.
It never opens a camera or Titan. It installs these pinned Windows x64 wheels
from PyPI with mandatory SHA-256 verification and checks imports:

| Dependency | Version |
| --- | --- |
| NumPy | 2.3.5 |
| OpenCV Python | 4.13.0.92; `cv2.__version__` reports 4.13.0 |
| Tested Python | CPython 3.12.10 x64 |

The provided dependency lock includes standard CPython 3.11, 3.12, 3.13 and 3.14
Windows x64 wheels. Those additional interpreter versions are supported by the
lock but have not all been exercised locally. Future versions and free-threaded
builds need their own dependency validation; `3.11+` is the API minimum, not a
promise that every future binary package combination already works.

Open **Tools > Computer Vision** to reveal Python, Capture and Video display in Apollo,
choose a video device and click **Start capture** in Capture. The real preview needs
no script or model. Choose an Apollo `.py` script in Python and click **Start vision**
when you want processing. **Stop vision** keeps the same capture device and worker
open; **Stop capture** stops both. Vision load errors leave capture running and
appear in the Python panel. Both controller-output options turn off when vision stops.
Click **Open script settings...** for a reusable settings window beside the live
preview. The Controls tab provides aim sliders or meter timing for bundled
profiles; Advanced contains raw JSON and script logs. Wheel scrolling over
numbers, sliders and closed dropdowns navigates the panel without changing
values. Closing this settings window leaves capture, vision and enabled output
running. Model changes and raw JSON edits require Stop vision; slider tuning
applies live (meter timing applies to the next shot).
Start is
an explicit action: reopening Apollo does not run a script or start capture. The supplied
[`frame_diagnostic.py`](../scripts/cv/frame_diagnostic.py) shows the actual incoming
video without text overlays or brightness analysis. It emits no feedback.

CV uses separate **Python**, **Capture** and **Video display** panels within Apollo's
eight-panel workspace. Files and a compact Controller sit at the left; Titan connection
and Memory slots sit at the right; Output sits below. All panels are available through **View**. Drag a panel's
title bar toward an edge to move or split it, or over another panel to stack them
as tabs. Resize with the separators. Panels remain inside the main window and do
not float as separate plugin windows. The default layout shows all eight panels with services idle.

Moving a panel, resizing it or selecting another tab leaves capture and
processing running. Closing **Python** with its close button or **View** stops its worker
and releases the capture device, just like **Stop**. Hiding Capture or Video display
leaves the same worker running. **Apollo > Reset layout** stops CV and restores the
default visible panels. Reset and closure of a busy Titan
memory-slot panel are blocked until the import task finishes. Layout, visibility
and window geometry persist across launches; restored panels do not start scripts,
capture or a Titan connection automatically.

No NumPy/OpenCV, interpreter or vendor files are committed. The environment is
recreatable from the setup script; do not copy a virtual environment between
locations. [Python virtual environments](https://docs.python.org/3.11/library/venv.html)

## Script API

The optional [aim engine](apollo-aim-engine.md) defines a second typed feedback
route, APAI, for bounded right-stick corrections through its own GPC receiver.
It uses the same original Python API and existing native carrier, with separate
enablement and receiver checks. General script feedback remains local. The aim
profile is implemented but its dataset/model and actual device output are pending
validation; the earlier meter verification does not establish aiming performance.

Create a regular `.py` module that exports `process(frame, context)`:

```python
from apollo_cv import Result


def process(frame, context):
    # frame is a read-only NumPy uint8 array in BGR channel order.
    # Make a copy before drawing or retaining pixels beyond this callback.
    preview = frame.copy()
    return Result(preview=preview, feedback=None)
```

The host loads the script as `apollo_user_cv`. Its directory is on the worker's
import path, so nearby Python modules can implement shared logic. Script code
must not rely on being executed as `__main__`. No Gtuner compatibility shim is
provided.

| Object | Fields and contract |
| --- | --- |
| `frame` | Read-only NumPy `uint8` array with shape `(height, width, 3)`, BGR order. The owning frame is read-only too. Treat it as valid for this callback; make a copy to retain it. |
| `Context.sequence` | Positive capture sequence, increasing within the worker session. Gaps mean frames were superseded; they are expected under load. |
| `Context.captured_ms` | Windows `GetTickCount64` milliseconds recorded when the driver's `read()` returned. This is frame arrival at Apollo, not HDMI presentation, camera exposure, or an end-to-end latency measurement. |
| `Context.captured_ns` | Integer `time.perf_counter_ns()` at driver return, before frame validation or the ownership copy. On supported Windows Python versions it uses the system-wide QPC clock. Default `0` preserves older callers; zero means precise source timing is unavailable. |
| `Context.settings` | The immutable settings snapshot applied before this frame: mappings become read-only mappings, arrays become tuples. Live updates replace the snapshot; retained older snapshots never change. |
| `Context.controller` | Frozen `apollo_cv.ControllerState` containing physical Titan input for this frame. Defaults to disconnected/neutral for existing callers. It does not describe controller output after GPC processing. |
| `Context.preview_requested` | True when the worker wants an image for display. When false, scripts can skip drawing and return feedback alone. The default is true. |
| `Result.preview` | Optional NumPy BGR `uint8` image, at most 3840 by 2160. `None` sends no preview for that result. |
| `Result.feedback` | `bytes` of length 0 through 255, or `None`. The worker validates the byte container and transports it to the desktop. Only separately enabled, validated APMG (meter) or APAI (aim) profile routes can submit feedback to the native bridge. Other profiles' bytes remain local; this is not a generic controller-write API. |

`Context(sequence, captured_ms, settings)` remains valid; `captured_ns` is an
optional fourth field. The worker supplies both arrival clocks on every new
frame. Compare `captured_ns` with `time.perf_counter_ns()`, or with Apollo's
native QPC nanosecond helper. Do not subtract it from `captured_ms`, UTC, or
`time.monotonic_ns()`: CPython 3.12 on Windows uses a different, coarser clock for
the latter. Neither timestamp identifies the exposure or HDMI presentation
time. [Python performance counter](https://docs.python.org/3.12/library/time.html#time.perf_counter_ns),
[CPython 3.12 clock implementation](https://github.com/python/cpython/blob/v3.12.10/Python/pytime.c),
[Windows QPC timing](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps).

`Context.controller` is an optional fifth field. Its immutable fields are:

| Field | Meaning |
| --- | --- |
| `sequence` | Increasing controller IPC sequence within this worker session. Independent of capture sequence and live settings revision. Zero means no controller update has arrived. |
| `received_ns` | QPC timestamp from the native input read, without replacing it with GUI or pipe receipt time. Zero when disconnected. |
| `press_ns` | QPC timestamp when native kind-0x13 monitoring first observes Square rise. This is an observed input edge, not the exact physical press or console time. May remain after release; zero when disconnected or no press is known. |
| `press_generation` | Native input generation, increased on each observed Square rising edge before updates can coalesce. Preserved across native reconnects and may skip between frames. |
| `connected` | Whether the last controller snapshot reported connected input. A connected snapshot can subsequently become stale. |
| `fresh` | Input is connected and less than 75 ms old at processing start. Timestamps over 1 ms into the future are invalid. |
| `square_held` | Physical Square is held and input is fresh. Always false for stale or disconnected input. |

For meter detection, require fresh connected input, `square_held`, and
`context.captured_ns >= context.controller.press_ns`. Reset tracking when the
press generation changes or freshness recovers. These checks prevent an old
buffered meter or a superseded physical hold from arming a new shot. Missing,
stale, released or disconnected input should skip meter detection while still
allowing a plain preview and neutral feedback. The green-meter profile applies
this gate; other scripts continue to receive frames and can inspect the same
snapshot. Capture and controller arrival timestamps do not establish when the
console rendered a frame.
The observed press timestamp is also limited by monitor cadence (about 100 Hz
in the verified capture); it is not a timestamp supplied by the controller.

Controller commands update a separate latest-only mailbox. They never call
`configure` or `update_settings`, reload scripts, or reset vision state. The
desktop independently rechecks input freshness and press identity before
transmitting meter feedback, including work that finishes after a release.

Optional module functions:

```python
def configure(settings):
    # Called once, after import and before opening the camera.
    pass


def update_settings(settings):
    # Called between frames with a new immutable settings snapshot.
    # Update configuration without resetting session or tracking state.
    pass


def close():
    # Best-effort cleanup on normal exit or processing errors.
    # Forced termination cannot guarantee this callback executes.
    pass
```

Live settings updates and `process` run serially on the processing thread.
The worker applies only the latest queued update before the next fresh frame,
calls `update_settings` when supplied, then acknowledges the revision. Scripts
without that optional callback receive the new snapshot in `Context.settings`.
The worker does not call `configure` again, reopen capture, reset frame sequence,
or reload the module. An exception in `update_settings` ends the session through
the usual error/cleanup path. Stop discards pending updates; a callback already
running must return before cleanup, and produces no later acknowledgement or frame.

Return an actual `apollo_cv.Result`, not a tuple, dictionary, coroutine or
Gtuner `GCVWorker` result. A malformed result, an exception, or a failed capture
ends the worker session with an error. Capture failure has no generated fallback.
`print()` and native stdout writes are redirected to the worker's diagnostic
stderr; stdout is reserved for the original Apollo IPC protocol.

Additional feedback profiles need an encoding defined alongside their GPC
receiver, including byte order, version, ownership and stale-data behavior.
The 255-byte limit accommodates the documented GCV buffer; by itself it does not
establish a USB carrier or grant transmission permission.
[ConsoleTuner GCV reads](https://www.consoletuner.com/wiki/index.php?id=t2%3Agcv_read)

## Optional green-meter feedback

Selecting [`green_meter.py`](../scripts/cv/green_meter.py) shows a compact
**Timing** control and **Auto-release Square** checkbox. Timing ranges from
`-150` to `+250` milliseconds and defaults to `0`. The control is saved as
`meterDelayMs` and takes precedence over the advanced JSON `delay_ms` setting
when starting this profile. Timing remains adjustable during live vision;
changes apply between frames without restarting capture or the script session.
Negative offsets
require prediction from recent meter motion; positive offsets add a wait after
observed contact. A processing-time measurement alone cannot calibrate the
capture, console and display delays.

Auto-release is off by default and is never restored from settings. It requires
fresh running CV and native feedback availability established by the application.
Detection runs only during a fresh physical Square hold. Each result carries
the controller identity used by the script; the desktop rejects meter commands
from a previous hold or a frame captured before the current press.
The intended availability gate includes verified delivery and the matching
receiver; a connected HID handle, accepted queue entry or compiled script is
insufficient evidence. Stop, closing CV, changing scripts, a worker fault,
expired CV data or loss of native availability clears the opt-in. Moving the
panel or selecting another tab preserves the current running session.

The matching original [GPC2 receiver](../gpc/apollo_green_meter.gpc) reads the
24-byte big-endian **APMG version 1** payload. It must observe a visible,
unscheduled meter during a physical Square hold before accepting that shot's
release deadline. It only sets Square to zero and never creates a press or
changes another control. Once released, Square stays released until the user
lets go physically; losing feedback must not synthesize a second press. The
[receiver reference](apollo-green-meter.md) defines the packet and every
cancellation/reacquisition rule.

The desktop's `MeterFeedbackRouter` validates the exact packet shape, checksum,
session, increasing source sequence, meter flags, shot ID and bounded timing.
It requires nonzero precise source timing. The source age must be less than
both the original packet lease and 75 ms; more than 1 ms into the future is
invalid. The host subtracts the elapsed age rounded up from the remaining
release delay, clamping at zero, and subtracts whole elapsed milliseconds from
the lease. Original source age also bounds the native queue deadline.

The router allocates a separate increasing **device sequence** for each session
and recomputes the checksum. On stop it can insert one same-session neutral
message with a new device sequence and a one-millisecond receiver lease,
without colliding with the Python script's next source sequence. The native
bridge keeps one latest pending payload and clears queued work on disconnect.
Cancellation is an attempted write; a write already issued cannot be recalled,
and neither queue acceptance nor a completed USB write proves execution on the
Titan or PS5. The GPC's bounded lease handles missing feedback. Preserve device
sequence continuity across a PROG reconnect while the receiver remains powered,
or establish a fresh worker session with physical Square up.

## Scheduling and resource bounds

The worker uses an explicit DirectShow OpenCV capture backend. The desktop's
device chooser must preserve DirectShow enumeration indices and recheck device
identity before start. Unplugging or reordering devices can change those indices.
Requested width, height and FPS are capture requests. The returned frame size and
measured received cadence are the evidence of actual behavior; driver properties
alone are not a guarantee.
[OpenCV capture API](https://docs.opencv.org/4.13.0/d8/dfe/classcv_1_1VideoCapture.html)

Capture runs on a dedicated thread. It owns one replaceable pending frame;
processing never drains a queue of old frames. The outgoing event writer has
one replaceable pending frame event and a bounded queue for lifecycle events.
A blocked desktop therefore cannot grow an unbounded result queue. Capture and
IPC are separated from the script callback, though Python's GIL and native
extension behavior still affect scheduling. This is not a hard real-time system.

Publishing a captured frame wakes the processing thread through a condition
variable. There is no periodic 2 ms polling sleep. Waiting checks and frame
publication share the same lock; multiple pending frames still coalesce into
one newest frame. The idle wait is bounded at 100 ms, and Stop is checked again
before invoking a callback. Capture keeps its separate, read-only owning copy.

Frames already 250 ms old at processing start are skipped. Results whose source
frame is at least 250 ms old when processing finishes are discarded. Capture
sequence and source timestamp are retained rather than replaced with send time.
The host must independently check freshness after IPC, because an OS pipe or
paused desktop can still delay delivery.

The host keeps the original millisecond compatibility checks and additionally
validates a supplied nonzero `capturedNs`: future timestamps beyond 1 ms are
invalid, and a source at least 250 ms old or older than the previously accepted
precise timestamp is discarded. Both age checks bound availability. Missing or
zero nanoseconds remain usable for legacy preview results, but cannot enable
the APMG output route's stricter 75 ms source-age contract.

Preview JPEGs follow the requested capture frame rate up to 60 FPS,
independently of higher capture/script rates, and fit within 1920 by
1080 pixels, preserving aspect ratio without upscaling smaller sources. JPEG
quality is 92 and each image is limited to 3 MiB. Capture-only mode and the
bundled scripts retain the source detail until this shared display encoding
step. Custom scripts control their own `Result.preview` resolution; returning
a smaller image still produces a smaller preview. Inference uses the original
capture frame in Python, independently of display scaling. Encoding and display
take additional time; preview throttling does not impose a script FPS limit.
The desktop scales the image to its panel using physical display pixels, so
Windows display scaling does not introduce a second low-resolution image.
JPEG decoding runs on a dedicated desktop thread with one replaceable pending
JPEG and one replaceable decoded image. The decoder posts one notification
when its output slot becomes occupied. The UI takes the newest image and
discards expired results. Hiding Live view suspends desktop decoding for
the normal capture worker. When the worker supports preview control,
hiding Live view or switching to another dock tab also pauses JPEG encoding
and image transfer. Capture, script callbacks, recording and feedback continue.
Internal builds keep worker previews available for Dataset Studio.
Reopening Live view resumes display without restarting capture. Stop,
faults and restart invalidate in-flight decodes.
Controller feedback callbacks run before scheduling this display work.

The offscreen `cv_preview_roundtrip` test feeds synthetic 1080p frames into
the Python worker and checks the colors, preview sequence, continuing feedback
and dock tab changes in Qt. It exercises communication and display without
opening a physical camera.

The worker takes one contiguous, read-only copy from the capture driver.
An unmodified preview that returns the exact input frame can share that
copy with the encoder. The worker still detaches plugin-owned previews,
including read-only views, to allow buffer reuse on the next callback.
The bundled scripts skip drawing on frames without a display request. The
opt-in Auto Swing recorder drops a frame before building its diagnostic row
or copying pixels when the queue is full. Its drop count still advances.

The JPEG encoder releases the input pixels after each encode. The encoder
and output writer block while idle and wake on new work or shutdown.
The processing loop still checks Stop and pipe failure if the camera stalls.
The worker tests cover capture lifetime, output draining and idle shutdown.

The preview scheduler uses a monotonic nanosecond deadline, preserving cadence
through normal 59.94/60 Hz capture jitter and discarding missed deadlines after
a stall. It never queues old pictures to catch up. Preview identity follows the
source sequence, so two frames sharing a coarse Windows timestamp remain
distinct. The desktop shows the selected **FPS target** beside the received
frame dimensions. This is a requested capture setting, not a measured display
rate or a guarantee that every frame is displayed. The former paint-time FPS
counter and its timestamp history have been removed. During capture without
vision, the label stays steady and is updated only when its text changes.
**Script** result FPS, processing time and result age remain available while
vision is running. Frame freshness checks operate independently of this label.

### Measuring processing cost

The bundled `frame_diagnostic.py` returns an unannotated copy of the source
frame on display frames only. The worker applies the shared 1080p display bound with area resampling
only for larger sources. It performs no brightness analysis or overlay drawing;
timing remains in Apollo's metrics below the video. Every script still receives
the full captured image.

**Processing** measures the Python callback plus result validation with a
high-resolution duration clock. Capture waiting, the capture ownership copy,
handoff to the script, the worker's later preview resize/JPEG encoding, IPC and
painting are outside that number. Any resize or annotation performed by the
script remains included in Processing. **Result age** begins when the driver returns a frame and uses the
Windows uptime clock; it cannot establish sub-millisecond hardware latency.
A 60 fps source supplies a new frame about every 16.67 ms, regardless of whether
a script takes 1 ms or 3 ms to process it.

Run `.deps/ApolloPython/Scripts/python.exe tools/cv/benchmark_preview.py`
to compare base64 and binary packet sizes and serialization times. It alternates
both methods using the same precompressed synthetic JPEG, checks that the
metadata and JPEG bytes match, and reports median and p95. The benchmark
excludes camera reads, compression, pipe delivery, desktop processing and display.

Local Windows comparison on December 12, 2026 with Python 3.12.10 and
OpenCV 4.13.0, using 200 measured iterations after five warmups per method
and image. Times include base64 conversion on the legacy path.

| Synthetic 1080p image | Format | Packet bytes | Median ms | p95 ms |
| --- | --- | ---: | ---: | ---: |
| Interpolated noise | JSON + base64 | 856,474 | 2.607 | 2.969 |
| Interpolated noise | APJ1 | 642,405 | 0.090 | 0.137 |
| Full noise | JSON + base64 | 2,688,858 | 9.195 | 10.571 |
| Full noise | APJ1 | 2,016,693 | 0.386 | 0.493 |

The offline Python and Qt fixtures also exercise exact JPEG preservation,
fragmented and malformed frames, stale timestamps, plugin buffer reuse,
panel hide/show, stop and restart. Hardware latency remains unmeasured.

For a bounded measurement of the actual worker stages, stop CV in Apollo, then
run this from the checkout with the capture source's index and new output path:

```powershell
./.deps/ApolloPython/Scripts/python.exe tools/cv/profile_capture.py --device 0 --seconds 12 --script scripts/cv/frame_diagnostic.py --api-path python --output artifacts/cv-profile.json
```

This live-camera profiler supplies no Titan controller updates. Selecting
`green_meter.py` therefore measures its idle preview/neutral-feedback path,
not held-shot detection. Use the diagnostic script for ordinary capture-stage
measurements; synthetic held input belongs only in explicitly offline replay
tools, never in this live-camera profiler.

The profiler defaults to 1920x1080 at 60 fps; `--width`, `--height` and `--fps`
override the requested mode. It reports the driver's mode and separately
measures capture reads and results. It discards the first two seconds and records mean, median, p95 and maximum
timings. `copyMs` covers capture preparation from driver return to just before
publication (including validation and the owning copy, excluding the publication lock);
`handoffMs` includes that work plus the wait until the processing thread takes
the frame. `processingMs` is the same callback measurement as Apollo's UI.
`previewMs` covers synchronous preview encoding (zero with the asynchronous
encoder); `previewEncodingMs` reports actual encoder time separately.
`encodeEnqueueMs` covers event serialization and enqueueing. The profiler
reports the preview transport in `previewTransport`. `workerMs` spans driver return through event
enqueueing. These overlapping stages must not all be added together.

Output uses the normal bounded event writer directed to a discard sink, so this
tool does not measure pipe delivery to Apollo, image decoding, painting, HDMI
transport or display latency. Instrumentation adds a small amount of work.
Run comparisons sequentially with the same source and script workload; record
tail timings as well as averages. `--save-frame path.png` optionally preserves
one real frame for offline comparisons. The tool stops after 5–30 seconds of
capture, with a 65-second process deadline for blocked startup or callbacks.

| Limit | Value |
| --- | --- |
| Start/stop/settings/controller command | 64 KiB including newline |
| IPC event | 4 MiB + 64 KiB, excluding 4-byte length. Binary frame metadata is limited to 64 KiB. |
| Settings/command tree | 4,096 values; depth 12; string 8,192 characters; key 512 characters |
| Script entrypoint | Existing absolute `.py` path; entrypoint at most 1 MiB |
| Capture request | Device index 0..31; width 16..3840; height 16..2160; FPS 1..240 |
| Actual frame or preview image | BGR `uint8`, dimensions 1..3840 by 1..2160 |
| Encoded display preview | JPEG quality 92; up to 1920x1080, 3 MiB; base64 up to 4 MiB |
| Pending capture frames | 1 |
| Pending settings snapshots | 1; newer revisions replace unapplied older ones |
| Pending controller snapshots | 1; press generations survive release/repress coalescing |
| Pending result events | 1 |
| Pending lifecycle events | 8 |
| Feedback | 255 bytes |
| Source-frame age | Under 250 ms before and after processing; host also checks after delivery |
| APMG output source age | Under `min(original lease, 75 ms)`; nonzero QPC capture timestamp required |
| Controller input age | Under 75 ms; native QPC input timestamp required for a held state |

The desktop supervises worker startup, stalled frame delivery and shutdown.
Result and preview validity expire independently after 250 ms; a newer result
without an image cannot keep an old preview looking live. The desktop retains
the most recent preview and its original capture timestamp when coalescing
result events. A one-second gap without fresh results stops the worker, separate
from the shorter validity interval. Startup allows 60 seconds; normal Stop
allows two seconds before forced cleanup. The Windows job caps aggregate
process committed memory at 4 GiB; this is not a limit on dedicated GPU memory.
Parent stdin EOF requests stop. A driver call or script callback can block;
the desktop must enforce its stop timeout and terminate the owned process job
when graceful shutdown does not finish. Job cleanup also applies when Apollo
exits. No Python-only mechanism guarantees interruption of a blocked native call.

## IPC reference

Launch a selected interpreter without inherited Python path configuration:

```text
python.exe -I -u tools/cv/worker.py --api-path C:/path/to/Apollo/python
```

`--api-path` names the absolute directory containing `apollo_cv`. Source and
deployed layouts also have explicit relative discovery as a fallback. The
worker waits for a start command before importing NumPy/OpenCV, loading user code
or opening capture. The desktop can establish job limits before sending start.

Stdin uses UTF-8 JSON followed by `\n`, with exact fields:

```json
{"version":1,"command":"start","deviceIndex":0,"scriptPath":"C:/scripts/vision.py","settings":{},"width":1920,"height":1080,"fps":60}
```

An empty `scriptPath` starts capture only: no user module is imported and frames
contain preview pixels with empty feedback. The desktop uses this mode initially.
After startup, Stop, vision, live settings and controller updates are accepted:

```json
{"version":1,"command":"vision","revision":1,"scriptPath":"C:/scripts/vision.py","settings":{}}
```

Vision revisions increase independently of settings revisions. An empty path in
this command stops vision. The worker retains its open capture device, configures
the script on the processing thread and acknowledges with `vision_state` containing
`revision`, boolean `running` and string `error`. Load or process exceptions in
this mode disable vision and resume raw preview. Blocking native calls or hung
scripts still require the bounded worker shutdown; this is not process isolation
between capture and script execution. Frames include `visionRevision`; the host
rejects feedback from prior revisions and suppresses all feedback while a change
is pending or vision is off. Stop capture remains available during configuration.

```json
{"version":1,"command":"stop"}
```

```json
{"version":1,"command":"settings","revision":1,"settings":{"delay_ms":-90}}
```

Each settings command contains a complete replacement JSON object, not a patch.
Its revision is an integer from `1` through `2147483647`, strictly increasing
within this worker session, including commands later superseded by another
update. The command reader validates and freezes snapshots without invoking
script code. Only the latest queued snapshot is applied before a fresh frame;
superseded revisions receive no acknowledgement. Stop, parent EOF and invalid
commands discard any pending update.

Physical controller updates use a separate command and sequence:

```json
{"version":1,"command":"controller","sequence":1,"receivedNs":123456789000,"pressNs":123450000000,"pressGeneration":1,"connected":true,"squareHeld":true}
```

The shown timestamps are illustrative: actual timestamps must come from the
native QPC read clock. Exact fields are required. `sequence` is a positive
integer at most `9007199254740991`; `pressGeneration` is nonnegative with the
same maximum. The timestamps are nonnegative signed-64-bit integers. Booleans
are required for `connected` and `squareHeld`. Sequences strictly increase,
generations never decrease, and nonzero `receivedNs` never goes backwards,
including across disconnected snapshots. Connected input requires a positive
`receivedNs`; held Square additionally requires a positive generation and
`0 < pressNs <= receivedNs`. A released connected snapshot can retain its last
press timestamp and generation. Disconnected snapshots require both timestamps
zero and `squareHeld: false`; their sequence and generation remain available.

The reader replaces the pending controller snapshot without sending an ACK.
Before each processing callback, the worker computes freshness from
`time.perf_counter_ns()`, preserving the input timestamp and generation while
forcing stale `square_held` false. Stop, EOF and invalid commands discard both
controller and settings mailboxes.

Duplicate fields, unknown fields, unsupported versions, booleans where integers
are required, non-finite numbers and oversized commands are rejected. There is
no live change of script or capture source: those still require a new session.

Stdout messages have a four-byte unsigned little-endian payload length.
By default the payload is UTF-8 JSON. Every event includes `version: 1`.

The desktop sets `APOLLO_CV_PREVIEW_TRANSPORT=APJ1` for its worker process.
With this capability, a frame carrying an image uses a single payload made
of the four ASCII bytes `APJ1`, a four-byte unsigned little-endian metadata
length, that many bytes of UTF-8 JSON and the original JPEG bytes. The metadata
omits `previewJpegBase64` and requires `previewSequence` and `previewCapturedMs`
for the image's own source frame. Image size, dimensions, age and sequence
limits apply to both paths. No other event uses this envelope.

Older workers ignore the capability. An updated worker launched by an older
desktop continues to use JSON and base64. No script, setting or start command
changes are required.

An APJ1 worker that advertises `previewControl: true` in `ready` accepts
`{"version":1,"command":"preview","enabled":false}` to pause display work.
Changing `enabled` to true resumes it. The desktop coalesces pending visibility
changes behind existing writes. The command does not change script or settings
revisions. Unrequested frames set `Context.preview_requested` to false.

| `event` | Additional fields |
| --- | --- |
| `ready` | `pythonVersion`, `opencvVersion`, `deviceIndex`, `width`, `height`, `fps`, `backend`, `scriptPath`. Sent after script configuration and camera open succeed. Capture properties describe reported settings. |
| `frame` | `sequence`, `capturedMs`, optional `capturedNs`, `completedMs`, `processingMs`, `width`, `height`, `previewJpegBase64`, `feedbackHex`, optional `controller`. New workers always send `capturedNs` and `controller`; older workers may omit them for preview compatibility. |
| `settings_applied` | `revision`. Sent after the latest settings callback succeeds, or after replacing the context snapshot if the callback is absent. Stop suppresses acknowledgements from callbacks still running when Stop arrives. |
| `error` | `message`, bounded to 1,000 characters. |
| `stopped` | No additional fields. Graceful terminal notification; crash/kill may omit it. |

`completedMs` uses the same Windows uptime clock as `capturedMs` and is recorded
after the callback and result validation. `processingMs` uses a high-resolution
duration counter and excludes preview encoding and IPC. Empty preview strings
mean no new preview; empty feedback strings mean no feedback for that result.
Hexadecimal is lowercase and has at most 510 characters. Source-frame sequences
can skip because both capture and result buffering retain only the latest item.

The frame's `controller` object has exactly seven fields: `sequence`,
`receivedNs`, `pressNs`, `pressGeneration`, `connected`, `fresh`, and `squareHeld`.
It serializes the exact immutable snapshot passed to `process`, even if newer
controller input arrives during that callback. No input produces a default
object with zero counters/timestamps and false booleans. Controller freshness
in a frame event describes processing start; it cannot renew input freshness
at delivery. The desktop ages the timestamp again and compares the generation
and press timestamp with current native input before allowing meter output.
Legacy frames without controller metadata remain usable for preview, but cannot
authorize the physical-hold feedback route.

`capturedNs` is a nonnegative JSON integer, retained as a 64-bit integer by the
desktop; it is not converted through a floating-point timestamp. `0` or absence
means unavailable. QPC ticks are converted with integer quotient/remainder
arithmetic so multiplying a long uptime by one billion cannot overflow during
the intermediate calculation. CPython 3.11+ on Windows shares this QPC epoch
across processes. The host rejects malformed, negative, fractional or out-of-range
nanoseconds and never replaces an old capture timestamp with receipt time.
[Qt JSON integer precision](https://doc.qt.io/qt-6/qjsonvalue.html#toInteger).

## Trust and verification

This milestone runs **explicitly selected trusted local Python scripts**. Those
scripts have the Windows permissions of the user running Apollo, including
ordinary filesystem, network and subprocess access. An interpreter environment
and a separate process are not a security sandbox. The manifest catalog does
not auto-run plugins or grant these scripts a pretend capability sandbox.

The Windows job provides process ownership and cleanup; it does not turn
arbitrary Python into untrusted code safe to run. Additional platform containment
is separate work before offering untrusted third-party plugin execution.
[Windows Job Objects](https://learn.microsoft.com/en-us/windows/win32/procthread/job-objects)

Run the offline contract suite with the CV environment:

```powershell
.deps/ApolloPython/Scripts/python.exe -I tests/unit/cv_worker_tests.py
```

The suite uses explicitly named fake capture objects only inside tests. It checks
invalid commands, process framing, feedback limits, read-only pixels, immutable
settings, latest-frame behavior, precise timestamp propagation, the Windows
QPC/performance-counter epoch, live settings coalescing and lifecycle, controller
freshness and press generations, exact per-frame controller identity, errors
and cleanup. The C++ host suite checks
legacy timestamps, precision, future/old/regressing timestamps and lifecycle
behavior. Those generated test pixels
are not a live capture result. Real-device verification must separately show the
selected source's actual frames and stop/restart behavior in Apollo.


## Minecraft fishing profile

`minecraft_fishing.py` uses the separately gated APFI v1 L2 pulse receiver. See
[the fishing guide](apollo-fishing.md) for its UI, timing, watchdog and packet contract.
Generic script feedback is still local-only; enabling this first-party profile
does not grant other scripts permission to send controller output.
