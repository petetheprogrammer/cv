# Green meter vision script

## Outlined-bar tracking on deep shots

Outlined bar can follow the white fill when the green window is invisible.
When a court marking interrupts both side contours of an acquired meter,
the detector looks near its last position for one moving white fill with a
V-shaped base. It checks the head and both side rails in the new frame and
requires the measured tip and notch to agree with the bright fill. A missing
head, missing fill or competing fills prevent this recovery. The diagnostic
search value for a successful recovery is `local_pixel_fit`.

On three recorded solo-practice shots, replaying the same frames from 420
through 670 ms produced 31 outlined observations across 40 frames, up from
24 with the 0.4.16 detector. These counts describe that capture setup and
jump shot. A release percentage needs separate in-game tuning. Shot distance,
animation and capture latency can change the result.

## Visible green-zone experiment (November 3, 2026; local only)

The staged Auto Green controls add **Meter style → Visible green zone** and a
**Release point** percentage. This opt-in CPU detector pairs a compact green
cap with the current bright white fill and its V-shaped bottom notch. It avoids
mistaking the neutral gray court visible through a transparent meter for fill.
Every observation requires both current endpoints; missing, clipped or ambiguous
meters return no observation. Hidden green zones and dim/nonwhite fills are not
supported by this mode. The existing outlined-bar and legacy green-entry modes
keep their existing behavior and defaults.
The fill search is independent of green-window width, including a two-pixel,
two-row or three-pixel one-row window; a shrinking target must not crop out the
larger white ribbon. One isolated green pixel still cannot establish a meter.

### Fadeaway tracking correction

A lossless 20-second owner recording contained 1,196 frames and no recorder-queue
drops. The fadeaway's cap repeatedly shrank to four pixels wide and fell below
the old five-pixel component cutoff. The cap path now accepts widths down to two
pixels with at least three supported green pixels, retaining the independent
current bright-fill, V-notch, span, clipping and ambiguity checks. Adjacent cap
fragments merge only when they measure the same current fill and endpoints.
It never carries a prior observation through missing pixels or fabricates fill
progress. Legacy detector component defaults remain unchanged.

Discovery uses a two-by-two OR-pooled green mask, preserving every source-pixel
parity. Candidate color, shape, white bridges and output coordinates are refined
at full resolution in small regions. Source images are unchanged and candidate
work remains bounded on noisy frames. This does not smooth or delay the meter.
On the recorded 120-frame flickering interval, the old detector found 73 frames;
the correction found all 120 without losing an old positive. Over the full
recording, detections increased from 563 to 611 with no lost old positives.
The replay's median detector time fell from roughly 8.3 to 4.3 ms on the affected
section; these are measurements of this clip/PC, not an all-court accuracy claim.
Manual capture shots and an offline replay are not licensed auto-release timing
acceptance. The owner's newer 55% / 4 ms tuning is retained for live testing.

Synthetic fixtures cover moving tiny caps on both pixel parities and odd frame
dimensions, split-cap deduplication, multiple meters, missing fill/notch and
immediate disappearance. Local run `261103184053-ddc0e9` passed six focused Python
files: 537 passed, three optional fixture skips and no failures. The 24-module
embedded runtime passed source/integrity/import checks, cipher vectors,
controller compilation, shadow-import rejection and the commercial-boundary
integration check. The installed embedded worker independently replayed all
120 affected frames without dropping a detection (roughly 4.3 ms median on
this PC). Only its EXE and module manifest were replaced locally; their prior
versions and the unchanged profile were backed up. The native app, packages,
controller receiver, per-script license checks and output formats are unchanged.
The current user tuning remains 55% / 4 ms. No GitHub run or public update was
requested. The normal licensed app restarted successfully, restored its sign-in,
reconnected Titan and loaded live 1080p60 vision with the new worker. Auto-release
remained off after the restart; live post-install shot accuracy remains to be
checked by the owner.

Release point ranges from 10 to 100 percent of the independently measured
cap/top-to-notch span, starting at the bottom. Lower values release earlier;
100 percent retains the full-top target. **Timing** adds a signed millisecond
adjustment. Both changes apply to the next shot; changing them during a hold
does not move that hold's release point. Titan and Remote Play store separate
percentages and timing offsets. The legacy green-entry mode uses Timing only.
Changing detection style requires stopped vision. Selecting Visible green zone
chooses CPU and clears the optional locator path, without deleting model files.

The measurement-only customer adapter still emits unmodified source coordinates.
Percentage calibration and release planning remain native, behind the existing
Auto Green package, lease, physical-hold and source-freshness checks. APMG/APGD
wire formats, other script permissions and Titan Universal are unchanged. A
new tested customer build and matching native descriptor registration are still
needed before this staged engine change can be used in a customer release.

Private offline NBA 2K27/Titan practice found gray-background contamination and
outline losses on the right side. General outline experiments were rejected;
their broader threshold changes are not included. The visible-zone candidate
with a 42 percent point and 0 ms offset produced three consecutive Excellent
center threes at roughly 24 feet. This is a setup-specific observation, not a
universal default or a claim of complete court coverage. The private trial used
a DirectShow capture tool and bounded synthetic shots; normal licensed-client
capture/output acceptance remains separate. No update is published by this work.
The later eight-shot set after the tiny-window fix contained four Excellent,
three Slightly Late and one strongly Early result. Locations and settings varied
during these experiments; these sets are not a controlled accuracy comparison.
No three-in-a-row acceptance at every three-point region is claimed.

