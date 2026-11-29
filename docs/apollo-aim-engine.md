# Apollo aim engine

Start vision shows a percentage in the main panel and script controls. Access starts at 0%, capture setup at 20%, and model preparation at 40%. The model transfer advances toward 70% using bytes already cached or received. Controller setup starts at 70%, local model initialization at 80%, and waiting for final output readiness at 95%. Apollo briefly shows 100% when vision is running and output preparation succeeds. The percentage measures startup stages. GPU initialization can stay at 80% until the worker acknowledges it.

## Current status

Candidate 0.4.15 managed customer builds use a **Game** dropdown instead of a
local detection-model picker. The host's private Models dashboard controls the
assigned version for each game; Apollo checks that assignment and reuses verified
cached files or downloads the encrypted model. A fresh Start vision always
rechecks the host. Settings persist per game, with a one-time copy of existing
Overwatch tuning and separate Titan/Remote Play timing. Selecting a game never
arms aiming. Stop vision to change games. Owner Dataset Studio/local builds keep
their existing model picker. See [managed model delivery](managed-model-delivery.md)
for registration, deployment and verification limits; this is not a live rollout
claim.

October 10 local customer implementation: Aim Engine requires its own key and
signed native package. The customer adapter performs detection only; tracking
and corrections run through the licensed native boundary. Owner reference
scripts remain available separately. See [separate script licenses](licensed-products.md)
for deployment and live acceptance still required before customer release.

### Optional X/Y recoil resistance - 2026-09-24

The settings window has a **Recoil resistance** section with an enable toggle
and independent signed X/Y sliders (-100 to +100% stick). Recoil is off by
default; initial amounts are X=0 and Y=+10. Positive X pulls right, negative X
left; positive Y pulls down to counter upward recoil, negative Y pulls up.
These are starting values, not a calibrated Soldier: 76 recoil profile. This
feature adds a fixed correction; it does not infer weapon recoil from the image.

Recoil requires running Aim Engine vision and **Enable Titan aiming**. It is
activated by physical **R2 at 10% or greater**, independently of the configured
target-assistance hold button. It works without a detected target and with aim
strength zero. The amounts and preference are saved and apply live. Enabling or
disabling recoil preserves the master aiming checkbox, clears pending output,
and requires releasing R2 and the aim control before resuming.

Receiver **v1.04** adds recoil to the current target correction before the
existing manual-stick priority/fade, then clamps output to the stick range.
Smoothing affects only target approach, not the fixed recoil amount. A deliberate
opposing stick input or a large deflection preserves manual control. The Titan
checks R2 itself every VM tick: releasing fire immediately clears recoil without
waiting for a captured frame, while separately held target assistance can continue.
Releasing the aim hold likewise leaves R2 recoil available. No firing input is
generated. A stale worker, Stop, master disable, malformed message or expired
lease clears both corrections.

Updating an existing v1.03 installation requires programming the updated
`gpc/apollo_aim_engine.gpc` and selecting/reloading that receiver. The Resources
page supplies version 1.04. Apollo verifies the running receiver version before
allowing output. See the wire contract below for the host-only v2 extension.

### Team filtering and stable selection - 2026-09-19

The selected 30k-image YOLO11n model has `Hero`, `Mega`, and `Pack` labels,
with `Hero` selected for aiming. Those labels cannot distinguish teams. The
new **Enemy filter → Red enemies / blue teammates** control applies a separate
color check to each detected player and its nameplate area before tracking.
It requires red outline/nameplate evidence, rejects blue nameplates, and skips
uncertain colors. A red nameplate takes priority over blue costume/background
pixels; conflicting nameplates are rejected. Broad solid red body patches are
excluded from outline evidence. This is a conservative screen-color heuristic,
not a trained team classifier: occlusion, effects, overlapping players, incorrect
boxes, and different colors can still produce misses or mistakes.

Filtering defaults to Disabled for existing profiles/other games. It applies
live, preserves the aiming checkbox, and is stored as `aim/teamFilter`; Python
receives `aim_team_filter: "red_blue"` or `"off"`. The model panel now displays
classes and explains when the labels do not identify teams. Preview labels:
green **LOCK** = selected eligible target, red **enemy** = eligible candidate,
blue **skip blue** = rejected blue evidence, gray **skip uncertain** = rejected
uncertainty. LOCK indicates vision selection; it does not prove physical hold,
fresh USB output, or console movement.

