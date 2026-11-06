# Apollo MLB Auto Swing

### Compact acquisition box and Strike Zone 2 alignment - November 6, local preview

The yellow pitching box is fixed at **8% of capture width by 10% of capture
height** (about 154 x 108 pixels at 1080p). **Move pitching box** and R2/RT +
D-pad Right still enter its editor: move the box onto the release point with
the left stick, then save with the shortcut or Done. The right stick cannot
resize it. Existing camera profiles retain the center of their saved box while
adopting the fixed size. The strike-zone editor still supports right-stick sizing.
Editing cancels automatic output and cannot re-enable it afterward.

Strike Zone 2 starts with a search guide covering its higher, larger HUD zone;
the untouched generic guide from the first local preview migrates once. Manually
adjusted guides and Retro geometry are preserved. Fresh Strike Zone 2 profiles
default to automatic alignment; saved on/off choices remain authoritative.

The raw rectangle detector can recover field-split upright segments and infer
their endpoints from separately measured horizontal borders near the guide.
It still requires measured support on all four sides, rejects competing boxes,
and prefers the existing detector's confident/ambiguous result over recovery.
The native confirmation, between-pitch update and held-zone behavior are unchanged,
as are its existing strike allowance, licensing and calibration requirements.

An owner-local 15-second recording contained 136 sampled raw frames. The previous
detector found no zone in that recording; the revised detector and corrected guide
found 59 candidates. The HUD disappears during pitches, so this is a candidate
count, not a 59/136 accuracy score or gameplay result. New synthetic split-border
and existing real/hidden/ambiguous HUD fixtures cover recovery and rejection.
Code commit `4a36429` passed seven focused native/GUI/licensing/startup suites,
149 Python tests and 15 encrypted-model checks. All 24 embedded modules passed
integrity/import/worker-boundary checks, and the staged installed desktop passed
its isolated smoke check. The first smoke wrapper had a command-line quoting
error before Apollo launched; the guarded installer restored its backup. The
corrected file-based wrapper passed on retry; earlier evidence is retained.

The separate local camera preview was updated with the exact tested native
executable and rebuilt embedded runtime. Automatic alignment was enabled for
the owner's live Strike Zone 2 profile and a confirmed cyan zone plus the compact
yellow pitching box were observed at approximately 60 script FPS. The cyan box
retains the existing 20% strike allowance; it is larger than the HUD rectangle.
The registered native implementation identity, installed public app and public
release remain unchanged. Auto Swing output stayed off pending matching-camera
timing calibration. Broader camera/model accuracy and gameplay remain unverified.

### Camera profiles staged locally - November 6, 2026

**General > Batting camera** selects Retro or **Strike Zone 2 (testing)**.
Select the same camera in MLB itself; Apollo does not change the game camera.
Stop MLB vision before switching. Camera selection is disabled during vision
and box editing, and a switch never arms swing or PCI output.

Existing installations default to Retro and retain their original settings in
place. Strike Zone 2 stores its own model selection, pitching/strike-zone guides,
automatic-alignment preference, detection crop and PCI ranges/corrections under
`swing/cameras/strike-zone-2`. Timing is additionally separated by connection,
model, swing button and difficulty. PS5 and Xbox labels still share Titan timing
within each camera; Remote Play remains separate. Returning to a camera restores
its saved values; restarting never restores enabled output.

No Strike Zone 2 weights or measured calibration are supplied by this change.
A new profile can preview the existing equipped ball detector at the fixed 4%
threshold with camera-specific box guides and an uncropped image. These are setup aids,
not measured Strike Zone 2 defaults. Detection must be checked on real pitches.
The Retro contact radius, PCI plane and timing are not copied into the new
camera. Auto Swing stays unavailable until a reviewed matching-camera/model
calibration is equipped through the existing owner calibration loader. Model and
calibration pickers remain hidden from the customer controls.

New calibration files should identify `camera_id: "strike-zone-2"` (or `"retro"`).
Legacy Retro files continue to load; a legacy file whose `camera` is
`Strike Zone 2` (optionally followed by ` -` or ` /` notes) is also recognized.
Opposite-camera measurements and unknown explicit camera IDs are rejected.
Opening the licensed MLB menu now supplies its current equipped settings after
product selection, before engine preparation; switching from another paid
script no longer leaves an empty model configuration at this entry point.

The production-configured preview of code commit `ec6e7b7` passed six focused
checks: `swing_controls`, `cv_window`, `licensing`, `account_dialog`,
`desktop_smoke` and `layout_restart`. The first standard local run
`261106052526-d0cb7c` remains failed: the new test retained a reference into a
temporary JSON object. Correcting that fixture and checking the configured
preview produced the separate passing evidence; the failed run was not relabeled.

The separate preview is open at
`%LOCALAPPDATA%/ApolloCameraPreview/Apollo/Apollo.exe`, using the normal Apollo
profile after the previous session exited. Saved sign-in restored, Titan
connected, and Start MLB vision loaded the current model with Strike Zone 2
selected at 1920 x 1080 and approximately 60 script FPS. Output remained off
because this camera has no reviewed calibration. The selector and the
missing-calibration output gate were visually checked. The native implementation
identity still matches the registered public engine; no package registration,
customer publication, push or GitHub CI was performed. The installed customer
executable is unchanged. Model accuracy across pitches, reviewed timing and
automatic Strike Zone 2 gameplay remain unverified. Private build/test/preview
receipts are under `artifacts/mlb-camera-20261106` and are not committed.

### Fixed customer confidence in Beta 0.4.9 - October 21, 2026

Auto Swing always sends **4% confidence** to the detector and licensed native
engine. There is no confidence slider or number field. Opening controls replaces
the old `swing/confidence` preference with 4, including upgraded profiles; settings
changes and reopening cannot restore the previous threshold. This applies to both
Titan Two and PS5 Remote Play. Model, calibration, timing and output-enable checks
remain unchanged. Aim Engine retains its separate confidence control.

The native engine and detector already accept 4%; their protocol remains intact
for compatibility, and the registered `native-beta-0.4.8` package is reused.
The historical adjustable-confidence description below predates this update.
The owner selected 4% from gameplay testing. Automated checks do not establish
accuracy on other cameras, games or capture setups.

### Pitching-box edits retain automatic alignment - October 19, 2026

Once automatic alignment confirms the game's strike zone, **Adjust pitching box**
keeps that zone in memory and visible in cyan. Moving/resizing the pitching box
or saving it no longer discards alignment. After finishing and explicitly
re-enabling Auto Swing, the engine can use that zone even if the game has already
hidden its rectangle for the pitch. The next stable between-pitch measurement
can still replace it for a different hitter.

This preserves geometry, not an output command. Editing still cancels queued
swings/PCI, finishes with output off, and requires explicit enablement and the
normal neutral handshake. A zone that was never confirmed remains unavailable.
Partial observations are discarded on edit transitions. Changing the strike-zone
guide, entering/leaving its editor, toggling automatic alignment, changing the
model or capture resolution, or stopping/restarting vision requires a new match.
The customer detector displays only the native engine's confirmed zone; its raw
rectangle candidate cannot become a substitute. The owner reference follows the
same pitch-box retention behavior.

Local validation: 133 owner swing tests, 11 customer detector tests, native
configuration/protocol/regression checks, and 61 native/reference scenarios
(2,189 frame decisions) passed. The native regression exercises preview then
calibrated reconfiguration, neutral editing, preserved geometry, explicit
re-enabling and a subsequent measured swing without another HUD rectangle.
Beta 0.4.8 subsequently passed complete local release verification and was
published with its registered `native-beta-0.4.8` descriptor; see
[delivery evidence](desktop-delivery.md). Live gameplay and a real customer
upgrade are not claimed. The running installation is unchanged for updater
acceptance.