Pixel fixtures cover moving meters over gray backgrounds, multiple meters,
missing caps, missing notches and clipping. Planner fixtures cover normalization,
loss cancellation and next-hold setting changes; the native parity replay covers
the same trajectories. The exact implementation commit `3f68700` passed five
focused desktop CTests, including paid runtime, native/reference parity,
receiver, feedback routing and controls. Local run `261103171322-db1466` built
the desktop with eight jobs; it is development evidence, not release approval.
Six focused Python files passed 134 tests, with three optional capture fixtures
skipped. The private receiver was removed afterward: the original 6,636-byte
Universal image was restored, other slot metadata stayed unchanged, and a fresh
native runtime report confirmed Universal active in slot 1.

The owner subsequently requested replacing Auto Green in the normal local
customer installation for testing. The exact tested native build and 24-module
embedded Python runtime were installed there, with the previous app and
`cv.ini` retained together in a local rollback folder. This local profile selects
Visible green zone, 42 percent and 0 ms; these are this setup's test values,
not new customer defaults. The independent embedded-runtime integration check
passed, including source-free imports, cipher vectors, controller compilation,
shadow-import rejection and the commercial boundary.

Matching signed `meter-local-20261103.1` descriptors for Auto Green and Aim
Engine were registered because they share the native implementation fingerprint.
The deployed backend verified their signatures on an isolated restored database;
the exact registration was rehearsed and repeated for idempotence. Existing
database rows, accounts, grants, schema, agent state and service processes were
preserved. Auto Swing's descriptor is unchanged. No entitlement was added and
no synthetic GitHub approval was used against the live database. This is a
local preview installation, not full release verification or publication.
After the owner signed in, the normal customer app opened the licensed controls
with Visible green zone, CPU, 42 percent and 0 ms selected. Start vision completed
through the normal capture and engine preparation flow, retaining Universal in
slot 1. The installed embedded adapter ran the live 1080p60 capture at roughly
60 script FPS, the output control became available, and a current shot meter
was visibly tracked. The owner then enabled auto-release while testing. This
confirms the local licensed startup and live detection path; a controlled
shot-accuracy comparison and full-court acceptance remain outstanding.

The customer distribution now uses the measurement-only adapter plus separately
licensed native Auto Green planning. This page also documents the retained owner
Python reference implementation. See [separate script licenses](licensed-products.md)
for the local implementation status and pending live acceptance.

[`scripts/cv/green_meter.py`](../scripts/cv/green_meter.py) is an original Apollo
Python script for the meter in the two supplied `greenbar` screenshots. It
waits for a fresh physical Square hold, then tracks the outlined straight bar
and its moving white fill. The default target is the full bar's inner top,
independent of whether the green zone is visible. It measures remaining distance
and recent fill speed to plan Square release. While Square is held and a meter
is detected, the preview shows a thin cyan detection box and a green line at
the measured release target, following `greenbar/heliosbarpic.png`. The marks
follow current detections and disappear on detection loss or button release.
The green line identifies the target; it is not confirmation of an in-game
green shot. No brightness filter or statistics block is added.

Drawing happens on the preview copy after detection and planning. Detector
pixels, recorded source images and controller feedback remain independent of
the marks. Offline rendering on a saved 1080p frame took about 0.02 ms median
for the two marks alone, excluding frame copy, encoding and display. Evidence:
`artifacts/meter-preview-outline/verification.json` and
`preview-gameplay-481.jpg`. Restart vision once after installing this script
update so the Python worker loads it.

The September 12, 2026 update adds optional **CUDA for broad bar searches** and
predictive full-bar release for every timing sign, including zero. Local shape
validation, tracking and the small motion fit stay on CPU. Use **1080p** for this
meter and start calibration at the user's selected **0 ms** baseline. CUDA can
reduce search time; it does not guarantee detection of every animation or a
successful green shot.

On September 16, a live test of the transparent-outline fix started at
**-220 ms** on this 1080p/60 CUDA setup. The user reported **Green / excellent**
most often. A later UI check found a user adjustment to **-266 ms**, which was
preserved; timing was not recorded continuously. Native input/output monitoring
confirmed automatic releases while Square remained physically held. These are
calibration observations for this setup, not universal offsets or a guarantee
for every shot animation.

The corresponding controller script is
[`gpc/apollo_green_meter.gpc`](../gpc/apollo_green_meter.gpc). Read its
[receiver and feedback contract](apollo-green-meter.md) for physical-button
gating, the release latch, and the exact 24-byte APMG message format. The Python
script does not open a Titan, press Square, select a memory slot or issue USB
commands. Apollo's [native GCV transport](titan-two-gcv-usb-reference.md) has now
delivered all 14 diagnostic boundary lengths through Windows HID with Gtuner
closed, verified by the receive-only APCV probe. The matching GPC is installed
and its active identity verified in **slot 3**. A subsequent real USB capture
confirmed automatic Square release during two physical holds: Titan's output
became zero while its input remained fully pressed. Game timing and whether a
particular shot lands in the green window still need calibration.

## Processing selection

### Trained meter locator (September 20, 2026)