Tracking no longer switches merely because another target is closer. It retains
the associated box while visible, uses a bounded motion estimate, and remembers
identity for 80 ms during detection/color gaps. Every missing/rejected/ambiguous
frame sends neutral immediately; the grace period never drives a stale target.
Near-tied overlapping associations stay neutral. Prediction is capped to a
quarter of the selected box. The existing manual override, physical hold, and
50 ms freshness limit remain; freshness now includes overlay/filter processing.
No receiver update or memory-slot programming is required.

Saved **Soldier starting profile at 1920×1080/60**:

| Control | Value |
| --- | --- |
| Enemy filter | Red enemies / blue teammates |
| Assist strength | 60% |
| Detection confidence | 45% |
| Aim point | 35% down the box |
| Target radius | 240 px |
| Deadzone compensation | 5% |
| Stopping distance | 6 px |
| Smoothing | 35 |
| Motion lead | 0 ms |
| Hold button | Existing L2 selection retained |

This is an initial stability profile, not a measured in-game calibration. At
strength 60 the curve gives gain 76.8. Smoothing now controls distance-based
approach easing (updated 2026-09-24), rather than a time delay.
The narrower radius reduces acquisition of distant neighbors; radius also
normalizes drive, so strength was reduced from 73 together with radius from 585.
If it oscillates, reduce strength in steps of 5; if it stalls before the stopping
distance, increase deadzone by 1 at a time. Change one control at a time. Avoid
raising confidence to solve teammate errors: high-confidence Hero detections can
still be teammates. Keep lead at zero until camera-motion effects are measured.

CUDA inference remains required. OpenCV preprocessing/filtering now uses two CPU
threads while the script is loaded, restoring the prior count on close/failure.
Per-second diagnostics report detection/total processing time and eligible
counts. The 12-frame offline tuning sample measured 9.22 ms median / 10.67 ms
p95 for the whole Python process function (24 warmed samples), excluding capture,
JPEG/IPC transport, USB, console, and HDMI delay. Manual-crop checks rejected
12/12 teammates and accepted 3/4 enemies. These selected, partly older frames
were used while tuning the filter, so these numbers are not held-out accuracy.
Some real model boxes missed or remained uncertain despite correct manual crops.

53 Python algorithm/color/lifecycle tests pass; the UI, worker, and receiver
regressions also pass. Evidence: `artifacts/aim-tuning-20260919/replay.json`,
`validate.py`, `cv-before.ini`, and `build/aim-tuning-tests.xml`.

An audit of the older enemy/ally model found apparent source-label reversal:
five inspected v2 class-0 `enemy` examples were blue teammates, while three
class-1 `friends` examples were red enemies. Two inspected v7 examples followed
their expected semantics. The merged model cannot be repaired by blindly
reversing all labels. No model or dataset was changed/retrained; a source-by-source
label audit and independently reviewed validation clips are required before the
next training run. See `artifacts/aim-model-audit-20260919/README.md`.

### Stronger response at high strength - 2026-09-11

The 0-100% strength slider controls a progressive response curve. Values up
to 50 retain their previous proportional gain. Above 50, define
`snap = (strength - 50) / 50`: proportional gain becomes
`strength * (1 + 7 * snap^2)`. At 100%, proportional gain is eight
times the previous maximum. As of 2026-09-24, smoothing independently slows
the approach at every strength, including 100%.

With smoothing 0, radius 240 and deadzone compensation 8, a 30-pixel horizontal error
requests 100% stick at maximum strength, compared with 20.5% previously. At
12 pixels it requests 48%, at 6 pixels 28%, and within the configured 3-pixel
stopping zone it requests zero. This taper reduces continued full-speed drive
near arrival; camera sensitivity, capture delay and detection jitter still
affect overshoot. This is faster controller input, not an instantaneous camera
teleport or a measured game-specific calibration.

Receiver v1.03 already accepts this output. Its manual-stick priority, hold
requirement, target-loss behavior and 50 ms maximum lease remain in effect;
no slot programming is needed. The UI describes the stronger upper range and
independent approach easing. Software regression checks cover stronger acquisition,
braking, direction reversal, target loss, expired frames and manual override.

### Distance-based smoothing - 2026-09-24

**More tuning > Smoothing** is a unitless 0-200 amount. Increasing it starts
slowing assistance farther from the aim point and reduces the remaining pull
more strongly near arrival. Outside that approach region, strength is unchanged.
Zero adds no extra easing; the proportional drive still decreases with distance.
Changes apply live without restarting vision or disabling explicitly enabled aim.
Existing saved amounts are retained, but their behavior changes from a temporal
filter to approach easing. The legacy `aim_smoothing_ms` API key and Python field
remain for settings compatibility; they no longer describe milliseconds.