Customer builds use the [licensed native engine](commercial-package-boundary.md):
sign in, open Auto Swing, and choose **Start MLB vision**. A server-authorized
signed engine package and matching reviewed calibration are required before
automatic output can be enabled. This local implementation is awaiting live
customer/Titan acceptance. Its detection preview shows raw ball boxes; native
tracking and swing status appear in the controls. The richer trajectory overlays
and legacy timing described below belong to the existing owner prototype.

### Controls update staged locally - October 11, 2026

**Start MLB vision** keeps the modeless Auto Swing controls open while selecting
the MLB script, loading vision, and after startup. Repeated clicks keep the
existing session. A denied start leaves its explanation visible; sign-out or
expired menu permission still locks and hides the controls. **Done** still closes
the controls without stopping vision.

The model path and **Choose model** button are removed from this window. Apollo
restores the existing `swing/model` selection internally with its matching
calibration. Model validation and the stopped-vision restriction on owner/library
model changes remain in place. This does not bundle a model or choose a different
one when the saved files are missing.

**Detection confidence** now supports **1–95% in one-percent steps**, including
1%, 2%, 3% and 4%. The UI, customer detector, owner prototype and licensed native
engine all accept the same minimum. Existing saved confidence values are retained.
Lower values may include more false detections; tracking, calibration, license
and output-enable checks still apply.

Validation: Release build, five focused native/UI/parity suites and 142 Python
tests passed. All 23 compiled customer modules passed source/integrity and import
checks, and the staged desktop smoke test passed. The new engine descriptor was
signed with the existing nonexportable publisher key and verified against the
existing publisher pin. The threshold change updates the implementation identity,
so the new package must be registered before this build can request a run lease.

The owner chose **Keep it staged locally**. Source and the separate customer
staging bundle are prepared; the installed preview is unchanged. No push, CI,
backend deployment or registration occurred. The last read-only primary host
report was stale and still showed `59d959d`; that is not current live-health proof.
Resume by reviewing host status and the normal verification/deployment/registration
requirements, preserving the installed app until its new package is authorized.
Actual gameplay with the lower confidence threshold remains untested.

An empty or malformed detector frame pauses native output and clears pending
commands and tracking history. Apollo keeps the validated model/calibration in
memory and recovers on fresh, ready detections for the same model and settings
revision. Recovery leaves both swing and PCI output disarmed until explicitly
enabled again; it cannot restore an expired lease or supply missing calibration.
This fixes the former stuck-checkbox state where a startup frame discarded the
setup and subsequent frames incorrectly reported that a ball model was missing.
Local regression checks cover rejected IPC, neutral recovery through a complete
pitch, loading/mismatched detectors, missing calibration and expired access.

Auto Swing provides box setup and a ball-tracking script. It uses the saved MLB
ball model; none is bundled. Without a model, the preview shows the
pitch acquisition box, strike box and setup status; controller feedback stays
neutral. It does not invent ball detections or swing on a timer.

Under **General > Console**, PlayStation keeps the existing Cross/Square/Circle
labels; **Xbox via Titan (preview)** uses A/X/B and a separate timing registry.
Switching consoles disarms output and never automatically copies PlayStation
timing into Xbox. Xbox hardware/gameplay remain unverified; see the
[setup and mapping guide](xbox-titan.md). Shared model, capture and PCI settings
still need review when changing consoles.

The default swing button is **Cross (PlayStation) / A (Xbox)**. Square/X and
Circle/B are selectable for game bindings that use them. This script sends a bounded button press; it cannot
change the game's bat speed, batter attributes or animation.

Receiver v1.04 optionally positions the PCI in standard Zone hitting, with
calibrated horizontal/vertical travel and selectable manual control.
Leave Auto PCI off for Directional/Timing hitting.

Under **PCI control**, enable **Auto PCI** and choose **PCI mode**:

- **Follow ball (manual override)** retains continuous contact-point tracking.
  Moving your left stick takes over immediately; centering it restores assistance.
- **Snap at swing** leaves the left stick entirely yours during the pitch. For
  an actual queued automatic swing, Apollo jumps to the predicted contact point
  starting 50 ms before the button press, overriding even a held stick. It keeps
  correcting that point during the button hold, for at most 350 ms after the
  press, then returns control. PCI smoothing applies only to Follow mode.

Snap changes neither calibrated swing timing nor strike selection. It needs
Auto Swing, Auto PCI, a valid contact prediction and fresh vision data. Circle,
turning either feature off, editing boxes, and stale video release PCI
control. Receiver v1.04 independently bounds the takeover to the original
accepted action; repeated packets cannot extend it. The selected mode persists,
but Auto Swing still starts disabled after relaunch.

## Setup and preview

1. Open Auto Swing's controls and start capture. Position the yellow **pitch
   acquisition** box around the area where the ball first leaves the pitcher.
2. Position the cyan **strike zone** box over the zone in the current batting
   camera. In legacy timing its horizontal center line is the screen-space
   contact reference; calibrated contact-size timing uses the full rectangle
   for the X/Y strike test. Select the box to edit; the left stick moves it and the right stick
   resizes it. Editing pauses automatic output.
3. Apollo equips its saved trained model using the Apollo `.json` manifest, with
   its matching model file beside it. The controls do not expose a model picker;
   owner/library selection requires stopped vision. The selected
   target classes must be named `ball` or `baseball` (case-insensitive); unrelated
   classes may exist in the model but cannot be selected as targets.
4. With a model loaded, start vision with **Auto Swing off** first. CUDA inference
   and track overlays work independently of controller output. Check that real
   balls are detected and that the estimated contact point follows the pitch.
5. After calibration and receiver setup, enable Auto Swing explicitly.

Open **Resources > Auto Swing** and click **Program slot N** to verify and install
the embedded compiled receiver into the Titan's currently active slot,
replacing its current script. The button shows the destination before you click.
Normal operation accepts the matching
`Apollo Auto Swing v1.04` receiver in any slot. Merely choosing the Python script
does not install or activate a Titan slot. The initial setup leaves existing
Aim Engine, Fishing and Green Meter files intact.

**Done** saves box positions. Controller sticks still pass through to the game
while editing, so position the boxes while gameplay is paused. Physical **Circle**
stops automatic swings and PCI; X/Cross, Square and Triangle keep Auto Swing enabled.
Restarting capture, changing scripts or losing
the receiver also disarms output; it must be enabled again explicitly.

The model uses Apollo's existing validated ONNX manifest and CUDA initialization.
The manifest binds the ONNX file by SHA-256, declares preprocessing/input size
and selects its target classes. This script does not load arbitrary `.pt`
checkpoints and does not silently run inference without the CUDA provider.
Lightweight tracking, packet assembly and preview drawing still run on the CPU.

### 60 FPS gameplay and repeated capture frames

Use **1080p / 60 FPS** capture for the current 60 FPS MLB gameplay setup.
A 120 Hz HDMI signal or 120 FPS capture request does not imply 120 distinct
game pictures. Motion, ball growth, PCI smoothing and swing deadlines use real
capture/decision timestamps; they do not assume an 8.3 ms or 16.7 ms frame step.
There is no artificial sleep or every-other-frame rule that would discard a
genuinely new picture.

Before CUDA inference, Auto Swing compares the exact pixels in its detection
region with the previous image. Identical pictures skip inference and do not
add ball positions, radius samples or confirmation evidence. The comparison
does not shrink the image or apply a similarity threshold: even a one-pixel
change is processed, preserving tiny early-pitch balls. Capture noise can make
otherwise repeated pictures differ; those are conservatively processed.