Green Meter can now use a lightweight **YOLO11 nano model on CUDA** to locate
the bar. The selected model was trained on the user's `Vision.v1i.yolov8-obb.zip`;
the audit found early, partly filled and full meters. The original ZIP remains
unchanged. Apollo then measures the visible outline, inner full-bar top, white
fill and bottom notch in the original capture pixels. A predicted rectangle or
a green-colored cap alone cannot schedule a release.

The current local manifest is:

`C:/Users/Peter/Desktop/models/green-meter-v1/run-20260920-112526/green-meter-locator.json`

Stop vision, select `green_meter.py`, then set **script settings > Advanced**:

```json
{
  "meter_model": "C:/Users/Peter/Desktop/models/green-meter-v1/run-20260920-112526/green-meter-locator.json",
  "meter_confidence": 0.45,
  "meter_backend": "cuda",
  "target": "bar_top"
}
```

Start vision and check the Script log for `CUDA meter model
green-meter-locator.onnx`. The desktop's **Timing** control supplies the signed
offset separately; selecting this model does not choose a new calibration.
For controller release, activate **Apollo Green Meter v1.00** in its installed
slot and enable **Auto-release Square**. Existing slot-3 installations continue
to work; the same receiver is now accepted in any available slot. No GPC
reinstallation is needed for this host change. Search still
requires fresh physical Square input, including when testing the preview only.

With `meter_model` configured, both **Auto** and **CUDA** require ONNX Runtime
CUDA successfully initialized; **CPU** is rejected instead of quietly running
the model there. This uses the existing Apollo aim/CUDA environment. The CuPy
rail-mask setup helper below does not install ONNX Runtime. Keep the JSON and
its referenced ONNX together; the loader checks its SHA-256, single `meter`
class, input shape and letterbox preprocessing. Stop vision before changing
the model or confidence. Timing still updates live for the next acquired shot.
Remove `meter_model` and `meter_confidence` to restore the detector described
under **Outline search without a model** below.

The model checks the first frame of each hold and after loss of tracking.
Between checks, the script remeasures **fresh source pixels on every frame**;
it may reuse only the search rectangle for at most five frames and 75 ms.
The rectangle follows measured motion. Missing fill/geometry forces another
model check, and missing or ambiguous observations cancel a pending release.
Multiple model candidates are not resolved by arbitrarily selecting one.
The periodic model check can discover a second candidate that was not visible
inside the previous tracking region.

Use **1080p** with this version: pixel geometry is calibrated for the supplied
upright ribbon (model candidates 15–85 px wide and 90–350 px tall). Candidates
in the top third or cut off at a frame edge are excluded. Unlike the older
rail search, neural inference letterboxes the entire frame to 640 × 640,
then rejects top-third candidates. This matches its training preprocessing.
Small geometry regions and motion fitting stay on CPU with two OpenCV threads.

On 39 held-out positive images, the complete locator-plus-measurement path
produced valid observations on **35**, versus **32** with the old detector.
Across all 212 images, including training images, that was **166 versus 138**
(30 recoveries and two regressions). It produced no valid observations on 26
bar-free validation/test crops. These crops are derived from the same footage,
not an independent no-meter gameplay recording. Four held-out positive images
still failed; this is not 100% detection or a measurement of shot accuracy.

On this RTX 3070, independent-frame acquisition took 11.4 ms median, 16.5 ms
p95. A translated-real-frame replay with tracking took 1.44 ms median on the
tracking-only frames; periodic model-check frames took 11.0 ms median. These
figures exclude capture, preview, USB and console latency. FP32 was retained
because the tested FP16 export was slower on this setup. Reproduction,
training provenance and limitations: `artifacts/meter-model-addition/README.md`.

### Outline search without a model

Open **script settings > Controls > Processing** with `green_meter.py` selected:

| Choice | Behavior |
| --- | --- |
| **Auto (recommended)** | Try CUDA for broad full-bar searches; use CPU if CUDA is unavailable or fails, and report the fallback in the Script log. |
| **CPU** | Use the existing CPU detector throughout. No CUDA packages are required. |
| **CUDA** | Require the CUDA search backend. A setup or execution failure is reported instead of silently switching to CPU. Small tracking regions still use CPU. |

Stop **vision** before changing Processing; capture can keep running. **Timing**
remains adjustable during vision. The control shares the Advanced JSON's
`meter_backend` key rather than saving a competing value, and changing it
preserves other script settings. Scrolling over it does not change its value.

The default settings are:

```json
{"target": "bar_top", "meter_backend": "auto", "delay_ms": 0}
```

CUDA builds the broad rail mask only for search images of at least **300,000
pixels**. Its kernels combine grayscale conversion, brightness thresholding and
the vertical opening used to find rails. Transfers and synchronized download
are part of that operation. CPU code then measures the same inner top, bottom
notch and white tip. Small local tracking regions and velocity fitting remain
on CPU because GPU dispatch and transfers would add overhead there.

CUDA context creation, kernel compilation and a 720-row search-buffer warmup
(the lower two thirds of 1080p capture) happen when
vision starts, before a shot is processed. A later capture-size change can
resize the reusable buffers. The **Advanced > Script log** reports the actual
backend and any fallback; selecting CUDA does not mean every calculation runs
on the GPU.