The approach radius is `target_radius * 0.65 * smoothing / 200`. Compute remaining
distance to the per-axis stopping box as
`hypot(max(0, abs(error_x)-settle), max(0, abs(error_y)-settle))`.
Within the approach radius, let `p = remaining_distance / approach_radius` and
`ease = p * (2-p)`. The radial output becomes
`deadzone + (base_output-deadzone) * ease`, where the base output is already
capped at 100%. Applying easing after the cap makes it effective even when
100% strength would otherwise saturate. Each axis inside the stopping tolerance
is zero, and when both axes are inside it the entire output is zero.

No previous output is blended into the current correction: braking, crossing the
aim point, and target loss take effect immediately. The deadzone floor remains
outside the stopping region so gentle output can move the camera. An excessive
deadzone setting can still produce a jump near the target. Game sensitivity,
capture latency and detection jitter still affect the actual approach; this is
not an in-game calibration or a guarantee against overshoot. Manual stick priority
and the receiver protocol are unchanged.

### Full assist range (receiver v1.03)

Assist strength now accepts **0-100%** in the settings window and live Python
settings. The base radial drive is
`min(100, deadzone + magnitude(proportional drive))`, followed by the distance-based
easing above; zero strength
still produces neutral output. The native router and GPC receiver accept signed
corrections up to 10,000 hundredths of a percent on either axis. The combined
physical input and assistance remain clamped to the controller's -100 to 100 range.

This full-range update required receiver **v1.03**, so an older receiver could not silently reject
corrections above 35%. APAI's version-1 byte layout is unchanged; receiver metadata
identifies the expanded accepted range. The manual priority behavior below and
50 ms maximum lease are unchanged. Saved tuning values are retained when updating;
the larger range does not automatically set the user's strength to 100%.

Version 1.03 compiled to 1,007 bytes and was installed and reloaded in slot 2.
Runtime metadata confirmed the new version; all other reported slot fingerprints
were unchanged. The deployed settings slider and exact field both expose 100%.
Receiver tests cover full signed range, bounds, manual override and lease expiry;
Python tests cover radial saturation and encoding; UI tests apply and persist
100% while the worker stays running. Evidence: `artifacts/aim-strength-100/`
and `build/aim-strength-tests.xml`. In-game response at the higher settings
remains user tuning; installation verification does not measure console latency.

### Manual aim priority (receiver v1.02)

Receiver v1.01's absolute output prevented the user from looking away while
holding L1. Version 1.02 preserves physical right-stick input and adds assistance
that yields to deliberate manual movement. This logic runs inside Titan's VM
on every iteration; it does not wait for another capture frame or host message.

Let `m = max(abs(physical_RX), abs(physical_RY))` in Titan percent. For an active,
fresh APAI target message:

- At `m <= 8`, add the full correction to physical input. Small resting drift
  does not disable assistance.
- Between 8 and 40, multiply the correction by `(40 - m) / 32` before adding it.
- If either physical axis exceeds 8% and points against its correction, leave
  **both** physical axes unchanged for that VM iteration. Looking away takes
  immediate priority; the assistant cannot reverse or slow that deliberate input.
- At `m >= 40`, leave both physical axes unchanged, regardless of target direction.
- Zero correction at the aim point, target loss, button release and lease expiry
  all preserve physical input. Assistance can resume as the stick returns toward
  center while the button remains held and a target is visible.

The total output is clamped to the stick range. APAI correction limits and the
existing Python Deadzone/Stop within controls remain in effect. The 8% and 40%
manual thresholds are receiver constants, not live UI settings. This update required
v1.02 to prevent the older receiver from silently retaining absolute control.
The controller status now identifies enabled aim assistance instead of saying
Read only. The enable checkbox tooltip describes manual priority.

The GPC compiler produced 1,007 bytes. Receiver tests exercise the actual header,
including opposing inputs, center passthrough, fade behavior, diagonal escape,
all axis signs, range bounds and the existing release/watchdog checks. Evidence:
`artifacts/aim-manual-priority/` and `build/aim-manual-priority-tests.xml`.

Version 1.02 was installed and reloaded in slot 2, with unchanged fingerprints
for all other slots. Live device metadata confirmed that version was running.
The user's latest activation setting was R2; during the hold-and-look-away
check, the user confirmed: "Yes, manual aim works now." See
`artifacts/aim-manual-priority/live-acceptance.json` and its source trace.

### Earlier hold-to-track update (receiver v1.01, superseded)