Repeated frames still service an existing swing schedule and bounded PCI
updates, anchored to the last actual measurement. They cannot initiate a swing,
renew the 75 ms measurement grace period, or count as evidence that the ball
left the pitching box. Stale video still cancels output. The preview retains
the recent measured box rather than flickering on alternating repeats; its
readout identifies a repeated frame. Timing and capture-delay calibration remain
separate settings: changing the capture rate does not automatically halve them.

The shared detector reuses image buffers. When Apollo's optional CuPy CUDA
dependencies are present (`tools/setup-meter-cuda.ps1`), RGB conversion and
float32 normalization run on CUDA using a reusable pinned image buffer and
ONNX I/O binding. OpenCV still performs the same resize and padding as during
training. The model, input resolution and precision are unchanged. Without
CuPy, reusable CPU input preparation is used and reported; model inference
still requires CUDA. A running CUDA error stops vision instead of emitting an
incomplete prediction. Preview encoding runs separately from detection and
feedback, and drawing is skipped when no preview is due.

The stream and I/O ordering follow the
[ONNX Runtime CUDA provider documentation](https://onnxruntime.ai/docs/execution-providers/CUDA-ExecutionProvider.html).

Inference reads the full frame, preserving the scale and context used in
training. With the pitch window enabled, only detections centered inside that
box can start a track. After acquisition the ball may travel outside it. The
window does not magnify a tiny release region into the full model input. With
the window off, detections anywhere in the frame can start tracks; UI icons can
then compete with the baseball, especially at low confidence settings.

An acquired detection starts as an amber **candidate**. Three measured positions
with sufficient consistent movement confirm it. Slow/subpixel movement can also
confirm from at least four real observations over 40–120 ms: net movement must
exceed 0.25% of image height (minimum 2.5 pixels), net travel must be at least 80%
of path length, and both halves of the history must make progress. This avoids
repeatedly restarting a visible slow ball while rejecting stationary jitter or a
single box jump. A gap or ambiguous match before confirmation discards the
candidate. Stationary candidates expire after 120 ms so acquisition
can restart. Only the first observation must be inside the pitching box: the next
positions can move outside it. Confirmation does not schedule a swing by itself;
the four-observation trajectory and timing checks below still apply.

A rising breaking pitch can produce a misleading early quadratic contact time
from the first few release frames. Before committing a button press, Apollo checks
the measured vertical trend over the latest 80 ms (at least three observations
spanning 30 ms). If the ball is still moving away from the calibrated contact
line, a position-only extrapolated reversal cannot trigger a swing. A coherent
size-derived estimate may commit before the apex only after three estimates
spanning at least 30 ms agree on contact time within 40 ms. Missing estimates
reset that evidence. Once measured movement is toward the line, normal timing
checks apply. PCI tracking remains active during this check; the preview says
**Tracking break — waiting for a stable contact estimate**. This prevents a
premature swing from freezing the PCI high before the actual downward break.
It does not change the timing offset or invent a fixed curveball height correction.

## Tracking readouts

### Automatic strike-zone alignment

Enable **Automatically align strike zone before each pitch** in Auto Swing's
script settings. When the game shows its strike-zone rectangle, Apollo finds
all four borders near your saved manual box and confirms the position across
three observations spanning at least 200 ms. After alignment, the cyan swing
zone in Live view is **20% wider and 20% taller** than the detected rectangle,
centered on it: each side extends by 10% of the original width or height. Its
label shows **(+20%)**. This extra edge allowance follows changes in hitter
height and is always calculated from the measured rectangle, so repeated
alignment never compounds it. The manual
box remains the search guide and fallback when automatic mode is turned off;
it is not overwritten by transient detections.

The customer preview draws the native engine's confirmed zone, including that
20% swing allowance, with the label **Auto strike zone (+20%)**. Before a match,
it shows a gray manual guide labeled **Searching for game strike zone**; while
editing, it shows **Adjusting strike-zone search guide**. Turning automatic mode
off restores the cyan **Manual strike zone**. Raw, unconfirmed rectangle
candidates never move the displayed automatic zone. Enable vision to see these
live alignment results; checking the alignment option alone does not start it.

Strike classification counts any overlap between the projected baseball and
this expanded swing rectangle, including a ball that only touches an edge. A ball's
center may be up to one **radius**, not one diameter, beyond each side; corners
use circle/rectangle intersection so an entirely outside ball is still rejected.
The radius comes from the size-growth fit at the same calibrated depth/time as
the projected position, including the separate PCI placement reference when
present. It does not use the smaller, distant ball box from an earlier frame.

The underlying detected rectangle stays aligned with the game. It feeds contact projection,
the focused detection area and normalized PCI mapping. PCI range and correction
controls apply relative to that rectangle, so its old pixel center is not reused
after the hitter changes. With an accurately detected game rectangle, start
horizontal/vertical correction at zero and use those controls only for remaining
PCI placement error. The extra 20% swing allowance does not rescale PCI movement,
change swing timing, or enlarge a manually adjusted zone when auto-alignment
is disabled. Keep the PCI anchor centered in the game.

Detection reads raw frames before any Apollo overlays, scans at most ten times
per second, and performs no scans while a ball candidate is recent or a swing
pulse is pending. The rectangle stays fixed through the pitch and survives the
game HUD disappearing. Ambiguous or partial borders cannot replace it. On a new
vision session or capture resolution, automatic output waits for a confirmed
rectangle; it does not silently use an unverified box. Manual editing pauses
alignment and clears its old match. Timing and confidence changes preserve an
already confirmed zone. Status appears beside the cyan rectangle.

This uses bounded OpenCV edge/line geometry, not an additional detector model or
training pass. It supports the rectangular HUD in the saved batting view; after
a major camera change, move the manual search box near the new zone once.

The preview includes a compact panel that prefers an upper corner clear of the
pitching and strike-zone boxes. It works with Auto Swing off. Missing or stale
values display `--`; setup mode never invents detections or a countdown.

- **Center:** measured box-center X and Y in capture-frame pixels.
- **Radius:** estimated image radius, `(box width + box height) / 4`. This is a
  bounding-box size proxy, not a measured physical radius or depth estimate.
- **Growth:** fitted radius increase in pixels per second, shown only when the
  size-and-motion estimate is valid. Constant, shrinking or noisy sizes show
  `--`; detection gaps also clear this value. The tracking status names the
  active estimator: `size + motion`, `perspective`, or `quadratic`.
- **Confidence:** the detector's score for the current measurement.
- **Speed:** screen movement in pixels per second, using the fitted current
  velocity when available and otherwise the last measured displacement.
- **Contact in:** estimated milliseconds until crossing the calibrated contact
  line. Frame age through inference is subtracted; unknown game/capture latency
  remains part of manual timing calibration. This is a 2-D estimate, not a
  guarantee of physical bat-ball contact.
- **Swing in:** estimated time to the button command. It appears only when Auto
  Swing is enabled and the strike rule permits the estimate. A queued action uses
  its accepted fixed schedule. This readout does not claim Titan has executed it.
- **Contact X / +/-:** predicted horizontal contact coordinate and its uncertainty
  in pixels. These use Apollo's documented predictor, not an inferred meaning of
  another application's `CP` label.

An amber box marks an unconfirmed candidate; white marks a confirmed measurement.
Colored trail dots are measured positions, with the newest in yellow. The contact
marker is explicitly labeled **Estimated contact**, green for the configured
strike test (projected ball/zone overlap in calibrated mode) and red otherwise. A detection gap dims the retained trail
and blanks current measurements/countdowns. No trained model is needed to position
the boxes or see the empty setup panel.

### Rise/drop indicator beside the strike zone

A compact **Ball** indicator normally sits to the left of the current strike
zone (it moves to the right when there is no room). Its trace shows measured
ball height over the last 100 ms, with the newest point on the right. Green
means rising or approximately level; red means dropping. The text also names
the direction, so the color is not the only cue.

**Drop** is the fitted vertical change over the displayed sample duration, in
capture-frame pixels; **Vertical** is the fitted vertical speed in pixels per
second. Positive values mean downward, negative values upward. A short linear
fit and a resolution-scaled pixel deadband reduce detector jitter. The trace
automatically scales vertically for readability: its visual angle is not a
physical pitch angle, and these measurements do not report MPH or pitch type.

The indicator requires a confirmed track with at least three measurements
spanning 30 ms. Missing detections, stale frames, editing and setup display
gray with `--` values. Repeated pictures retain only the original measurement's
freshness and cannot add motion evidence. All data comes from the existing
ball detector, without another inference pass. This is a diagnostic overlay;
its color does not trigger swings or change PCI placement. It implements
documented Apollo measurements, not an unverified Helios color/number legend.

## What the predictor measures

### Calibrated contact-size mode

Calibration is required for Auto Swing and is equipped automatically. Script
controls have no calibration picker, import button, file summary or calibration
on/off checkbox. **Calibrated timing adjustment** is the only visible swing-timing
adjustment. Button-to-contact lead, legacy Timing adjustment, Button hold, Late
detection grace and Wait between swings retain their saved values and defaults
in the background; their complete form rows are hidden. The disabled PCI contact
adjustment and Capture delay for PCI rows are also hidden. Swing button, strike
filter, detection and the working PCI controls remain available. The Auto
Swing checkbox still controls whether Apollo may press the swing button and move
the PCI; equipping calibration never arms output.

The executable embeds the owner-selected Retro v4 PlayStation contact reference
in `assets/calibrations/mlb-retro-v4.json`. It binds the exact detector-manifest
SHA-256 `10aa965adbc797ff2c06ad907f7ea3a44e4103494e69611bddb494151a91bb95`,
1920 x 1080 capture and focused detection. This is the existing reviewed reference,
with source file paths and capture timestamps omitted, not a new measurement.
Fresh matching profiles start with +27 ms for Titan and +40 ms for Remote Play.
Focused detection is selected only when no preference has been saved. Remote
Play uses the original contact reference with its own adjustment; the source
pitches are not relabeled as Remote Play measurements.

Valid existing calibration and adjustments take precedence. A missing or damaged
copy for this exact model can be restored from the embedded default, keeping its
saved per-button adjustment. Other models never inherit this default. Titan uses
the same equipped reference and timing for PlayStation and Xbox; **Button labels**
only changes the displayed names. Xbox timing remains unverified on hardware.
Apollo keeps a durable `apollo.swing-contact/1` JSON copy and remembers calibration
and timing separately for each connection, model and button. Reopening
Apollo or returning to a previously calibrated model restores its reference.
Legacy PlayStation/Xbox references migrate into `swing/titan` without deleting the
old settings. The previously selected console resolves conflicts, and later label
changes preserve the shared tuning. Remote Play retains its separate settings.
See [Xbox through Titan](xbox-titan.md) for migration and hardware-test limits.
The programmatic owner/test calibration
loader remains available, but customers do not need to select a file.
Copies live beside `cv.ini` under `calibrations/mlb/saved/`, indexed by the exact
detector-manifest hash and selected swing button; they do not depend on the original download/artifact file.
X/Cross, Square and Circle each retain their own calibrated timing adjustment.
Changing the button cancels pending output and loads its saved profile. Press
**R2 + D-pad Left** to enable again. When a button has no profile yet, Apollo
uses an existing reference for the same model as a **timing baseline (unverified)**.
It copies the starting adjustment into that button's settings, without editing
the original calibration or claiming those pitches were measured with the new
button. Fine-tune **Calibrated timing adjustment** for that button. A reviewed
matching-button reference can still be supplied through owner tooling. Returning to X
restores X's own settings. This can make Square functional immediately, but
does not establish that its button-to-contact delay equals X's measured delay.
The timing tooltip and live overlay identify borrowed timing. Original
model-only calibration settings migrate automatically to the button registry.
Unknown models never borrow a different detector's calibration. Saved files are
validated again when restored, with an unavailable message for invalid references.
Without a compatible reference, detection and box setup remain available, but Auto Swing
cannot be enabled. Older saved calibration-off preferences are ignored;
they cannot switch the script back to the legacy timing mode. Legacy clock settings
remain stored for compatibility but their controls stay inactive.

Per-frame native preview messages cannot replace a disabled-control explanation,
including missing calibration or script access. Local validation for the equipped
default covers the customer build, SwingControls and CV-window regressions, native
calibration parsing, and isolated fresh-profile acceptance using the installed
Retro manifest. That acceptance reads the model manifest but never executes the
model or sends controller input. New gameplay measurements are not claimed.
These October 12 changes are staged separately from the already-prepared 0.4.3
publication; no CI, publication or installed-customer-app replacement is implied.

A reference needs at least three distinct, visually reviewed Good/Perfect manual
pitches. Keep the same camera, hitter, ball model,
capture resolution and detection mode during calibration and testing. The
profile binds the detector manifest's SHA-256 and exact capture dimensions;
resolution or focused-detection mismatch pauses output. Camera or hitter changes
cannot be recognized automatically: recalibrate before using a changed view.

The reference radius is the median fitted incoming-ball radius at reviewed bat
contact. A ball's disappearance or last detected box does **not** establish
contact. The profile also stores the measured native swing-button-to-captured-
contact interval. This includes button/game response and video delay together;
it does not claim to measure those delays separately.

For each pitch, six or more measurements spanning at least 70 ms fit inverse
radius over real timestamps. The fit rejects distorted boxes, non-growing sizes,
inconsistent growth, excessive timing uncertainty, and long measurement gaps.
X/Y are fit using that same size-derived perspective change and measured
curvature on both axes. Sideways break is estimated from the observations,
without a pitch-type lookup or a direction-specific correction. Forecasts are
bounded to 500 ms or four measured history spans.
Three stable contact estimates over at least 30 ms are required before queuing.

The clock contract is:

```
image_contact = predicted capture-arrival timestamp at reference ball size
button_due    = image_contact - calibrated_combined_interval + adjustment
PCI_time      = button_due + calibrated_combined_interval
```

Without a separate PCI placement reference, both PCI coordinates are evaluated
at `PCI_time`; a queued swing fixes this time. This mode does not switch to a shorter PCI horizon or the screen-center
crossing estimate when a fit fails. Existing short measurement-gap and pending-
command cancellation rules remain active. The full X/Y strike test checks ball
overlap after the existing position/time uncertainty limits pass. Uncertainty
does not shrink the zone or enlarge the ball; tangent overlap uses the nominal
prediction and is not a guarantee of the game's actual call. Late recovery is limited to the smaller of the user's
grace setting and 17 ms, instead of accepting swings up to 150 ms late.

**Calibrated timing adjustment** uses the equipped default or saved adjustment
described above and applies live to both the
swing deadline and contact-view projection. Legacy Timing, Button-to-contact
lead, PCI contact adjustment and PCI capture delay are retained but hidden
and ignored in this mode, avoiding double compensation. PCI range, offset,
smoothing and physical manual override still apply in Follow mode. Snap at
swing uses the same calibrated projection with the bounded takeover above. Importing or changing a
calibration disarms output; explicitly enable Auto Swing for the test.

PCI placement must settle before the swing starts: in the recorded game, the
visible PCI stops following later stick changes during the swing. For a queued
swing within 75 ms, three agreeing measured forecasts reduce fine-correction
smoothing to at most 4 ms. This does not postpone the button deadline or bypass
track confirmation, ambiguity, capture freshness, manual override, or leases.
The preview calls this **positioning before swing**. Ordinary tracking keeps
the selected smoothing; post-commit updates do not prove the game accepted a
new placement.

#### Separate PCI placement reference

The ball's image point at bat contact does not necessarily share the coordinate
plane used by the game's PCI/strike-zone display. A profile can optionally carry
`pci_plane` with a separately calibrated effective ball radius. The size clock
still schedules the same button press. PCI evaluates both X and Y at the depth
identified by this second radius, using the measured perspective and curvature.
The time needed to reach that depth varies with ball speed. No pitch-name rule,
fixed X/Y correction, or added swing delay is involved.

The purple PCI marker shows this placement point; the green/red estimated-contact
marker still shows the point associated with swing timing. Timing adjustment
does not shift the separately calibrated PCI depth. Strike classification uses
the placement point and ball radius at that reference depth when available,
while retaining the placement-uncertainty rejection threshold.
Projection limits, invalid-fit behavior and manual override remain enforced.

Create the optional reference using `tools/cv/calibrate_swing_pci.py`. Review
game feedback from at least six distinct pitches spanning horizontal and
vertical locations. Map each feedback ball center into the active full-frame
strike-zone coordinates, or use the game's result marker in the unchanged
batting view. Reserve at least three other pitches for validation. The review
JSON identifies each decision frame, later feedback frame, target point and
split. The tool fits just one radius and rejects references without a substantial
held-out improvement. It saves a new profile and preserves the original contact
samples, radius, model binding and button interval. Do not replace either
reference with an arbitrary constant for all cameras/models.

The September 27 Retro/Jeter reference used eight calibration pitches and six
held-out pitches with mixed fastballs and curves. The median mismatch against
reviewed game placement targets decreased from 50.8 to 15.4 pixels at 1080p.
Targets were manually read to approximately 2–3 HUD pixels; this is a small
calibration validation, not proof of accuracy across hitters or camera changes.
The reference and review are retained under `artifacts/pci-root-cause-20260927-212651/`.

The preview identifies **calibrated size**, the reference radius, combined
interval and estimated timing uncertainty. **Reference in (video)** uses the
delayed image clock; **Swing in** uses the real button deadline. Neither reports
a physical speed in MPH or guarantees a successful hit.

#### Creating and retaining a calibration

1. Run a bounded diagnostic session with `APOLLO_SWING_DIAGNOSTICS` pointing to
   a new local directory. Keep automatic output off and manually hit several
   consistent practice pitches. Record the game's timing feedback in order.
   The existing recorder saves raw frames, measured boxes and native face-button
   transitions on the same QPC clock. Recording is opt-in and limited in time/size.
2. Review the frames around Good/Perfect hits. Select the contact frame and the
   last reliable **incoming** ball measurement. Record the contact uncertainty
   (at most 25 ms); do not use a post-contact outgoing ball or result marker.
3. Prepare review JSON with `model`, `camera`, `resolution`, `vision_log`,
   `button_log`, `button_mask`, and `samples`. Each sample contains `pitch_id`,
   `press_ns`, `contact_sequence`, `last_ball_sequence`, `timing` (Good/Perfect),
   `contact_uncertainty_ms` and explicit `reviewed: true`.
4. Run `tools/cv/calibrate_swing_contact.py review.json new-profile.json` with
   Apollo's Python. It verifies the physical press, fits near-contact sizes,
   limits extrapolation across occlusion to 40 ms, rejects inconsistent
   references, and refuses to overwrite an existing profile. The installed
   bundle also includes this tool under `cv/`.
5. Import the resulting file once in Auto Swing settings and test new pitches at
   0 ms. Apollo retains and restores it automatically for this ball model.
   Keep the profile and source review/recording to make the calibration auditable.

Recordings used to select the reference are calibration data, not an independent
accuracy benchmark. Validate timing and in-game PCI placement on new pitches
before expanding to other speeds, locations, hitters or cameras.

### Legacy screen-line mode

The tracker associates one ball across timestamped frames and rejects ambiguous
nearby balls and large jumps. With five observations spanning at least 60 ms,
coherent ball expansion supplies an independent approach cue. The tracker fits
inverse radius over time, then uses that fitted depth change with the measured
X/Y positions to estimate the curved path. It requires measurable growth,
rejects elongated boxes and inconsistent sizes, and bounds extrapolation to
500 ms or four observed time spans, whichever is shorter. It never swings just
because a box reaches a fixed size or gets larger while stationary.

This size-and-motion fit uses the same calibrated screen line as the other
estimators; it does not assume an unmeasured ball radius at physical bat contact.
Changing camera, zoom or resolution requires checking the box/timing calibration.
The model remains a detector: no extra training or second GPU inference pass is
needed for this predictor.

When sizes are unreliable, a quadratic fit requires four observations spanning
40 ms with visible movement. With six observations spanning 80 ms, a position-only perspective
fit can account for increasing screen speed as the ball approaches: X uses
`(a + b*t)/(1 + c*t)` and Y uses `(d + e*t + f*t*t)/(1 + c*t)`, allowing vertical
curvature while sharing the perspective denominator. The predictor uses this fit
only when it agrees with measured motion, fits within the residual limits, stays
well away from its mathematical pole, and has bounded speed and uncertainty.
Otherwise it falls back to the quadratic fit. All estimate crossing of the
strike box's horizontal center line; neither measures real 3-D plate arrival.
The recent history covers at most 240 ms and 40 measurements, retaining earlier
points through brief detector gaps. A curved path may still be rising on screen
when its later descending crossing is predicted; it does not have to pass its
apex first. Residual, measured-velocity, uncertainty and extrapolation limits
still apply. Horizontal travel alone cannot establish a future line crossing.
No model box, stationary noise, stale capture, or an uncertain trajectory can
create a swing.

Keep the acquisition box around the actual release area, away from the pitcher's
glove during the windup and from result icons. A moving ball in the hand can
otherwise start a false pitch and consume its one allowed swing before release.

The white rectangle is the measured model detection. The trail shows measured
positions. The point on the contact line is an extrapolation, with an uncertainty
margin. In calibrated mode, green means the projected baseball overlaps the
configured zone; red means it does not. The legacy screen-line predictor keeps
its horizontal point/margin test. These overlays are separate from a game's umpire
decision.

**Strikes only is a calibrated 2-D heuristic.** Perspective, pitch depth, camera
motion and curved flight mean a screen trajectory cannot reliably distinguish
all high/low 3-D strikes or guarantee plate intersection. In particular, crossing
the middle screen line is not proof that the ball reached the real contact
depth. Real labeled pitch clips and gameplay calibration are required before
claiming strike accuracy or successful batting. A future depth/arrival model
could improve this limitation; this foundation does not provide one.

## Background timing settings

The customer UI exposes **Calibrated timing adjustment** (-100 to +100 ms).
The calibrated contact clock above schedules the press. The following retained
settings describe stored bounds and engine behavior, not additional visible
timing controls. Hiding them does not reset existing saved values.

- **Legacy Timing:** -300 to +300 ms, default 0. Retained for compatibility;
  ignored by the calibrated engine.
- **Legacy Button-to-contact lead:** 0 to 500 ms, default 120. Retained for
  compatibility; the equipped reference supplies the calibrated contact delay.
- **Button hold:** 40 to 600 ms, default 350. Short taps may check swing;
  increasing hold duration does not move the start time of the swing.
- **Late detection grace:** 0 to 150 ms, default 75. A confirmed strike acquired
  within this interval after its requested deadline can swing immediately, only
  while estimated contact is still in the future. This is best-effort recovery
  and can be late. Zero skips all missed deadlines. The preview reports how far
  past the requested timing a recovery or skipped pitch was.
- **Cooldown:** 800 to 8,000 ms, default 2,500. A fresh 350 ms interval with no
  detected ball in the acquisition area is also required. With the pitching box
  disabled, this clear interval covers the full frame. Result icons outside an
  enabled acquisition box cannot prevent the next pitch from rearming.
- **Confidence:** the minimum detector confidence. Raising it can reduce false
  boxes but can also miss the small, fast-moving ball.

The remaining visible controls update while vision runs. Changing calibrated timing, boxes, mode, button,
confidence or revision cancels a pending schedule, starts a new packet session
and reacquires a trajectory. A pitch that already issued a command stays consumed
until cooldown and ball-clear conditions are satisfied; editing settings cannot
make that pitch swing again.

Live view also shows **Auto Swing ON/OFF**, the current output/stop reason, and
an **Enable Auto Swing / Stop Auto Swing** button above the preview. It uses the
same model, receiver, and calibration checks as the settings checkbox. Detection
can continue while output is off; PCI also requires Auto Swing to be enabled.
**Controller shortcut:** hold **R2** and press **D-pad Left** to toggle Auto Swing
on or off. Release D-pad Left before the next toggle; R2 can stay held. A held
combination fires once, and trigger fluctuations cannot repeatedly toggle it.
The shortcut reads Titan's fresh physical input in Apollo's existing refresh
loop, even while output is off; it does not require window focus or another GPC
receiver. R2 uses the existing native trigger threshold (10%). It uses the same
enable/cancel path as the mouse button, preserving timing and PCI settings.
It cannot arm another script, bypass missing calibration/receiver/capture, or
activate while editing boxes or holding Circle. A press while unavailable
is not queued for later; release D-pad Left and press it again after recovery.
A detected physical Circle press stops both swing and PCI output. X/Cross,
Square and Triangle remain normal manual inputs and do not disable Auto Swing.
Receiver v1.04 applies the same Circle-only stop locally, including queued and
active swings; update older receivers along with Apollo. Automatic Circle output
does not stop the receiver, since the stop reads physical input only. The status
names the button and stays visible outside settings. It does not automatically
re-enable after a stop; use the shortcut or the Enable Auto Swing button.

**Pitching-box shortcut:** hold **R2** and press **D-pad Right** to enter pitching-box
adjustment. Move the box with the left stick and resize it with the right stick.
Release D-pad Right, then press it again while holding R2 to save and finish,
exactly like **Done**. Each press acts once; a held combination or R2 jitter does
not repeatedly enter/exit. The shortcut also works for box setup before a model
is loaded, provided MLB Vision is selected and Titan has fresh physical input.
Entering adjustment stops Auto Swing and PCI; finishing keeps output off. Use
**R2 + D-pad Left** to resume when ready. Startup/reconnect with Right already
held requires a release first. Pressing both D-pad directions together is ignored.

Commands are queued only within a 75 ms horizon. Apollo continues measuring the
trajectory until then instead of consuming a pitch on an early, changing estimate.
This changes when it commits a schedule, not the requested timing offset or
button deadline. In replay of two September 27 recordings this removed the early
queue cancellations (4 to 7 started actions, and 7 to 11), with strike rejection
and the one-command-per-pitch rule unchanged. Replay is scheduler evidence, not
proof of successful contact in the game. The receiver's first accepted
schedule for an action ID is authoritative. Repeated packets maintain its lease;
they do not reschedule or add swings. An already scheduled action can survive
an empty detection result for up to 75 ms since its last measured ball position,
provided capture remains fresh. This cannot create or postpone a swing. Longer
gaps in a trajectory fit also cancel after 75 ms since the last valid estimate;
a single unusable fit with a still-matched ball retains the same scheduled ID.
A valid new estimate outside the zone or shifting contact more than 65 ms still
cancels immediately. Longer
loss, conflicting candidates or invalidated predictions send sustained neutral
feedback to cancel it before the swing deadline. Once that deadline passes,
ball occlusion or crossing the contact line does not truncate the already-started
button pulse. Receiver v1.01 also completes that finite press through a lost
vision lease, soft neutral or late frame; it cannot repeat or extend the press.
Manual override, disabling, editing, invalid packets and stopping still cancel
immediately. A waiting action is cancelled on loss of fresh input. Processing completion time determines whether the
deadline has passed; captured-frame time remains the measurement/schedule basis.
All acquisition, tracking without
a schedule, rejected-pitch and cooldown states also stay neutral, so latest-frame
coalescing cannot turn a lost single cancel packet into an armed heartbeat.
Neutral feedback cannot undo a button press
that has already happened. A pitch first identified beyond the configured late
detection grace after its calculated button time, including inference age, is
skipped. An immediate accepted press starts its duration at the
decision time, not at the older frame timestamp.

## Settings contract

### Optional Zone PCI control

Use **Zone** hitting, **Buttons** input, and a centered PCI anchor in MLB.
Fixed Zone, Directional and Timing are not supported by this positional mapping.
Align Apollo's strike-zone rectangle, enable **Auto PCI (Zone hitting)**, then
enable Auto Swing. PCI is never restored as live output on application startup.

New profiles use horizontal range 85% and vertical range 86%, matching the owner's
chosen defaults. These two controls are removed from the menu; the values remain
active in the background. Existing saved ranges are preserved, including after
changing other settings or restarting. Native and Python defaults match. This
does not establish optimum calibration for every camera or game configuration.
PCI smoothing starts at 20 ms.
Invert vertical movement only if the game cursor moves in the opposite direction.
**Compensate MLB PCI response curve** inverts the radial squared stick response
measured in Zone hitting. At 35% stick, cursor travel was about 12% of full travel;
diagonal tests confirmed that the curve applies to the vector's total magnitude,
not to X and Y separately. Existing profiles default to linear mapping until
calibrated. Ranges still mean the stick deflection needed at each zone edge.
**Horizontal/vertical correction** shifts the screen-to-stick mapping independently
of the strike zone and trajectory, in percent of half-zone width/height. Positive
means right/down. Corrections apply before curve inversion; they never modify
detected ball positions, swing timing, or strike classification.

Corrections support up to one zone half-extent in either direction (−100 to
+100%). A predicted ball center in the contact view can have a consistent offset
from the PCI position needed in the game's feedback. Compare several pitches'
PCI placement feedback before applying a correction; preserve the timing when
it is already Good. This is a local position calibration, not a replacement for
trajectory estimation or a universal correction for all cameras and hitters.

The September 27 static calibration for Peter's current Retro batting view used
range X 85%, Y 87%, correction X +1%, Y −7%, with radial compensation enabled.
Cardinal 35/60% commands fitted the response; seven reserved larger/diagonal
positions had 0.95 px mean / 1.51 px maximum prediction error. This measures
static cursor mapping, **not** trajectory accuracy or successful bat contact.
Recheck calibration after changing camera, PCI anchor, or hitting settings.
All PCI settings apply live. In **Follow** mode, moving the physical left stick at least 20% on
either axis overrides both automatic axes immediately in GPC; centering both
axes below 12% returns control. Physical Circle retains its immediate stop.
In **Snap at swing** mode, the left stick stays manual outside the bounded
swing window; within that window the predicted PCI position overrides it.

`swing_pci.py` reuses the confirmed ball track without a second detector pass.
It maps a bounded prediction of the ball at bat contact to stick deflection
relative to the strike-zone rectangle, bounds output to the stick circle, and
uses elapsed time for smoothing. `swing_trajectory.py` first uses coherent inverse
ball-size growth to constrain perspective and curved X/Y motion (six observations,
70–200 ms of history, at most 400 ms or three times the observed span). It rejects
elongated/inconsistent sizes, near-singular depth, excessive residuals and velocity.
Without that fit it uses a bounded quadratic curve (five observations, 50–180 ms
history, at most 200 ms or 1.5 times the observed span). It does **not** use the swing predictor's
fixed-height contact line for vertical positioning. This is calibrated 2-D
tracking, not a measured 3-D plate intersection or a guarantee of contact.
The purple cross marks the requested screen target, not a measurement of the
actual in-game PCI. Physical override may move the real PCI away from it.

With a queued swing, the target time is the accepted button deadline plus
**Button-to-contact lead** and **PCI contact adjustment**. Before a schedule
exists, it uses the predicted swing's contact time including the signed timing
offset, bounded to no earlier than contact from a button press issued now.
Without a swing forecast it uses that earliest possible contact. Sparse or unreliable
history falls back to the previous short linear projection. After estimated
contact, a committed swing holds its last target through the finite press rather
than chasing the ball after the bat. All stale-frame/manual override rules remain.

PCI first confirms a projected contact point across three distinct measured
frames spanning at least 25 ms (about two intervals at 60 FPS). The projections
must agree within 35% of the zone half-extents; a 75 ms measurement gap, a large
point change or a contact-time jump over 75 ms restarts this confirmation.
The existing trajectory-fit checks still reject poor curves. Detector confidence
alone does not qualify a forecast for fast movement, and duplicate frames or
coasting do not supply confirmation evidence.

Once confirmed, large placement errors reduce the effective smoothing toward
4 ms: at an error of 60% of a zone half-extent or more, a 60 FPS update closes
about 98% of the command gap. Within 10%, the selected **PCI smoothing** applies
fully, with a continuous transition between those distances. This uses the
calibrated screen response, including radial compensation. The same rule applies
to later corrections, so a developing break can reposition PCI again; it never
permanently locks the first forecast. Weak projections retain normal smoothing.
Zero smoothing still follows every target immediately. Fractional corrections
accumulate internally before rounding the controller packet to integer axes.

The purple target label shows **confirming contact**, **positioning**,
**correcting**, **coasting**, or **holding**. These describe requested controller
output, not a measurement of the in-game cursor. The existing model supplies all
observations; this adds no second GPU pass and does not change swing scheduling.

**Capture delay for PCI** independently adds the estimated delay from the game
image to capture arrival. It defaults to zero; timestamps only measure processing
age after arrival and cannot establish HDMI/capture latency. This projection-only
value never delays the physical swing, extends a lease, or moves the committed
button deadline. A negative swing timing adjustment may suggest a starting value,
but is not a measurement and may include other timing preferences.

Before swing commitment, an empty detector result can extrapolate the existing
confirmed PCI track for at most 75 ms since its last measured ball, including
processing age. These positions never enter the measured trajectory or create
a swing. The PCI lease shrinks with that measurement age; new video frames
cannot renew it. Ambiguous candidates release PCI immediately. During
an already started swing, fresh frames may hold the last target until the finite
button hold ends if the ball is obscured or leaves the tracking area. Capture
loss, stale frames, editing, disabling, and a new settings session clear PCI.
The receiver's independent PCI lease is at most 75 ms including host frame age;
its expiry releases the stick even if an already committed button pulse finishes.

Cancelling a queued swing because its timing/strike estimate changed no longer
discards a still-measured ball track. The sender first sustains neutral output
for 100 ms to cancel the waiting action across frame coalescing, then PCI may
resume on that same confirmed measured track. This does not re-arm a second
swing for the consumed pitch. Lost or ambiguous tracks are still cleared.

All boxes are normalized `[left, top, width, height]` inside the capture image.

| Key | Default | Meaning |
| --- | --- | --- |
| `swing_model` | empty | Apollo ball model manifest; stop vision before changing |
| `swing_confidence` | 0.35 | Detector threshold, 0.05–0.95 |
| `swing_enabled` | false | Explicit automatic-output toggle |
| `swing_revision` | 1 | 32-bit positive configuration revision |
| `swing_button` | 1 | 1 Cross, 2 Square, 3 Circle |
| `swing_timing_ms` | 0 | Signed timing adjustment |
| `swing_lead_ms` | 120 | Calibrated button-to-contact lead |
| `swing_pulse_ms` | 350 | Button hold duration, 40–600 ms |
| `swing_late_grace_ms` | 75 | Maximum missed-deadline recovery, 0–150 ms |
| `swing_cooldown_ms` | 2500 | Minimum delay after a consumed command |
| `swing_strikes_only` | true | Require projected baseball to overlap the zone in calibrated mode |
| `swing_pitch_window` | true | Restrict initial acquisition to pitch box |
| `swing_pitch_box` | `[.35,.15,.30,.40]` | Initial ball acquisition area |
| `swing_zone_box` | `[.40,.52,.20,.32]` | Calibrated strike box/contact line |
| `swing_edit_box` | 0 | 0 none, 1 pitch box, 2 strike box |
| `swing_pci_enabled` | false | Optional PCI; requires Auto Swing enabled |
| `swing_pci_snap` | false | Manual PCI until 50 ms before a queued swing; bounded stick takeover through the button hold, at most 350 ms after the press |
| `swing_pci_x_range` / `swing_pci_y_range` | 85 / 86 | Background deflection at the zone edge; saved values retained, 10–150%; output bounded to 100%; no range sliders |
| `swing_pci_lead_ms` | 30 | Additional PCI contact projection time, 0–100 ms |
| `swing_pci_capture_delay_ms` | 0 | Additional game-image-to-capture delay used only for PCI projection, 0–300 ms |
| `swing_pci_smoothing_ms` | 20 | Fine-correction response time, 0–100 ms; confirmed large moves reduce smoothing automatically; zero disables |
| `swing_pci_invert_y` | false | Reverse vertical stick output |
| `swing_pci_x_offset` / `swing_pci_y_offset` | 0 | Mapping correction, −100 to +100% of zone half-width/height; right/down positive |
| `swing_pci_squared_response` | false | Invert the measured MLB radial squared response; check PCI placement after changing |
| `swing_auto_zone` | false | Find and hold the game's strike-zone rectangle between pitches; waits for a first confirmed match |
| `swing_focus_detection` | false | One fixed crop around both calibrated boxes; validate with the selected model/camera |

### Focused detection

The optional **Focus detection around pitcher and strike zone** checkbox uses a
stable view containing both boxes plus surrounding context. The view is now
**10% narrower and 10% shorter** than the original focused crop (normally at
least 36% of the frame width and 54% of its height). It shrinks around the old
crop's center; unusually large or separated setup boxes limit the shrink so
both remain inside the image. This reduction does not accumulate over time.
It runs one CUDA inference pass and converts
every box back to full-frame coordinates before tracking, drawing, swing timing,
or PCI mapping. The release box still gates acquisition. The crop does not follow
the ball or change when a swing starts. The preview outlines the detection area.

This changes the ball's scale seen by an existing model, so it defaults off.
Validation on September 27, using the original larger crop, found that the user's v4 model with their Retro
calibration detected 46 of 54 labeled balls versus 37 in full-frame mode, with
zero unmatched predictions in either case at 13% confidence and IoU 0.5. That
small validation set is three held-out pitches from an old recording; it is not
proof of accuracy across pitchers/cameras. Fresh recorded pitch replays and
live Titan output are retained in `artifacts/pci-control/`.

## APSW protocol

The Python script never opens the Titan USB device. Apollo independently validates
and routes its feedback to the installed receiver. Every new enabled/revision
session begins with neutral feedback before any action.

| Offset | Size | Content |
| ---: | ---: | --- |
| 0 | 4 | ASCII `APSW` |
| 4 | 1 | Version 3; current host requires receiver v1.04 for Snap capability |
| 5 | 1 | Flags: 0 neutral/cancel waiting, 1 armed heartbeat, 3 action, 8 explicit abort |
| 6 | 2 | Total length 36, big-endian |
| 8 | 4 | Nonzero session, big-endian |
| 12 | 4 | Monotonic nonzero packet sequence, big-endian |
| 16 | 2 | Action ID, big-endian; zero outside action packets |
| 18 | 2 | Pulse milliseconds, big-endian; zero outside action packets |
| 20 | 2 | Lease 150 ms, big-endian |
| 22 | 4 | Configuration revision, big-endian |
| 26 | 1 | Button selector, 1–3 |
| 27 | 1 | Reserved zero |
| 28 | 2 | Wait milliseconds, 0–750, big-endian; zero outside actions |
| 30 | 1 | PCI mode: 0 absent, 1 Follow (flags 1 or 3), 3 Snap (flags 3 only); other values rejected |
| 31 | 1 | PCI X + 100, range 0–200 when active; otherwise zero |
| 32 | 1 | PCI Y + 100, range 0–200 when active; otherwise zero |
| 33 | 1 | PCI lease, 1–75 ms, no greater than main lease; otherwise zero |
| 34 | 2 | Sum of bytes 0–33, big-endian |

The Python scheduler currently uses at most 75 ms of the protocol's 750 ms wait
range. It emits flags 0 while idle, flags 1 for PCI tracking without a swing
schedule, and repeated flags 3 while maintaining one scheduled swing.
Wait is relative to the packet's captured frame timestamp; Apollo removes
elapsed frame age when routing. `captured_ns` is the capture driver's arrival
timestamp, not the original camera exposure or HDMI presentation time. Frames
older than 75 ms and processing gaps over 150 ms are neutralized. The native
router and receiver separately enforce their own freshness and output guards.
An individual expired feedback frame cancels queued output while keeping the
Auto Swing checkbox enabled. A fresh neutral handshake is required before any
later action; a cancelled action cannot be replayed. Invalid packets, lost
capture/Titan availability and physical Circle input still turn output off.
An already-started press is finite and can finish across a vision gap. Flags 8
is an explicit stop that cancels both waiting and active presses immediately;
it never arms output. The host retains the ability to send this hard stop even
after sending soft neutral for a dropped frame. Version 1/2 packets and older
receivers are rejected by the new path rather than silently mixing protocols.

## Verification

### November 6 local Strike Zone 2 calibration

The owner preview now has a separate experimental Strike Zone 2 / Titan Two /
Cross / All-Star calibration for the existing v4 detector, using focused
detection. Retro's profile and corrections remain in their original namespace.
The new profile is private owner data, not a bundled customer default.

Repeated owner practice trials found usable timing, but the detector lost the
incoming ball near impact or produced noisy size estimates. Those recordings
failed the existing native-box calibration exporter and were not relabeled as
passing that method. Instead, three Good contacts were reviewed directly in raw
frames. White-ball circle candidates were visually checked, an incorrect
candidate was excluded, and the final three clean image measurements beside each
collision were used for a local radius interpolation. The saved uncertainty
includes the collision frame interval, pixel bounds, fit residual and observed
curvature. Measured Titan output edges supply the combined button-to-captured-
contact interval. These image references are explicitly distinguished from
native detector boxes; the original exporter's gates are unchanged.

The profile passes the existing calibration parser. An initial -15 ms correction
produced seven observed full swings through the normal licensed native engine
and Universal receiver: all seven made contact, the first three had Good timing,
and the later four were Late or Very Late. That setting was not retained.

A separate trial with the correction moved earlier to -35 ms produced ten
observed full swings without physical button input: nine Good timings and one
Just Early, including five consecutive Good timings at the start. These were
98-100 mph four-seam practice fastballs. All ten had contact feedback, with
two Good, five Okay and three Weak contacts; timing success does not establish
correct PCI placement or good batted-ball results. Actual Titan output edges
were checked against recorded game feedback. The -35 ms correction survived
an app restart before this trial and is saved only in this camera/transport/
model/button context. This is a small local test, not a general accuracy score.
Other pitch types, difficulty levels, Remote Play and other players remain
unverified. Automatic output was explicitly switched off after testing.

The temporary owner menu/measurement tools were stopped and the embedded
Universal slot-1 receiver restored; other slots and licensing were preserved.
Private captures, annotations, profile copies and receipts stay outside Git.
No app binary, backend deployment, GitHub CI or public release changed.

### November 6 local Strike Zone 2 PCI placement

Beta 0.4.14 prepares these nonidentifying measurements as product resources for
the exact v4 detector and encrypted customer manifest. Selecting Strike Zone 2
on Titan with Cross equips its focused timing/PCI reference if no compatible
saved profile exists, using -35 ms only when no correction has been saved.
Retro remains the default camera and retains its own calibration. SZ2 Remote
Play and other swing buttons do not silently borrow this Titan/Cross reference.
The camera remains marked testing; mixed-pitch timing and other setups require
further acceptance. Private source captures and owner profile metadata are not
part of the product resources.

The initial timing-only profile had no separate PCI depth reference. Actual
Titan stick output was active, but reviewed game feedback showed PCI above the
ball on several weak contacts. Timing success was not PCI success.

Six distinct pre-button native-log fits were matched against visually reviewed
feedback ball centers mapped from the result grid into the held full-frame zone.
They span horizontal and vertical locations. Four other pitches were reserved
for validation before fitting. One shared apparent radius, about 26.58 px, is
used only for PCI placement. Held-out median forecast mismatch decreased from
128.3 to 21.2 px, with a maximum of 35.7 px. The existing placement gates
(six calibration/three validation pitches, spatial coverage, projection bounds,
median/max error and improvement) were retained. The native trace lacks the
Python exporter's projection metadata, so this private analysis explicitly uses
the recorded queued-decision frame and reproduces the native contact projection;
it does not relabel that trace as a Python exporter output.

The new content-addressed profile preserves the original contact samples, radius,
model binding and combined button interval. The -35 ms timing correction remains.
Only Strike Zone 2's trial horizontal/vertical corrections were reset to zero so
they do not add a second placement correction. Follow mode, the radial response
curve, smoothing, licensing and receiver safeguards remain unchanged. The prior
profile and owner tuning were backed up privately.

A fresh normal licensed Titan run produced 13 actual swing output edges with
no physical button input. With the current Guerrero practice batter and mixed
sinkers/sliders/sweepers, six swings showed Perfect/Perfect and seven showed Good
contact; none showed Okay or Weak contact. The other timing labels were four
Early, two Just Early and one Very Early. This is a short local validation with
a different batter and pitch mix from the earlier Bateman fastball run, not an
accuracy benchmark or a controlled contact-rate comparison. Broader timing
calibration remains necessary. No app code, binary, backend or public release
changed; captures/review/profile stay private and automatic output was left off.

`tests/unit/swing_tests.py` exercises synthetic tracking trajectories, packet
layout, invalid settings, crop-coordinate mapping, strike rejection, ambiguous
tracks, signed timing, capture staleness, session resets, consumed-pitch lockout,
candidate confirmation/reacquisition, readout units and frame-age compensation,
missing-data readouts, and model-free/disabled preview. Tests do not train a model, run CUDA, operate
Titan hardware, or establish gameplay accuracy.

The C++ controls, live-settings integration, resource packaging and native
router/actual receiver header have separate regression tests. The initial GPC
was also compiled by Gtuner IV 1.11.3.1 on 2026-09-22: 1,011 bytes, recorded in
`artifacts/auto-swing/compile.json`. This was an offline compile, not an
installation or an on-console batting test.