Green Meter limits OpenCV to **two CPU threads** while the script is loaded,
including the worker's OpenCV preview operations. This replaces OpenCV's
16-thread default on the current Ryzen 7 PC; it is not a limit on all Apollo or
Windows CPU activity. The previous OpenCV setting is restored on script close,
reconfiguration, or failed initialization. The Script log includes the active
thread count alongside the actual CUDA device. Timing remains adjustable live.
This reduces CPU parallelism, but does not diagnose or resolve WHEA hardware
errors or guarantee hardware stability.

The optional [setup helper](../tools/setup-meter-cuda.ps1) installs pinned,
hash-verified Windows x64 wheels into an existing Apollo CV environment and
runs a real CUDA/CPU mask comparison:

```powershell
./tools/setup-meter-cuda.ps1
```

Its default interpreter is `.deps/ApolloPython/Scripts/python.exe`; use
`-PythonPath` for another Apollo virtual environment. The helper supports
CPython 3.11-3.13 and requires the base NumPy/OpenCV setup plus a compatible
NVIDIA GPU and driver. It does not replace the installed OpenCV package with a
CUDA build. CPU and Auto fallback remain available without these optional
packages. See [measurements and reproduction](gpu-meter-benchmark.md).

## Timing adjustment

Select `green_meter.py` in Apollo's Computer Vision panel and adjust the compact
**Timing** control while CV is running. Capture keeps running and **Auto-release
Square** stays enabled. The desktop supplies the value as the script's
`delay_ms` setting; direct API callers can provide:

```json
{"delay_ms": 0}
```

Valid values run from **-350 to +250 milliseconds**, with zero as the default.
Updates apply between processed frames without restarting Python, capture or
the feedback session. If a meter is already being tracked, its current timing
offset stays unchanged; the latest selected value applies to the next acquired
meter cycle. A release already scheduled for this shot is not changed by the
control. The value is saved automatically.

| Setting | Behavior |
| --- | --- |
| `0` | Predict when the white fill reaches the measured inner top and schedule release at that estimated time. |
| Positive, such as `25` | Schedule release 25 ms after estimated contact; once contact is observed, anchor the remaining wait to contact. |
| Negative, such as `-20` | Schedule release 20 ms before estimated contact. |

For late shots, move Timing toward a more negative value; for early shots,
move it toward a more positive value. Adjust between shots and compare several
attempts at each value. Zero is an uncalibrated default, not a measured setting
for this capture setup. The early range extends to -350 ms so a capture/game
delay larger than 150 ms does not force the control against its lower limit.
Historical +20, -90 and -110 ms results came from earlier predictors or target
definitions and do not calibrate this version. The full-bar inner top is above
the former green-entry target, so the same offset refers to a different endpoint.

A timing offset does not remove capture or console latency. Full-bar prediction
at every timing sign requires at least three distinct frame times over
24 ms, prior white fill below the target, initial travel greater than 4 pixels or
18% of meter width (whichever is larger), consistent upward progress, and the meter
remaining visible. The script cannot release before it has that evidence. A
60 fps video source still supplies observations approximately 16.67 ms apart.
Choose the offset using repeated real shots; the two still images cannot
determine an optimal number or measure the game's capture delay.

Connection details expose **Physical Square** and **Titan Square output** from
the existing native input/output monitor. Output changing to released while
physical Square remains held verifies that the receiver acted. It does not
establish when the console received the release or whether the shot was green.

The planner uses the high-resolution `Context.captured_ns` driver-return clock
when available and otherwise the older `captured_ms` clock. Scheduled feedback
contains a remaining delay relative to that source frame. The host subtracts
time already spent processing and transporting that result before transmission.
The full-bar planner retains at most **24 observations over 160 ms** for travel
and arming evidence, fitting recent motion from the latest **80 ms**. It normally
fits linear motion. With at least five samples over 48 ms, it can use a bounded
quadratic fit when clear curvature improves the fit beyond pixel noise and
the linear fit has more than one pixel of error and curvature improves RMS error
by at least half a pixel, while staying within supported speed and forecast
bounds. This prevents pixel rounding from inventing a future
stall and cancelling an otherwise consistent rising fill. It does not assume every
shot accelerates.

Before contact, a release countdown is sent only when the estimated release
is within **80 ms**. New evidence can move a still-future deadline earlier or
later. Contradictory motion, loss of the meter or a time-based stall check can
cancel a future timer; the stall check spans at least 24 ms rather than a fixed
number of frames. A deadline that is already due cannot be undone by a later
estimate: the Titan may already have released Square. Continued fresh tracking
is required, and late video evidence cannot reverse a completed output release.

## Detection and recovery

Meter search is idle while Square is released. Apollo forwards physical input
from the Titan's `0x13` monitor stream into immutable `Context.controller`
snapshots; GPC-modified output is never used as the gate. Input expires after
75 ms. Every observed Square rising edge gets a new generation in the native
USB thread, so release/repress transitions survive coalescing between camera
frames. A new press resets location, fill history and pending release; it also
applies any pending live Timing value. Frames captured before the current
observed press cannot start tracking. Releasing Square, disconnecting or losing
fresh input skips all meter searches and sends neutral feedback. The clean
preview continues at its normal cadence.