The original receiver added a small proportional correction to the physical
right stick. At 24 pixels of error with strength 20 and radius 240, that was only
2% stick: it could fall inside the game's deadzone or cancel opposing manual
input. Receiver v1.01 now owns both right-stick axes while a fresh target is
visible and the configured activation button is physically held. Releasing the
button, losing the target, receiving neutral feedback, or expiring the 50 ms
maximum lease restores physical stick input. Other controls pass through.
Apollo requires v1.01 so an old additive receiver cannot appear ready for this mode.

This superseded version used radial drive: `min(35, deadzone + magnitude(smoothed proportional drive))`.
The direction points toward the configured point in the enemy box. The default
deadzone compensation is 15% and proportional strength remains 20. Thus the same
24-pixel horizontal error now requests 17% stick. These are starting values,
not a measured Overwatch calibration. Under **More tuning**, **Deadzone** changes
the minimum drive and **Stop within** sets the per-axis stopping tolerance
(default 3 capture pixels). Both apply live. Increase Deadzone if the crosshair
stalls; reduce it if movement jumps across the target. Increase Stop within if
box jitter causes shaking. Strength zero sends neutral and restores manual control.

In that earlier version, smoothing affected the proportional part before compensation; it could not shrink
the final drive below the deadzone floor. Entering the stopping zone zeros that
axis immediately. Crossing the aim point discards the old direction immediately
instead of continuing an outdated smoothing tail. Target loss resets all history.

Connection details now reports physical right-stick input and the Titan's
`0x14` device-monitor output separately. Output older than 75 ms is unavailable.
This is device telemetry, not proof of console reception or measured HDMI latency.
Software checks cover small corrections, signs, centering/crossing, radial limits,
live tuning, opposing manual input, target loss, activation release and expiry.
Evidence for this update is under `artifacts/aim-lock/` and
`build/aim-lock-tests.xml`; use the live acceptance receipt there for hardware results.