The native monitor reports at about 100 Hz. Press identity preserves transitions
that appear in those reports; it cannot recover a press/release pulse that the
monitor never sampled. Its press timestamp is the observed host arrival time.

The default `bar_top` detector uses the straight ribbon's outline and aligned
white fill to locate a complete bar. The top is a measured inner endpoint;
the outer white border is excluded from the fill measurement. Green can be
small or entirely absent. A green-colored object is no longer required to
acquire a shot. The local search follows the meter as the player moves.

The user confirmed the meter never appears in the **top third** of the screen.
Full-bar discovery therefore searches only rows `height // 3` through the
bottom, including CPU contrast work and pixels transferred to CUDA. At 1080p
this is a 1920-by-720 search starting at row 360. Local tracking uses the same
upper limit, and candidates with a measured target above it are discarded
before association. The preview keeps the full frame. Discovered rails are
translated back to original screen coordinates before endpoint validation;
this preserves the measured bar height and supports complete bars at the search
boundary. Small candidate-validation regions can use original pixels around
that boundary. The optional legacy green-entry detector keeps its previous
behavior; this restriction applies to the default full-bar mode.

Discovery uses grayscale vertical rail candidates, then validates the two
diagonal head strokes and the white fill's V-shaped bottom in source pixels.
A one-source-pixel inward guard excludes ambiguous border corners. The guarded
inner edges of those head strokes define `entry_y`; the central bottom
of the white V defines `bar_bottom_y`. The model is specific to the supplied
upright ribbon shape. A pair of straight lines or a white column alone cannot
establish an observation.

The live late-release investigation found a second discovery failure: this
meter's interior is transparent. On a wood court, the gray side strokes can be
darker than the colored pixels inside the bar. Neither a broad brightness
threshold nor a bright edge facing a dark interior reliably separates those
sides. A complementary neutral-outline search now isolates low-saturation
gray strokes and sends their rail pairs through the same measured head, fill
and bottom-notch validation. It needs no visible green cap and does not change
the release offset. All five previously missed visible bars in the diagnostic
recording are recovered on CPU and CUDA; the other seven saved frames remain
without detections. Evidence: `artifacts/meter-release-late/offline-verification.json`.

The later gray-court/right-side investigation found rails crossing a dark/light
court boundary. Whole connected-component bounds merged those strokes into the
floor, and requiring a dark interior rejected some otherwise visible heads.
A complementary search now retains individual neutral columns with contrast
on either side. It retains both short-gap and medium-gap discovery runs (up to
ten and twenty missing rows respectively), uses
the shared observed rail extent when one stroke continues into a court line,
and still validates the actual head, fill and notch. A relative head-contrast
fallback permits gray interiors. Fill components cut off by the validation
window are rejected, preventing white fill edges from impersonating a narrower
outer bar. Shadow and outline measurements of the same object are deduplicated
with small width-relative endpoint tolerances. Within the gradient search,
the widest validated pair is preferred; earlier validated duplicates retain
their original measurements.

Source-resolution regression crops and provenance are in
`tests/fixtures/green-meter/`. Tests acquire and track them on the left, center
and right of a 1080p frame and reject missing heads/notches. Offline replay of
49 saved full frames recovers ten additional meters, preserves earlier positive
detections, and has matching CPU/CUDA measurements. On the newly recovered
right-side frame, full discovery measured about 33 ms median with CUDA, while
local tracking measured about 5.3 ms; these exclude capture/preview/transport and
are not the older benchmark's faster result. Evidence and reproduction:
`artifacts/meter-position/verification.json` and `verify.py`.

An outline that appears late or flickers is a detection problem, not necessarily
a reason to increase the negative offset. Missing observations cancel the
prediction and clear the fill-speed history. Three new regression cases cover
moving transparent meters, the recorded misses and an early scheduled release
while the white fill remains below the target.

The September 16, 2026 update also searches **inward-facing contrast edges**.
Bright court pixels could previously merge into a side rail and make that rail
too wide to recognize. The complementary search separates the two sides by
their contrast toward the meter's interior, and recovers adjoining stroke
pixels from current image evidence. Both searches contribute candidates, so
two meters on different backgrounds still make acquisition ambiguous. The
pointed head first uses neutral strokes with darker support immediately below
them; this keeps a gray court from moving the measured top. The existing head
measurement remains available for compressed or green-filled heads with weak
inward contrast. Every candidate must still establish a full head, white fill
and bottom notch. This is a geometry detector; it does not require training a
new model or identifying the court's color.

Contrast discovery and geometry validation run on CPU, including when CUDA
supplies the ordinary broad brightness mask. Once acquired, the meter is
remeasured in a small moving region at source resolution. The script never
substitutes a remembered location for a missing outline. Strong overlapping
patterns or obscured borders can still defeat detection; a miss cancels the
pending prediction. See `artifacts/meter-shape/` for the local regression and
timing evidence. This update does not recalibrate the user's saved Timing.

Before restricting the search region, the offline benchmark measured **1.19 ms median / 1.29 ms p95**
for local tracking of a saved gameplay frame. Full-screen discovery is more
expensive: **12.24 / 13.27 ms** with CUDA plus CPU geometry, and **14.28 / 16.30
ms** on CPU. These are detector timings, excluding capture, transport and game
latency. The extra contrast search favors coverage over broad-search speed.
Nine saved gameplay frames retain identical measurements and four saved
negative scenes remain rejected on both backends. New background/motion cases
are synthetic regressions, not proof of accuracy on every live court. To repeat:

```powershell
./.deps/ApolloPython/Scripts/python.exe artifacts/meter-shape/benchmark-shape.py
```

The subsequent lower-two-thirds search benchmark preserved all nine positive
frames' geometry and all four negative results on CPU and CUDA. In the same
run, broad real-frame searches improved from 19.95 to **12.40 ms median** on
CPU and from 14.58 to **10.93 ms median** with CUDA plus CPU geometry. Local
tracking remained about 1.4 ms. Apollo was running during this test, so compare
the paired results rather than absolute timings across different runs. Evidence
and reproduction are in `artifacts/meter-search-region/benchmark-results.json`
and `benchmark-shape.py`. The source discovery area is exactly one third smaller;
overall frame processing is not reduced by a fixed percentage.

The script still needs visible bar geometry. It cannot infer the full height
from a white fragment alone, or silently carry an old target through a missing
bar. Multiple plausible meters remain ambiguous. If the outline or fill is
unavailable, feedback becomes neutral and a pending release is cancelled.

White capture pixels use brightness/saturation tolerance around nominal
`#FFFFFF`. Full-bar endpoints make remaining fill a fraction of the current
bar height. The planner fits that fraction over recent frames and converts its
slope back to current source pixels/ms. Moving or resizing the whole bar at a
fixed fill percentage therefore does not masquerade as rising fill.

For offline comparisons with older green-contact recordings only, the advanced
script setting `{"target":"green_entry"}` selects the previous green-cap
algorithm. The default is `bar_top`; changing target mode requires restarting
vision, while **Timing** remains live. The green mode's nominal `#16FF16` and
`#FFFFFF` thresholds include capture tolerance. Its earlier thin-tip work,
49-test result, saved-image parity and discovery/tracking costs are retained in
`artifacts/green-meter/thin-cap-findings.md`. That color-dependent approach can
still miss a cap whose captured green signal disappears, motivating full-bar
tracking. Historical green-entry timing results below do not calibrate the new
top endpoint.

Legacy `green_entry` retains its earlier timing behavior: nonnegative offsets
wait for observed contact, and negative offsets use the most recent five
samples with future deadlines adjusted only earlier. It uses CPU with Auto or
CPU selected; explicitly selecting CUDA requires `bar_top`.

The state sequence is discovery, visible tracking, then a scheduled release.
Seeing a meter already at contact does not initiate a release; the script must
first observe a rising fill below the measured target. A cycle produces one release target,
repeated as fresh, idempotent heartbeat messages. Loss of the meter cancels a
pending timer. Reacquisition uses a new shot ID and requires new progress
evidence. A capture gap of 75 ms resets that history as well. Sudden reversal
invalidates a pending prediction instead of retaining its old target.

The `greenbar/detection` image illustrates distance, speed and estimated time;
the user confirmed their actual target is still the original straight meter.
Distance is `white_tip_y - entry_y`, where `entry_y` is the measured inner top
in the default mode. The normalized recent gap fit provides speed in
pixels/ms. For linear motion, `distance / speed` gives estimated milliseconds
until contact; an accepted bounded acceleration fit refines that estimate.
Bounded diagnostic traces include all
three values, plus physical press identity. These measurements stay out of the
preview. They are estimates from camera frames, not direct game-clock readings.

In a sequential, interleaved replay of four saved 1080p frames (40 warmups and
300 measured calls per case), gating removed all 300 idle detector calls.
Complete script processing including its preview fell from 6.58–6.70 ms to
2.54–2.69 ms on the two no-meter frames; the two visible-meter idle cases fell
by about 26%. Held processing was essentially unchanged in that earlier
green-entry version. This one-thread
offline measurement excludes live capture, worker IPC and USB. Details and
pinned source copies: `artifacts/green-meter/square-gating-benchmark.md`.

Each returned frame carries the controller snapshot actually used for that
calculation. Apollo rejects active feedback from an older press or a frame
captured before the current observed press. The native queue verifies the
same fresh hold again before writing. Neutral feedback can still cancel a timer
after release or loss of input.

The paired GPC receiver requires a physically held Square and an earlier
visible, unscheduled observation during that hold. Start CV with Square
released so the receiver can accept the new random sender session. After a
release, the receiver holds only Square's output at zero until the physical
button is released. Other controls pass through. The full cancellation and
session rules are documented in the receiver reference linked above.

## Evidence and limits

Run the offline tests without opening capture hardware:

```powershell
./.deps/ApolloPython/Scripts/python.exe tests/unit/green_meter_tests.py
```

Tests cover the supplied still crops when present, deliberately synthetic moving
meters, unrelated green and white shapes, multiple candidates, unchanged input
and preview pixels, clock precision, signed timing, meter loss, replay rejection,
live setting changes without session resets, stationary pixel jitter, and the
encoded feedback contract. The user crops are optional local fixtures;
portable tests still exercise independently constructed pixel patterns.

The current test suites cover no-green process/feedback, signed predictive
timing, CPU/CUDA parity, unavailable backends, loss and physical release, camera
zoom, acceleration and deceleration, 120 fps progress/stalls, completed
deadlines and legacy replay compatibility. Run the additional motion tests with
`./.deps/ApolloPython/Scripts/python.exe tests/unit/meter_prediction_tests.py`.
The earlier independent full-bar review passed 31 cases: nine saved gameplay meter
frames, saved no-meter scenes, synthetic outlines, two-meter ambiguity,
cropped endpoints and rectangular distractors. Nine edited copies of real
frames had their green pixels removed; the measured bar geometry stayed within
two pixels of the originals. These edited copies are offline regression
fixtures, not new live invisible-green evidence. The bounded two-minute live
recording received no qualifying held frames. See
`artifacts/green-meter/bar-top/independent_outline_review-final.json` and
`outline-review.md` for source geometry and provenance.

The target is the observed outline's inner apex. Actual white fill at its
maximum extent has not yet been captured with this target. The current planner
can forecast reaching that endpoint before a contact frame exists, including
at zero or positive Timing. A detected stall before a future deadline cancels
it, but a stall revealed only after the timer expires cannot undo the release.
The correct offset and final game behavior still require real shots.

Keep this detector at **1080p** for now. The fixed rail/shape geometry is
calibrated and replay-tested against the supplied 1080p meter. Detection at
720p or 480p is not established as a supported equivalent, because reducing
resolution can remove the thin borders and endpoint details needed for
validation. CUDA preserves the detector's decisions; it cannot
recover missing or insufficiently sampled outlines. There is no 100% detection
claim across gameplay, occlusion, meter styles or resolutions.

The earlier full-bar deployment used **-110 ms** with auto-release On.
Its historical five-second live UI check observed physical Square holds, meter tracking
and release-queued status at about 60 script/preview fps, then idle. Those
independently sampled labels verify live processing and release intent; they
do not identify the green size or establish Titan output and the game's result.
Evidence: `artifacts/green-meter/bar-top-live-summary.json`.
Its detector-only CPU replay measured about **0.41 ms median tracking** and
**4.3-4.7 ms discovery** on three saved 1080p meter frames, with 0.45-0.48 ms
tracking p95. The busy no-meter scene took 5.56 ms for discovery. The benchmark
used one OpenCV thread, 20 warmup and 120 interleaved measured iterations;
capture, preview, USB and game response are excluded. See
`artifacts/green-meter/bar-top/outline-benchmark.json` and `detector-findings.md`.
Those frames place the new target 18-24 pixels above the former green-entry
target. This geometric difference changes timing and is not capture latency.

In the historical green-entry tests, the first supplied crop has a positive
gap between white and green; the second
already overlaps green. Both are detected at their original resolution and a
crop embedded in a 1080p offline fixture is detected without scaling the final
measurement. These checks establish behavior on those images, not accuracy on
all game animations. The live trace subsequently tracked six moving-shot cycles
through contact and emitted release intents after 16–17 prior visible frames.
Broader coverage of fades, occlusion and different arena lighting remains open.

Replaying those six continuous cycles against the original and revised planner
at -90 ms moved the modeled release from 65.4–73.7 ms before interpolated
contact to 81.0–89.6 ms before it, with no lost or canceled releases in those
windows. Evidence: `artifacts/green-meter/timing-tune/updated-replay.json` and
`artifacts/green-meter/forecast-experiments.md`. These are source-time replay
results, not newly measured console releases. Noisy rising fill can bias the
earliest forecast, and a late stall can occur before a new observation cancels
the timer. The setting still requires calibration in the actual game.

The deployed live Timing control was exercised on the real Elgato capture:
changes preserved the same Python process, approximately 59.9 script fps, and
enabled auto-release. Evidence: `artifacts/green-meter/timing-tune/live-ui.json`.
The host, worker and planner tests separately verify delivery, acknowledgements,
immutable settings, and retaining the acquired shot's timing until the next cycle.

The later 60-second USB capture in
`artifacts/green-meter/live-feedback-wire-01.pcap` establishes the actual Titan
behavior separately from those vision traces. The analysis reassembled 6,000
input updates (`0x13`) and 6,000 output updates (`0x14`), then read **Square's
zero-based control index 16, payload offset 64**, as signed big-endian Q16.16.
It paired input and output samples only when they were within 5 ms.

| Physical hold | Held duration | Titan output released before the physical button | Input-held/output-zero paired samples |
| --- | --- | --- | --- |
| First | 2.530 s | 1.850 s earlier | 185 |
| Second | 2.239 s | 1.519 s earlier | 152 |

During both holds, the capture contained visible observations followed by a
valid APMG release packet. Titan's monitored Square output changed from 100 to
zero and stayed zero while its physical Square input remained 100. The stream
contained no invalid APMG checksums, repeated/decreasing device sequences or
heartbeat gaps exceeding the preceding lease. This confirms that these two
automatic releases did not wait for the user to let go.