The two-minute live recording collected 1,453 UI samples with aiming enabled and
L1 configured. Of 624 tracking samples, 364 showed physical right-stick magnitude
below 8% and device output above 10%, establishing automatic stick drive. For
example, physical `(1.96, -1.18)%` accompanied output `(22.29, 16.43)%.
415 of 421 released-status samples matched physical output within 0.1%.
UI fields are sampled sequentially; the six differing samples are not a measured
release delay or a synchronized failure test. In-game pull quality still needs
the user's assessment. See `artifacts/aim-lock/live-acceptance.json` and its source
`live-output-01.jsonl`. No vendor helper ran during this recording.

### Initial implementation

Implemented on 2026-09-08: local ONNX detection, target tracking, live tuning,
typed APAI feedback, native hold validation, and a separate GPC2 receiver.
The receiver compiled with Gtuner IV 1.11.3.1 to 768 bytes. With the user's explicit
choice, **Apollo Aim Engine v1.00 replaced Apollo Import Probe in slot 2**.
The importer verified the new title and unchanged fingerprints for all other slots,
including slot 3's Green Meter. It has **not been verified against console output**.
Installation evidence: `artifacts/aim-engine/program-final.json`. The preserved
replacement receipt contains reported metadata, not a restorable device bytecode backup.

The requested training source is
[Overwatch on Roboflow](https://universe.roboflow.com/overwatch-qxknc/overwatch-vcenc).
The user's local version 2 YOLOv8 export was inspected on 2026-09-08: 4,158 training,
260 validation and 260 test images; classes `enemy` and `friends` (canonical `ally`).
The export declares CC BY 4.0. All labels passed validation, with no exact image
hash duplicates or matching source-name groups across splits; this does not rule
out visually similar video frames. Evidence: `artifacts/aim-engine/dataset-audit.json`.
Local training was launched under `artifacts/aim-training-v1`; consult `status.json`
and the sibling `aim-training-v1-process.json` completion receipt for current state.
**Model accuracy, live latency and gameplay performance remain unverified.**
Missing models stop the worker with an error; there is no simulated fallback.

The local GPU is an NVIDIA GeForce RTX 3070, 8192 MiB, driver 610.74.
`tools/aim/check_gpu.py` executed a real convolution with ONNX Runtime 1.23.2;
its execution trace confirms CUDA. This checks the runtime, not object detection
accuracy or frame-to-console latency. Evidence: `artifacts/aim-engine/gpu-runtime.json`.

The deployed desktop was inspected with the new controls visible and direct Titan
input connected. Starting the profile without a model displayed the expected error,
stopped its worker and kept aiming disabled. No vendor process was left running.
Evidence: `artifacts/aim-engine/desktop-final.json`, `desktop-final.png` and
`missing-model-check.json`. The initial compact panel clipped the form fields;
minimum control heights and a scrollable tuning area fixed this before completion.

## Run and tune

1. Prepare the existing Apollo Python environment with `tools/setup-cv.ps1`, then
   run `tools/setup-aim.ps1`. Aim's pinned Windows wheels cover standard CPython
   3.11–3.13; 3.12.10 is the interpreter actually exercised here.
2. Select `scripts/cv/aim_engine.py` in Apollo's Python panel. Click **Open script
   settings...**, then **Choose model...** to select a trained `apollo.aim-model/1`
   JSON manifest. The model remains local.
3. Start vision with the desired capture source. Existing capture configuration
   remains 1920×1080 at 60 fps. Detection and preview run before aiming is enabled.
4. Separately install `gpc/apollo_aim_engine.gpc` into a deliberately chosen slot
   using Apollo's importer. Select that slot on Titan. Do not replace an existing
   script without choosing that replacement explicitly.
5. With the activation control released, check **Enable Titan aiming**, then hold
   that control. No firing button is generated. Receiver v1.04 assists the right
   stick toward a visible target while preserving manual aim. Moving against the
   pull takes priority; larger movements fade out assistance. Other controls pass
   through. Release the hold button to turn off the pull.

| Control | Meaning |
|---|---|
| Hold | Any of Apollo's 16 mapped buttons, L2 or R2. Triggers activate at 10%. Changes apply live and preserve Enable Titan aiming. Release the newly selected button, then hold it to resume assistance. |
| Aim point | Percentage down the detected bounding box: 0% top, 50% center, 100% bottom. Around 18% is a head-height estimate, **not a detected head landmark**. |
| Strength | 0% off; 1-50% retains gentle proportional pull. Above 50% progressively increases gain. At 100%, gain is 8x the previous maximum. Smoothing independently slows the approach at every strength; total drive is capped at 100% stick. |
| Radius | Target-selection circle in original capture pixels, centered on the image. |
| Deadzone | Radial compensation added above zero outside the stopping zone, 0-30% stick. Tune to the game's response. Total drive remains capped at 100%. |
| Stop within | Per-axis stopping distance from the aim point, 0-20 capture pixels. Default 3. |
| Smoothing | Unitless approach easing, 0–200. Higher values slow the pull sooner and more strongly near the aim point while retaining far-target pull, even at 100% strength. Zero adds no extra easing. |
| Confidence | Minimum model confidence for a candidate. |
| Recoil resistance | Optional fixed correction while physically holding R2. Requires master aiming and running vision; no detected target is required. |
| Horizontal resistance (X) | -100 to +100% stick. Negative left, positive right; 0 disables this axis. |
| Vertical resistance (Y) | -100 to +100% stick. Positive down, negative up; 0 disables this axis. |
| Motion lead | Optional extrapolation of observed target motion, 0–100 ms; default 0. Camera movement contributes to this estimate. |

Clicking **Start vision** automatically opens the aim settings window on the
Controls tab. **Open script settings...** also brings the existing window back.
An automatic vision resume after changing capture mode does not reopen it.
The settings window is modeless: the capture preview and main workspace remain
usable. **Done**, Escape or the window's X hides settings without stopping vision
or disabling an explicitly enabled session. Reopening reuses the same window.
The main **Controls** tab shows the model, hold button, **Assist strength**,
**Detection confidence** and **Aim point**. **More tuning** expands radius,
deadzone compensation, stopping distance, smoothing and motion lead. Each numeric
setting has a slider, an exact value field and a short explanation. Assist strength
uses a 0-100% response range, with a stronger curve above 50%; no extra blend parameter is added.

Mouse-wheel input over a number, its text editor, a slider or a closed dropdown
scrolls the surrounding panel, including when the field has focus. Change values
by dragging, typing, clicking arrows or using the keyboard. Slider changes are
coalesced for 60 ms before sending the newest settings to the running worker.
The **Advanced** tab contains raw JSON settings and the script log; raw settings
and model selection require vision to be stopped. **Start vision** and **Stop
vision** are also available in the settings window.

Hold button, aim point, strength, radius, deadzone, stopping distance, confidence, smoothing and lead apply between frames
without restarting Python. A configuration revision prevents queued results from
using older tuning. A hold-button change clears queued correction and sends neutral
feedback for the previous hold, keeping the enable checkbox unchanged. The new
button must be observed released before a fresh hold can receive assistance.
Changing the model requires Stop. Output is never restored
from saved settings. Stop, script changes, a worker fault, receiver/connection
loss and application closure disarm it. Reconnection requires explicit enablement.

The starting strength/smoothing values are conservative defaults, not Overwatch
calibration results. In-game horizontal/vertical sensitivity, response curve,
aim smoothing and any input translator will affect the eventual response.

## Detection and tracking

The original model contract, retained as `output: yolov8`, is raw YOLO ONNX:
YOLOv5u/v8/v9/11/12 share this layout. It has one float32 input
`[1,3,S,S]`, one output `[1,4+C,N]`, static batch 1, no embedded NMS. BGR capture
is letterboxed with value 114, converted to RGB CHW, and normalized to `[0,1]`.
Boxes are mapped back through scale and padding into original capture coordinates.
The manifest pins the ONNX SHA-256, input size, ordered class names and explicit
target classes. YOLOv10 uses the explicit `output: yolo-end2end` contract:
`[1,N,6]` rows of `x1,y1,x2,y2,confidence,class_id`, with N bounded to 1000.
That decoder validates finite values, class IDs and scores, maps coordinates
through the same resize transform and caps returned detections at 64. It does
not apply another NMS pass to the one-to-one head's results. Other formats fail
instead of guessing their tensor layout. Dataset Studio validates ONNX shape and
type before declaring an export complete. All preexisting `yolov8` manifests
retain the same decoder and behavior.

The highest-scoring class is chosen before filtering target classes, so a more
confident ally label cannot be relabeled as an enemy. For raw outputs, the engine
suppresses overlapping boxes per class and bounds candidate work. It chooses the nearest
eligible aim point inside the radius. Overlap association and a 30% distance
advantage for switching reduce target hopping. Lost detections immediately produce
neutral feedback; it does not continue aiming at an extrapolated invisible target.
Frame gaps over 100 ms reset tracking. Optional velocity is bounded to 2000 px/s.

Inference requires CUDA initialization; a failed CUDA session does not silently
become a CPU-only session. ONNX Runtime can still place unsupported individual
operators on CPU; inspect a real model trace before claiming every operator uses
the GPU. [CUDA provider documentation](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html)

Windows cuDNN dynamically loads additional DLLs. `apollo_cv.cuda.prepare_cuda`
adds the selected virtual environment's NVIDIA `bin` directories to the **worker's**
DLL search directories and PATH before preloading the pinned runtime. No system
environment variable is changed. This fixed the observed missing
`cudnn_engines_tensor_ir64_9.dll` error.
[NVIDIA runtime library requirements](https://docs.nvidia.com/deeplearning/cudnn/installation/latest/build-run-cudnn.html)

## Dataset and model workflow

### Combining the local v2 and v7 exports

`tools/aim/merge_datasets.py` accepts repeated `--data` paths and a new `--output`
directory. It canonicalizes known team-name aliases case-insensitively and rewrites
numeric box IDs. Unknown labels fail instead of guessing. Source exports remain
unchanged. Images and finite normalized boxes are validated; identical decoded
pixels are deduplicated. Whole augmentation/source-name groups spanning splits,
and identical images with contradictory annotations, are excluded with an audit
record. This preserves the original validation/test split assignments when
fine-tuning a checkpoint already trained on v2; none of v2's training images
becomes new evaluation data. Nearby video frames still need a separate scene audit.

The user's v7 export is from `test-ara07/overwatch-gn722`, version 7, declared
CC BY 4.0. Its Enemy/Friendly classes become enemy/ally. Both local datasets use
stretch resizing, so the new manifest retains `preprocessing: stretch`.
The local merged dataset is `artifacts/datasets/overwatch-v2-v7/data.yaml`:
10,985 training images, 621 validation images, 441 test images after removing
three duplicate images. `merge-report.json` and `samples.jsonl` retain source,
pixel hashes, canonical labels, split assignments and exclusions.

The 100-epoch run under `artifacts/aim-training-v2` starts from the previous
`artifacts/aim-training-v1/training/weights/best.pt`. It uses AdamW, LR 0.0005,
zero initial bias warmup LR, batch 8, image size 640, mosaic 0 and patience 0.
The latter disables early stopping; the best validation checkpoint is still
saved separately from the final epoch and is used for export. Training writes
`overwatch.onnx` and `overwatch.json` only after the run's evaluation/export steps.
It does not overwrite or automatically activate v1's model.

The progress window uses `tools/aim/watch_training.ps1` and reads the background
job's stdout/status files. Closing that viewer does not stop training. The current
batch/epoch appears in the live log; `status.json` updates completed epochs.
Launching a viewer does not launch another training job.

A reviewed v7 example uses purple enemy outlines and cyan friendly outlines.
That adds appearance variation but does not establish accuracy for the user's
red/blue live configuration. Test known enemies and allies on fresh capture after
training; more epochs or better dataset metrics alone do not establish improvement.

### Source selection

Export the requested Roboflow project as YOLOv8 and retain its citation, license,
version and export settings. A labeled dataset is training material, not necessarily
a downloadable trained model. Inspect sample boxes, class balance, negatives,
duplicate frames and held-out splits before training. Verify that enemies and allies
can be separated by the actual labels; body-only boxes do not establish head or
team identity. [Roboflow download instructions](https://docs.roboflow.com/universe/download-a-universe-dataset)

`tools/aim/train.py` accepts an extracted export with `train/images`, `valid/images`,
`test/images` (optional), corresponding `labels` folders, and `data.yaml`.
It validates local box labels and creates a sanitized dataset file without download
hooks. Run it in a separate environment containing compatible CUDA PyTorch,
Ultralytics, PyYAML and ONNX. `.deps/ApolloTraining` uses Python 3.12.10,
PyTorch 2.7.1+cu128, torchvision 0.22.1+cu128, Ultralytics 8.3.221 and ONNX 1.19.1.
A real CUDA matrix multiplication passed on the RTX 3070. Installation reports
and the dependency freeze are under `artifacts/aim-engine`.

The first run uses YOLOv8n, 640-pixel input, batch 8, at most 60 epochs and early
stopping after 15 epochs without improvement. Additional mosaic augmentation is
disabled because the export already contains mosaics. Its original preprocessing
stretches frames to 960 square. Its exported manifest now explicitly selects
`"preprocessing": "stretch"`, so Apollo uses the same resize and separately
maps X/Y box coordinates back to the widescreen capture. Other manifests default
to letterbox. Future training commands for this export should pass
`--preprocessing stretch` (PowerShell wrapper: `-Preprocessing stretch`).
Live gameplay detection quality still needs validation.
`tools/aim/run_training.ps1` runs training, evaluation and export and records exit
status; its stdout/stderr logs for this run are `artifacts/aim-engine/training-v1.*.log`.

```powershell
# Replace the target class with an actual inspected dataset label.
python tools/aim/train.py --data C:/data/overwatch/data.yaml `
  --output artifacts/overwatch-inspection --target-class enemy --inspect-only
python tools/aim/train.py --data C:/data/overwatch/data.yaml `
  --output artifacts/overwatch-model-v1 --target-class enemy `
  --weights yolov8n.pt --epochs 60 --size 640 --batch 8
```