The source timing setting was +20 ms. After host age adjustment, both first
release packets carried a remaining delay of 13 ms. The first observed output
zero arrived about 18–21 ms after those packets. Input/output monitoring in
this capture was approximately 100 Hz, so transitions are sampled about every
10 ms; those numbers are not exact device actuation times. This evidence checks
Square's Titan output field, not every controller field, HDMI latency, PS5
reception, or the game's green-shot result. See the complete timeline in
`artifacts/green-meter/live-feedback-analysis.json` and the
[USB reference](titan-two-gcv-usb-reference.md#live-square-inputoutput-proof).

The current implementation offers hybrid CUDA/CPU processing. The earlier green-cap RTX 3070 comparison
included memory transfer and synchronization: the GPU made the small tracked
region slower. See [CPU and GPU measurement details](gpu-meter-benchmark.md).
That earlier complete script also included preview resizing, which has a different
threading tradeoff from the small detector region. An offline replay including
detector, planner, packet and 640x360 preview measured about 1.9 ms on the two
composed tracking fixtures with the existing 16-thread OpenCV default; searching
the entire no-meter frame took about 7.5 ms. Those are local offline processing
measurements, not live shot latency or a guarantee of 1.6 ms on every frame.

The September 12 integrated comparison measured the actual detector and full
script, including transfers, synchronized GPU work and the preview copy.
CUDA improved broad discovery while steady local tracking remained CPU work.
See the current results in [CPU and GPU measurement details](gpu-meter-benchmark.md);
the older figures above describe their dated implementations.

No neural model or Gtuner Python worker is required. CPU mode uses the existing
Apollo NumPy/OpenCV environment; the optional CUDA path adds CuPy and the pinned
CUDA runtime dependencies described above.

## Green-cap tracking during a moving shot

In green-cap mode, initial acquisition searches the lower two thirds of the
capture. When an acquired meter moves across the upper boundary, Apollo also
checks a small area around its previous position. Every measurement still
requires a current green cap and white notched ribbon. Losing either clears
tracking. A competing meter in the court search also cancels tracking.

The fill search covers the accepted ribbon width of 8–50 source pixels even
when the cap is tiny or slightly off center. In two synthetic 24-frame motion
sequences, the 0.4.16 detector measured the correct endpoints on 3 frames as
ribbon width changed and 6 frames as the meter crossed the search boundary.
The revised detector measured the correct endpoints on all 24 frames of each.
These fixtures measure visual tracking. In-game release accuracy needs a
practice comparison with the same jump shot and release settings.

## Temporary diagnostics for an intermittent release

Diagnostics are disabled by default and never add anything to the video
preview. When a real shot fails, a bounded trace can show whether the meter was
lost, progress never armed, a deadline was cancelled, or a release packet was
actually produced. Stop CV before adding these optional script settings:

```json
{
  "delay_ms": 20,
  "trace_path": "C:/Users/Peter/Desktop/codex/artifacts/green-meter/live-trace-01.jsonl",
  "trace_seconds": 120,
  "trace_maxframes": 7200,
  "trace_images": true
}
```

Use a **new absolute `.jsonl` filename in an existing directory**, preferably
under the workspace's `artifacts` folder. The trace opens exclusively and will
not overwrite earlier evidence. With images enabled, the sibling
`live-trace-01-frames` directory must also be new. Preserve the timing value
being investigated; `20` above is an example rather than a recommended offset.

The trace records every active frame, state transitions and one idle sample
per second. Each row includes source sequence and arrival clocks, target kind, bar endpoints and
white-tip measurements, detector candidate counts, planner state and reason,
gap, estimated contact time, remaining delay, and the exact APMG feedback bytes.
`decision` describes the planner; `feedback_flags` describes the bytes actually
returned, including the deliberate neutral first heartbeat. These observations
do not by themselves establish that the host or Titan accepted the packet.

Writes use a buffered file, flushed every ten records. The trace closes after
the configured duration, frame limit, approximately 8 MiB of JSON, or normal
script shutdown. Duration defaults to 90 seconds and is bounded to `1..120`;
the frame limit defaults to 7,200 and is bounded to `1..7200`. Reaching a trace
limit stops only diagnostics; normal detection and feedback continue. Each new
session needs a fresh trace filename, or remove `trace_path` to disable tracing.

Optional `trace_images` saves at most **12 unannotated full-frame JPEGs**, at
state changes and occasional baseline samples, each at most 2 MiB. Images are
off by default. They can reveal a false candidate or a lost meter that is no
longer represented by the final observation. Image encoding and file writes
add work, so this mode is for a short diagnostic session. The recorded
`processing_before_trace_ms` excludes that additional diagnostic work; it is
not the complete callback time displayed by Apollo while tracing is enabled.

For a location-specific miss, `"trace_shots_only": true` restricts those optional
snapshots to fresh physical Square holds, no faster than once per 500 ms. It
also records those sampled misses even when normal idle logging would skip the
frame. The same twelve-image limit applies; no recording is enabled by default.

The actual captured `artifacts/green-meter/live-idle.png` was independently
checked after the initial live issue. Both discovery and tracking found its
30-pixel-wide green cap at `(1136, 563)`, green entry at row 586 and white tip at
row 645, a 59-pixel gap. This establishes detection on that still frame, which
has a larger meter than the original crops. A sequence trace is required to
explain what happened near contact during a moving shot.

## Customer NetX calibration

Beta 0.4.13 includes **Tools > NetX network timing**. Monitoring starts off, as
does experimental calibrated timing following. Record known-good timings for
the same shot profile under different measured network conditions before using
Apply or Follow. Bandwidth and ICMP RTT do not establish exact game delay. NetX
uses the ordinary next-shot Timing path and never enables Auto Green, changes
release percentage or overrides licenses. See [NetX](netx-network-timing.md).