Outputs go into a new directory: sanitized data configuration, inspection receipt,
training artifacts, held-out metrics, `overwatch.onnx`, a hashed `overwatch.json`
manifest, and a training receipt with Python/library/GPU identity. The target class
argument can repeat. The inspected version 2 has the target label `enemy`.
Ultralytics may download its official base weights when they
are not present locally. No training job or capture frames are sent to a cloud API.
[Training](https://docs.ultralytics.com/modes/train/),
[ONNX export](https://docs.ultralytics.com/modes/export/)

Benchmark with actual held-out images before enabling controller output:

```powershell
.deps/ApolloPython/Scripts/python.exe tools/aim/benchmark.py `
  --model artifacts/overwatch-model-v1/overwatch.json `
  --images C:/data/overwatch/test/images `
  --output artifacts/overwatch-model-v1/benchmark.json
```

This measures preprocessing + inference + postprocessing, excluding image file
loading, capture, preview and Titan transport. It does not measure console latency.
Training and dataset licenses remain separate from Apollo's original code;
Ultralytics software and models require checking its AGPL/Enterprise terms before
redistribution. [Ultralytics licensing](https://www.ultralytics.com/license)

## APAI wire contract (Python v1; native host to Titan v2)

The application payload is **32 bytes**, carried in the already verified native
Titan kind-`0x60` GCV transport. It fits in one 60-byte USB fragment.
See [native GCV framing](titan-two-gcv-usb-reference.md). All multibyte values are
big-endian. No C++ struct memory is sent directly. Python continues to produce
the original v1 target feedback. The native router validates it first, then adds
the current UI recoil configuration and fresh physical R2 authorization using
v2. Recoil data from arbitrary Python feedback is not accepted as native settings.

| Offset | Size | Value |
|---:|---:|---|
| 0 | 4 | ASCII `APAI`, integer `0x41504149` |
| 4 | 1 | Version 1 |
| 5 | 1 | Flags: 0 neutral, 1 valid target correction |
| 6 | 2 | Declared length 32 |
| 8 | 4 | Nonzero random worker session |
| 12 | 4 | Nonzero increasing sequence, no wrapping |
| 16 | 2 | Signed X correction in hundredths of Titan percent, -10000 to 10000 (receiver v1.03) |
| 18 | 2 | Signed Y correction, same units; negative is up |
| 20 | 1 | Activation ID 0…17 |
| 21 | 1 | Reserved, zero |
| 22 | 2 | Remaining lease 1…50 ms |
| 24 | 4 | Nonzero settings revision |
| 28 | 2 | Reserved, zero |
| 30 | 2 | Sum of bytes 0…29; error detection, not authentication |

The table describes v1. For **v2**, these fields change; all others keep their
existing layout and bounds:

| Offset | Size | v2 value |
|---:|---:|---|
| 4 | 1 | Version 2 |
| 5 | 1 | Bit 0: active target correction. Bit 1: active R2 recoil. Other bits forbidden. |
| 21 | 1 | Recoil preference enabled, 0 or 1. Active recoil requires 1. |
| 28 | 1 | Signed two's-complement X recoil in whole percent, -100 to +100. |
| 29 | 1 | Signed two's-complement Y recoil in whole percent, -100 to +100. |

When bit 0 is clear, target X/Y must be zero. When bit 1 is clear, both recoil
bytes must be zero. A new session, wire version, aim button or recoil preference
requires a neutral handshake with the aim control released, plus R2 released
when recoil is enabled. The v1.04 receiver can parse v1 for compatibility; this
Apollo build sends v2 and requires v1.04 runtime metadata. The two channels share
the same bounded lease but independently check their physical hold on every tick.
Native queue acceptance, dequeue and pre-write validation check both hold edge
identities when both channels are requested; an R2 release/repress invalidates
queued recoil even if the aim button stayed held. Explicit stop zeros all axes.

Activation IDs 0…15 follow `core::Button`: Cross, Circle, Square, Triangle,
L1, R1, Share, Options, L3, R3, up, down, left, right, PS, touchpad. 16=L2, 17=R2.
Neutral packets require zero X/Y. Unknown flags, nonzero reserved bytes, invalid
checksums, out-of-range fields and stale sequences cancel the receiver's correction.

The desktop checks the current profile, explicit enablement, native connection,
receiver title/version/author, settings revision, source-frame age and physical
hold. It deducts processing age from the requested lease. Frames captured before
the current observed hold cannot move the stick. The native thread preserves
per-button press generations before UI coalescing and rechecks the required hold
and receiver identity at queue acceptance, dequeue and before the USB write.
The queue keeps only the newest intent; no intent survives disconnect.

The receiver accepts a new session or activation control only from a neutral
packet while that physical control is released. It independently checks physical
hold and an elapsed-time watchdog. Corrections cease on physical release or at
most 50 ms after the last accepted message unless renewed. On timeout the controller
returns to physical passthrough. The desktop sends a sequenced neutral on Stop when
the transport is still available; the device watchdog covers host failure.

The source timestamp is driver-return time, not HDMI exposure time. Source age is
checked before submission; a bounded USB queue/write can add time before the device
starts its remaining lease. Input monitor cadence is roughly 100 Hz. Neither host
timestamps nor USB completion prove the console consumed a correction. The UI says
correction **queued**, not console behavior verified.

## Validation and remaining acceptance

The actual GPC receiver header is executed by host tests with documented GCV and
physical-input stubs. Tests cover signed values, neutral session setup, release,
duplicates, malformed packets, range checks, trigger threshold, watchdog expiry,
source age, settings revisions, and coalesced release/repress generations.
Python fixtures cover letterboxing, class filtering, NMS, target loss, target
switch hysteresis and packet encoding. Synthetic unit fixtures are not detection
accuracy evidence. CV UI tests exercise live settings in one worker and disarming
on activation changes, receiver loss and closure.

The local model is trained, exported and benchmarked on CUDA. The earlier v1.03
installation was verified in slot 2; recoil requires the newer v1.04 receiver.
A slot-directory title alone
does not prove a newly programmed script is running: check the runtime version
in Connection details. The bounded development utility `native_slot_activate 2`
can reload an installed slot with Apollo closed; it waits for matching runtime
title, version and author and never programs flash.

The private-match pull test and sensitivity calibration remain the live acceptance
step. Device-output observations are recorded under `artifacts/aim-lock/`; these
do not replace physical disconnect/watchdog acceptance or measure console latency.
The existing Green Meter remains a separate profile/slot.
