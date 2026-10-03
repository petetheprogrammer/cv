# Apollo status

## Local application updater — 2026-10-03

The update window, signed-manifest verification, streamed/verified downloads and
Velopack handoff are implemented. A separate fixture upgraded from 1.0.0 to 1.0.1
and restarted, preserving settings/model sentinels. Cancellation and restart
blocking also passed. Source includes unit coverage and the real integration
test in GitHub verification. Nine relevant local CTest suites passed. Corrupt
downloads were rejected and a verified package could not be modified before
handoff. This is local verification, not a public rollout:
no public feed, production signing key or clean customer-machine certification
has been configured. Existing customer readiness gates remain false. See the
[implementation and release workflow](docs/app-updates.md).

## Compact workspace and automatic slot 3 — 2026-10-03

The default workspace now uses compact side columns and a large central preview.
Starting vision opens a compact controls window; Auto Swing keeps its everyday
controls visible and puts setup/advanced tuning behind expandable sections.
Layout migration preserves the old layout, and later customizations persist.

Start vision for each built-in script now equips its paired receiver in Titan
slot 3, replacing a different receiver through Apollo's independent toolchain.
Matching installed receivers avoid a flash rewrite. Actual runtime identity must
confirm slot 3 before vision starts. Cancellation never terminates an in-flight
writer or subsequently starts vision. See [the startup reference](docs/script-startup.md).

Seven startup/capture/import/UI suites passed, plus `swing_controls` and
`workspace_layout`. Real-device validation installed Fishing then restored Auto
Swing v1.04 in slot 3, preserving slots 1 and 2. A measured 1.15-second Windows
USB-close pause exposed a false capture-watchdog timeout; the watchdog now lets
queued frames drain for one timer interval, while existing feedback expiry stays
unchanged. The updater implementation is described above; the broader
[marketplace design](docs/marketplace-and-updates.md) still includes future work.

## Independent Titan toolchain — 2026-10-01

Apollo now compiles the four bundled receivers with an original GPC2 subset compiler and installs internal slots through its own Windows HID programmer. The desktop, Resources and slot manager no longer launch Gtuner, and build/install rules exclude the old vendor helper. The compiler requires only the standard library in Apollo's private Python runtime. Full GPC2 compatibility is not claimed: combos, printf, PMEM and arbitrary vendor libraries fail compilation before any write.

All four receivers match saved official-compiler output byte-for-byte when using the same metadata stamp (1,513/1,393/683/812 bytes for Aim/Swing/Fishing/Meter). The authorized real-device test installed an independently generated pass-through probe into slot 3 and restored Auto Swing v1.03 with Apollo's native writer. Slots 1 and 2 were unchanged. Firmware 1.12.3.1 is explicitly checked; only internal slots 1–3 are enabled for writing. Post-write verification checks directory metadata twice, not executable readback. USBPcap was only a development verification tool; customers do not need it or elevation.

Validation: 13 relevant CTest suites passed, including compiler golden/error/import checks, programming packets, monitor/slot/GCV protocols, receiver logic, UI slot lifecycle and Resources. The compiler/import suite now contains 14 tests. The deployed Resources button completed a real Prepare/Compile/InspectSlots/ProgramSlot restoration with no vendor helper, then reconnected and reloaded Auto Swing in slot 3. An independent native check confirmed the running script, three successful directory reads and fresh controller input. Disconnected startup/layout smoke checks passed. See [the implementation reference](docs/titan-independent-toolchain.md), [wire reference](docs/titan-two-slot-programming.md) and local receipts in `artifacts/titan-independent-20261001`. Historical entries below describe earlier development states.


## Minecraft fishing - 2026-09-22

Current model/recovery update: trained the user's new single-class bobber ZIP
`Downloads/Minecraft.v1i.yolov8-obb.zip` separately. 182 images, 179 boxes,
zero exact decoded duplicates; timestamp-minute groups split 116/35/31.
YOLO11n on RTX 3070 CUDA, max 100 epochs, early-stopped at 60, best epoch 40.
Held-out precision .909, recall .963, mAP50 .947, mAP50-95 .484; shared scenery
limits generalization claims. Equipped `Desktop/models/minecraft-bobber-v2/
minecraft-bobber.json`, checkpoint `training/weights/best.pt`; old model kept.
The API/UI accept the single bobber class and the old two-class model.

Per user's explicit instruction, FOUR SECONDS without any in-frame bobber now
sends one L2 recovery press and resets that timer. Continued absence repeats
only after another complete four seconds; any bobber resets the interval.
Displacement-based reel and one scheduled recast remain; pending recast takes
priority over recovery. Stale capture/disabled controls still cancel output.
Thirty-three Python tests and receiver, controls and CV window suites pass.
Offline exported callback confirmed CUDA and neutral feedback, median 11.46 ms;
10 of 22 unlabelled recorded PS5 frames had boxes, not an accuracy/catch claim.
New executable/Python deployed with matching hashes. Capture/vision running,
slot 3 active; confidence 30%, Bite drop 12 px, recast 2,000 ms preserved.
The user then tested at the lake: live logs confirmed bobber acquisition and
motion tracking, and a model box is visible on the bobber. They changed
confidence to 20% and disabled automation; preserve those changes. No completed
catch/recast cycle is claimed yet. Capture/vision remain running.
Evidence and reproducible preparation/training: artifacts/minecraft-bobber-v2/.

Previous correction: user wants downward MODEL-BOX displacement to trigger L2,
not a class-name transition. Implemented BoxMotion on existing CUDA detections:
learn resting box-center height for 200 ms; reel on two consecutive downward
observations exceeding the adjustable Bite drop (default 12 px at 1080p,
scaled with resolution). Class flips alone cannot reel. A reel schedules one
recast; no periodic empty-frame retries. Live Bite drop control preserves the
enable/session state. Preview shows baseline, trigger line and measured drop.
Twenty-seven Python tests pass, including motion with a constant class, jitter,
upward motion, threshold changes, resolution scaling, loss/reacquisition and
one reel/recast per dip. A temporary line-geometry experiment was discarded
before integration at the user's direction; only model boxes drive fishing.
Rebuilt/deployed with matching source/executable hashes; all four fishing
receiver, controls, Python and CV window suites passed. CUDA vision is running;
selected the installed Fishing receiver in slot 3. Preserved the user's current
30% confidence and 2,000 ms recast delay; new Bite drop starts at 12 px.

Previous correction: the user reported the automatic retry was casting/reeling
every two seconds. Removed all periodic L2 retries. An empty startup may cast
once; observing any bobber also consumes that startup opportunity. After a
cast or observed bobber, missing detections keep waiting without pressing L2.
Only the existing confirmed-dip reel schedules one follow-up cast. Reacquiring
a moved bobber cannot rearm startup casting. The user's 2,000 ms setting now
applies solely to the delay after reeling. Twenty Python tests passed, including
a minute without detections producing exactly one startup cast, lost tracking,
reacquisition, and multiple reel/recast cycles with no timer-driven extra input.
Rebuilt and deployed the executable and Python script with matching hashes;
fishing controls, Python, and CV UI checks passed. Titan remains connected in
slot 3 and CUDA vision/capture are running. Auto-fishing is left OFF: the live
preview has an existing line out, so enable after reeling it in to avoid an
ambiguous startup. No live catch is claimed for this correction.

Previous update (superseded): user requested "model detects nothing -> cast".
Implemented a 500 ms continuous no-detection grace period and automatic repeat
casts spaced by max(1,500 ms, configured recast delay). Missing detections no
longer cause a five-second timeout or tracking-loss pause. A visible bobber
stops retries. Capture interruptions still cancel output. The starting-state
checkbox and old setting were removed. Seventeen Python tests passed, including
repeated empty frames, cooldown, flicker, reacquisition, and disable/stale guards.
The UI/CV regression checks also passed. Deployed and restarted Apollo with
capture, CUDA vision, and Auto-fishing enabled in slot 3. Live logs confirmed
empty detections triggered successive cast actions and a detected bobber
entered waiting-for-bite state. The user's current recast delay is 2,000 ms.
This confirms live state/output requests, not a verified catch. The model can
still miss a physically visible bobber and consequently request an extra L2.
The earlier starting-state approach below is historical and superseded.

Recast correction: the user confirmed reeling works and asked for the following
cast. The reel phase now unconditionally schedules one separate L2 press after
the configured delay, instead of requiring 300 ms without a detection box.
Reel detection and the model were preserved. The logs also showed startup's
first command labeled as a cast while the user already had a line out. A new
starting-state checkbox marks that first command as a reel with a timed recast.
Thirteen Python tests cover lingering detections, separate action IDs, cancel
before the deadline, and startup with an existing unrecognized line. The UI
was rebuilt; the installed GPC receiver/protocol is unchanged.

Built first-party CUDA bobber detection, typed APFI L2 pulse output, dedicated
fishing controls, cast/reel/recast state machine and disable/manual/stale guards.
User confirmed L2 cast/reel, UI toggle and replacement of slot 3. Trained YOLO11n
from the user's 257-image fishing v8 ZIP; known recording groups kept together
(176/50/31). Maximum 100 epochs, early-stopped at 50. Two bobber classes; the
inconsistently annotated rod class was excluded. Model is under
`C:/Users/Peter/Desktop/models/minecraft-fishing-v1/`.

Apollo Fishing v1.00 installed and directly activated in slot 3; slot 1/2
metadata unchanged. Green Meter remains in original source/model locations and
has a separate backup at `backups/green-meter-20260922-003310/` including Python
helpers, model, settings and restore instructions. Its saved timing was -350 ms.

Deployed Apollo selects Minecraft fishing, confidence 40%, recast 1,000 ms.
Existing requested capture settings remain 1080p/120 FPS. Capture and vision
work; automation remains OFF pending the live test. The user was asked to equip
a rod, face water with the line reeled in, and reply Ready to fish. Do not send
fishing commands while they are still placing water/holding a bucket.

Tests: nine Python transition tests, native router/actual GPC receiver header,
UI controls, affected CV/aim/meter tests passed. Offline CUDA callback check on
31 real images resized to 1080p: median 8.27 ms, outputs neutral. The initial PS5
preview did not consistently box a visible bobber. A later raw diagnostic frame
shows the user holding a bucket with no bobber, so it cannot test that issue.
Need PS5 surface/dip footage to verify model transfer and consider a closer
detection region. No real catches or successful automatic cycle claimed yet.
See `docs/apollo-fishing.md` and `artifacts/minecraft-fishing/`.

Previous Overwatch work completed: red-blue-v4 fine-tuned the existing v3 model,
finished at epoch 29 and was equipped at user request. Its model/settings remain
saved separately. The September 21 entry below describes an earlier work stage.

## Overwatch red/blue data refresh — 2026-09-21

The user requested additional Roboflow Overwatch/OW/OW2 data with red enemies
and blue teammates, avoiding already downloaded examples. Audited all five
existing sources and verified current teams-v3 checkpoint/exposure hashes.
Created a 57,276-record downloaded-image identity index (not a unique-image
count) covering byte hashes, decoded pixels and original Roboflow names.

Shortlisted `ow2/ow-models` v4 after reviewing six public originals. It includes
enemy/teammate body labels and actual red/cyan gameplay colors, but rotated
augmentation and cropped frames require full ZIP review. Different project
names do not prove no image overlap. The user chose manual ZIP download;
recommended format is YOLOv8 bounding boxes. **No new training has started and
the equipped teams-v3 model is unchanged.** Next: audit the downloaded ZIP,
deduplicate against all sources/exposures, review body labels/colors, then
prepare a separate compatible-class CUDA fine-tune and held-out comparison.
Evidence and continuation instructions: `artifacts/overwatch-red-blue-refresh/README.md`.

## Trained Green Meter locator - 2026-09-20

Prepared the user's `Vision.v1i.yolov8-obb.zip` (212 labeled meter frames) as a
verified separate bounding-box copy. Visual audit confirmed early, partial and
full meters. Training groups known clips rather than retaining the tiny 8/4
validation/test split; derived opposite-side background crops stay with their
source group. Final counts: 177 train / 53 val / 52 test, including 70 background
crops. Unknown-clip filenames share one held-out group; this is not proof of
fully independent matches. Original source images and ZIP are unchanged.

YOLO11 nano CUDA training completed after 79 of at most 100 epochs with early
stopping, batch 16, 640 letterbox, two loaders and RTX 3070. Model and reusable
checkpoint: `Desktop/models/green-meter-v1/run-20260920-112526/green-meter-locator.json`
and `training/weights/best.pt`. FP32 was selected after measured FP16 comparison.

Added `apollo_cv.meter_model` and optional `meter_model` / `meter_confidence`
settings. CUDA proposes a bar location; fresh source pixels measure paired
rails, both head strokes, full-bar endpoint and white fill. Bounded pixel tracking
avoids repeating inference on every frame, with revalidation at five frames /
75 ms and on tracking loss. Top-third exclusion, physical-Square gating,
full-bar prediction, live Timing, ambiguity rejection and APMG/GPC are retained.
Small geometry work stays on CPU with two OpenCV threads. CUDA initialization
failure is explicit; a configured model never silently switches to CPU inference.

Actual CUDA replay found valid observations on 35/39 held-out positive frames
versus 32/39 previously, and 166/212 across the full set versus 138/212 (including
training images). No valid observations on 26 derived bar-free test/val crops.
Acquisition: 11.4 ms median, 16.5 ms p95. Tracking-only replay frames: 1.44 ms
median; periodic model checks: 11.0 ms median. These exclude capture/display/USB
and do not establish live green-shot accuracy. Four held-out frames still fail.

Ten new decoder/tracking tests, 90 Green Meter tests, 11 CUDA backend tests and
14 prediction tests passed. Deployed Python files match source hashes. Apollo's
real worker started successfully and reports the CUDA meter model; capture and
vision are running. The existing -200 ms timing was preserved at startup. A
later UI read observed user controls at -137 ms with Auto-release Square ON;
those live changes were left intact. The last capture selection is 1080p /
120 FPS target, not a claim of measured 120 FPS delivery. No Titan slot or GPC
installation was changed by this deployment.

Evidence, model provenance and reproduction:
`artifacts/meter-model-addition/README.md`, `runtime-evaluation.json`,
`tracking-benchmark.json`, `live-worker.log`, `live-controls.json`, and
[Green Meter guide](docs/green-meter.md).

## Enemy and teammate transfer training - 2026-09-20

The user approved a separate ally/enemy model fine-tuned from the equipped
enemy-v2 checkpoint. Prepared `Merge OW.v3-ow-v2.yolov8-obb.zip` as a separate
verified bounding-box copy, preserving all source images and class IDs. The
training recipe excludes 662 recognized death/killcam/spectator frames and their
source-frame variants. It contains **9,283 train / 580 val / 201 test images**,
with both classes present in each split. No known duplicate/cross-split or parent
exposure overlap was found. This is a visual sample/HUD audit, not full label
verification; unknown recompression and neighboring video frames can evade checks.

The parent uses `enemy_nameplate, enemy`; the child learns `ally, enemy` and
targets only `enemy`. Added an explicit reviewed `--reset-classifier` CLI path:
retain compatible detection features/box regression and restore fresh final
classification weights and biases. Default class-order mismatch rejection and
normal checkpoint/inventory/history validation are preserved. Five transfer
tests (including real YOLO11n tensor preservation/forward pass), four status,
15 lineage and 12 importer tests passed. No native UI rebuild is needed for this
external training run; the new CLI feature is in the source training tools.

The CUDA job completed under `Desktop/models/overwatch-teams-v3`, with
60 epochs, batch 16, 640 input, two loaders, AdamW 0.001 and source-matched stretch
preprocessing. The run completed September 20 at 15:12:55 UTC, followed by the
held-out comparison at 15:13:02 UTC. On 201 held-out images at 29% confidence,
the new model found 158/179 enemies (88.3%), versus 142/179 (79.3%) previously;
0/117 allies were called enemies, versus 26/117 previously. Unmatched enemy
predictions fell from 33 to 13. This comparison excludes the runtime color filter,
tracking and Titan output; it does not guarantee current-gameplay accuracy.
The user subsequently requested activation: **overwatch-teams.json is now
equipped**, and the actual worker confirms `overwatch-teams.onnx` on CUDA with
`enemy` as its only target. Switched back to `aim_engine.py` and activated the
existing Apollo Aim Engine v1.03 receiver in Titan **slot 2**. Titan aiming is
ON with **R2** activation. Model selection retained all aim sliders and the
red/blue filter; a later live confidence change from 29% to 42% was left intact.
Green Meter's model settings and timing remain saved for switching back.
Evidence: `artifacts/team-model-addition/equipped.json`, `equipped-ui.json`,
`equipped-worker.log`. This verifies deployment, not in-game target accuracy.

Current state and exact paths: `artifacts/team-model-addition/run-info.json`,
the run's `status.json` / `final-status.json`, and `run-result.json`.
Startup verified actual epoch-1 CUDA batches in
`Desktop/models/overwatch-teams-v3/run-20260920-095707`, all six class-output
tensors reset, version-3 ancestry, two loaders and unchanged aim settings.
Evidence: `artifacts/team-model-addition/startup-verified.json`.
The completed manifest is `overwatch-teams.json`; reusable weights are
`training/weights/best.pt`; comparison is `team-comparison.json`. Full reproduction,
limitations and progress-window recovery: `artifacts/team-model-addition/README.md`.

## Enemy-focused transfer training - 2026-09-19

Completed all 60 epochs and exported successfully at 23:02 UTC. The user requested
activation; Apollo now selects `overwatch-enemy.json` from this run, with live
CUDA vision and Titan aiming enabled on the existing R2 hold. Only the selected
model changed; tuning and red/blue filtering were retained. Manifest hash and
enemy-only target selection were verified. Evidence: `artifacts/red-enemy-addition/equipped.json`.
Gameplay improvement has not yet been confirmed by the user.

The user chose a separate enemy-focused version initialized from the existing
30k Hero checkpoint, without replaying unchanged Hero/Mega/Pack labels. The new
`redenemyyolov8obb.zip` has 7,381 images; a verified separate bounding-box copy
normalizes two enemy-body classes into `enemy` and preserves `enemy_nameplate`
as a non-target class. Source images/ZIP and the original checkpoint are intact.

After cross-split and parent-exposure checks, training uses 4,040 train / 322 val /
286 test images. It retains 1,908 prior train-only images with new enemy labels;
validation/test exclude known parent exposures. 2,733 overlapping source records
are excluded. These checks do not detect every recompressed or neighboring frame.

Completed CUDA training is under `Desktop/models/overwatch-enemy-v2/run-20260919-182707`:
60 epochs, batch 16, 640 px, two loaders, AdamW 0.001. The log confirms RTX 3070
CUDA and 493/499 compatible checkpoint items transferred. Live vision was stopped
for GPU availability; capture and the selected inference model are preserved.
An interactive terminal displays progress and accepts S for cooperative stop.
The job runs independently of Apollo; do not launch another GPU job alongside it.

This is a completed training run, not a validated gameplay improvement.
Consult `artifacts/red-enemy-addition/run-info.json`, the actual run's `status.json`
or `final-status.json`, and eventual `run-result.json` for current state. Full data
conversion, ancestry, exposure checks and reproduction are documented in
`artifacts/red-enemy-addition/README.md`. No inference-model replacement occurs
automatically. The trained Apollo manifest will be `overwatch-enemy.json` and the
reusable checkpoint `training/weights/best.pt` when evaluation/export succeeds.

## Overwatch team filter and tracking stability - 2026-09-19

Added a live red-enemy/blue-teammate filter and model-class explanation to Aim
settings. Current Hero/Mega/Pack model cannot identify teams itself. Tracking now
retains the visible target instead of switching to a closer neighbor; brief
gaps retain identity for 80 ms but always send neutral while missing/uncertain.
Existing Titan receiver/manual priority/hold/freshness behavior is preserved.

Soldier baseline: strength 60%, confidence 45%, aim point 35%, radius 240 px,
deadzone 5%, stopping distance 6 px, smoothing 35 ms, lead 0 ms, red/blue filter.
CUDA replay on the RTX 3070 measured 9.22 ms median Python processing across
24 warmed samples; this excludes end-to-end capture/console latency. The 12-frame
tuning sample rejected all 12 manually identified teammate crops, accepted 3/4
enemy crops, and is not an independent accuracy benchmark. 53 Python tests plus
UI/worker/receiver suites pass. In-game tuning remains user verification.

The older merged enemy/ally model has apparent inconsistent label semantics
between its two source datasets, so it was not substituted for the current model.
Details: [aim engine reference](docs/apollo-aim-engine.md),
`artifacts/aim-model-audit-20260919/` and `artifacts/aim-tuning-20260919/`.

## Rainbow Six dataset import recovery - 2026-09-19

The downloaded YOLOv8-OBB ZIP uses rotated-corner labels and one numeric YAML
class name, both incompatible with the current axis-aligned detection importer.
A separate `Downloads/Rainbow Six.v2i.yolov8-bounding-boxes.zip` was prepared and
successfully imported through the existing Apollo UI. All 26,706 images remain
byte-identical; all 27,604 annotations retain their IDs and become enclosing
axis-aligned rectangles, clipped at image boundaries where necessary. Numeric
class name 0 is preserved as the string "0". The original archive is unchanged.

The trainer now displays Rainbow Six, 23,680 training / 1,936 validation / 1,090
test images, 28 classes, and Dataset ready. GPU training was not started. This is
a verified dataset conversion, not new automatic OBB model support. Evidence and
reproduction: `artifacts/rainbow-import/convert.py`, `conversion.json`, `README.md`
and `ui-state.json`. Existing training options/output folder remain unchanged.

## Marketplace and update distribution design - 2026-09-16

The user selected a second Windows PC for hosting and owner-only publishing for
the first marketplace. Read-only inspection verified Helios's separate launcher,
updater and version folders; its delta/update internals remain unknown. The
independent [implementation blueprint](docs/marketplace-and-updates.md) covers
application/runtime/resource separation, an updater integration candidate,
publishing, account access, storage, recovery, and the current packaging gaps.
This is design work only: no updater, server, marketplace or public endpoint has
been deployed. The running Apollo application was not modified by this study.

## Green Meter CUDA verification and CPU thread limit - 2026-09-16

After the user reported hardware instability, actual CUDA execution was verified
on the RTX 3070 using Apollo's Python environment. Saved settings already require
`meter_backend: cuda`, with `target: bar_top` and -276 ms timing. Those settings
are preserved. This is a hybrid detector: CUDA generates the broad brightness
rail mask; additional outline checks, local tracking and prediction use CPU.

Green Meter now limits OpenCV to two threads while loaded, instead of this PC's
16-thread default, and logs the count alongside its processing backend. Closing
the script, reconfiguring it, or a failed initialization restores the previous
worker thread setting. The limit does not cover all Apollo/Windows CPU work and
does not resolve the reported WHEA faults or establish hardware stability.

All 115 meter/backend/prediction tests pass, including cleanup and failed CUDA
initialization. Real-GPU replay of 49 saved frames reproduces all previous
observations exactly (29 detections), with the two-thread limit active. A short
six-sample detector-only check measured 25.95 ms median global search and 3.87 ms
local tracking; it excludes capture, preview, IPC and controller output. This
was a bounded offline check, not a hardware stress test or live shot calibration.
Evidence: `artifacts/meter-cpu-load/verification.json`, `verify.py`, `tests.log`
and `deployment.json`. Source/build/dist scripts match. Apollo was closed during
this work; the new thread limit takes effect on the next vision start.

## Green Meter gray-court and right-side recovery - 2026-09-16

The user reported misses beyond the three-point line and on the right side.
The new `greenbar/Screenshot 2026-09-16 061550.png` was inspected, followed by
two bounded recordings of original 1080p capture frames. On the right, a court
boundary merged the neutral outline into the floor and interrupted directional
contrast strokes. Gray interiors also defeated a head check requiring darkness.

Green Meter now searches individual neutral columns for contrast on either
side, retaining both short-gap and medium-gap runs, and validates their shared
observed extent. A relative-contrast head fallback supports gray interiors.
White components clipped by the fill ROI cannot masquerade as outline rails.
Small endpoint tolerances deduplicate shadow variants; the gradient pass prefers
the widest validated duplicate while preserving earlier discovery results.
No previous-frame geometry is substituted for a missing current observation.

Five small real source-resolution regression crops and their provenance are
checked into `tests/fixtures/green-meter/`. All 90 meter tests pass, including
moving crops across left/center/right positions, missing heads/notches, and
interrupted outlines. Prediction/backend tests also pass. Offline replay of 49
full frames detects 29 instead of 19, loses none of the earlier detections,
and has exact CPU/CUDA geometry parity. All nine visible meters in the first
post-update recording are now recovered; three frames without a meter remain
negative. On a newly recovered right-side frame, CUDA-assisted global search
measured 32.98 ms median / 36.47 ms p95, and local tracking 5.30 / 6.58 ms.
These exclude capture, preview, IPC, and controller output.

The user's first live check confirmed much more frequent right-side detection
but remaining instability. The subsequent refinement addresses the saved
dropouts and is deployed; the latest live retest is pending. The user's latest
-276 ms timing adjustment is preserved. Evidence and reproduction:
`artifacts/meter-position/verification.json`, `verify.py`, bounded JSONL traces,
and `build/artifacts/meter-position/stability-tests.xml`. Temporary recording
was stopped and removed from script settings; capture/vision and auto-release
remain on. Final state and matching source/build/dist hashes are saved in
`artifacts/meter-position/deployment.json`.

## Green Meter late-release correction - 2026-09-16

The meter's transparent interior exposed colored wood court behind its gray
outline. Brightness and signed-contrast searches could merge the outline into
that background and miss the shot. A complementary low-saturation rail search
now feeds the same full-shape validation. It recovers all five visible meters
in twelve newly saved frames, while the seven no-meter frames stay negative.
CPU and CUDA-assisted detection agree on those observations. The cyan outline
and bottom-two-thirds search remain unchanged.

Timing now supports -350 through +250 ms in the UI, script, and network timing
calibration. Native Connection details also show physical Square versus actual
Titan Square output using the existing monitor stream. Nine targeted CTest
suites passed, including 86 meter tests, moving transparent-meter forecasts at
-150/-220/-350 ms, receiver behavior, feedback routing, UI, and network bounds.

The deployed build is running capture at 1080p/60, CUDA search, slot 3, and
auto-release enabled. The user reported shots closer to green at -220 ms, then
confirmed **Green / excellent** most often. The test started at -220 ms; the
final UI check found a subsequent user adjustment to -266 ms, which was preserved.
Native monitoring recorded multiple output releases well before
physical release. This verifies the receiver action, not console latency or a
100% success rate across animations and backgrounds. Diagnostic recording is
finished and its temporary script settings were removed.

Evidence: `artifacts/meter-release-late/offline-verification.json`,
`native-output-01.jsonl`, `deployment-and-live-result.json`, and the CTest XML
reports under `build/artifacts/meter-release-late/`. Source/build/dist script
hashes match, as do the built and deployed application hashes.

## Green Meter detection outline - 2026-09-16

The user added `greenbar/heliosbarpic.png` and requested its detection outline
in Apollo. Green Meter now draws a thin cyan rectangle around the currently
validated meter and a green line at its measured target. It follows the current
observation and disappears immediately on loss or physical Square release.
The mark is detection feedback, not confirmation of a successful game shot.
There is no statistics block or brightness adjustment.

Drawing uses only the existing preview copy after measurements/planning; source
pixels, diagnostic images and feedback generation are untouched. All 83 meter
tests pass, including read-only source frames, moving outlines, disappearance,
initial neutral feedback and equivalent previews with tracing enabled. A saved
1080p gameplay frame was rendered and visually inspected; drawing alone took
0.022 ms median / 0.033 ms p95 in a bounded offline check. Evidence:
`artifacts/meter-preview-outline/` (verification.json, green-meter-tests.log,
preview-gameplay-481.jpg, deployment.json).

The script is installed in build and dist with matching hashes and backups.
The running vision worker needs one restart to load it. Deployment does not
write CV settings or change the Titan script.

## Green Meter lower-screen search - 2026-09-16

The user confirmed the meter never appears in the top third. Default full-bar
discovery now crops that third before CPU preprocessing and CUDA transfers;
local tracking observes the same limit. Rails are mapped back to original
source coordinates for small-region endpoint validation, which keeps complete
meters at the search boundary detectable. Targets above the limit are rejected
before association and global recovery. Preview pixels and timing are unchanged.
Legacy green-entry mode retains its previous behavior.

All 82 meter tests and seven backend tests pass, including exact-boundary
geometry, upper distractor exclusion, loss/reacquisition across the limit and
720-row CUDA input for 1080p capture. Nine saved gameplay frames retain exact
geometry and four negative scenes remain rejected on CPU and CUDA. Paired
offline broad-search medians improved 19.95 to 12.40 ms CPU and 14.58 to 10.93 ms
CUDA plus CPU geometry; local tracking stayed around 1.4 ms. Apollo was running
during benchmarking, so these are not isolated or end-to-end latency figures.

Updated source is copied to build and dist with verified hashes and backups.
Apollo is running; an existing vision worker needs one restart to load it.
Deployment did not write CV settings. The configuration checksum changed while
Apollo was running, so this task does not claim the live settings stayed fixed.
Evidence and reproduction:
`artifacts/meter-search-region/` (benchmark-results.json, benchmark-shape.py,
deployment.json). Source SHA256:
`3bad820ef691813ccfa4c41fcd16d4361feeaa9fa7b272c74b7cb9aab9ca07f0`.

## Green Meter background and movement robustness - 2026-09-16

Bright court pixels could merge into the old brightness-based side-rail mask,
while neutral backgrounds could corrupt the pointed-head measurement. The
detector now combines ordinary rails with signed inward-facing contrast edges,
recovers supported stroke width, and prefers dark-supported head strokes.
Both head diagonals must join the observed common rail shoulder. This also
rejects a reproduced checker-pattern false head. The original head measurement
remains available for weak-contrast green-filled heads. Searches retain source
pixels and follow the observed meter locally; missing geometry cancels prediction.

All 100 tests pass (79 meter, 14 prediction, 7 backend). Added cases cover changing
court colors, true ribbon silhouettes, crossing lines, motion, full contact,
missing endpoints, patterned false heads, mixed-background ambiguity and CUDA
mask recovery. Nine saved gameplay positives retain exact geometry and four
negative scenes remain rejected on CPU and real CUDA. Synthetic bright-court
acquisition/tracking improved from 0/30 to 30/30 in the benchmark. These are
offline results; the user's newly failing court has not been recorded or verified.

On this RTX 3070/5800X PC, real-frame local tracking measured 1.19 ms median,
1.29 ms p95. Full-screen acquisition costs more: 12.24/13.27 ms with CUDA plus
CPU geometry, or 14.28/16.30 ms CPU. Contrast work stays on CPU; the existing
CUDA kernel is unchanged. Dense diagonal patterns can still cause safe misses.

The updated script is copied to build and dist with matching hashes and backups.
Apollo was not running; the update loads on the next Green Meter vision start.
The saved CV configuration checksum is unchanged. Evidence and reproduction:
`artifacts/meter-shape/` (test-results.json, benchmark-results.json,
benchmark-shape.py, deployment.json). Guide: [Green Meter](docs/green-meter.md).

## NetX network timing, suggestions first - 2026-09-12

The user requested a latency feature to inform auto-green timing and selected
measurement/suggestions rather than automatic timing changes. Tools → NetX
network timing opens a dockable panel with a configurable IPv4 ICMP destination,
median RTT, p95-minus-median variation, unanswered-probe rate and recent CSV
export. The Windows worker sends one bounded probe per second independently of
capture and Titan. Monitoring is initially off; Stop and closing the panel stop
it, and late replies after Stop are discarded.

The Green Meter context callback is read-only. User-marked known-good shot
timings are stored by destination, shot profile and capture/detector context.
Suggestions require at least two consistent points spanning 5 ms of RTT, use
interpolation only, and pause for unreliable/stale measurements. A suggested
change is limited to 25 ms and never edits Green Meter's timing or enables output.
These are experimental correlations with PC-to-destination probes, not measured
PS5 game latency or an implementation of Helios's undocumented mechanism.

Five suites pass: 44 network checks, 155 CV checks, 100 workspace checks, desktop
smoke and restart. Real probes returned 13 ms to 1.1.1.1 and 1–3 ms to the local
router. A 35-second desktop recording observed real changing RTTs and one
unanswered probe while Titan remained connected; Stop/restart also passed.
The final executable is deployed with the latency monitor running, the user's
Aim Engine selection/tuning preserved, and capture left stopped as it was.
No gameplay calibration has been invented or recorded.
Evidence: `artifacts/netx/`, `build/netx-tests.xml`.
Guide and measurement limits: [NetX network timing](docs/netx-network-timing.md).

## Live aim hold changes and USB completion handling - 2026-09-12

The user clarified a reproducible interruption: changing Hold to assist from
L2 to R2 unchecked Enable Titan aiming. The dropdown explicitly disarmed output.
It now preserves the checkbox, applies the new button to the existing Python
worker, invalidates older settings revisions and clears previous queued
correction. Release the new button once, then hold it to resume assistance.
Changing a hold while aiming is off leaves it off. Actual receiver loss, Stop
and application restart still require explicit enablement.

A separate native write audit found that timeout cancellation ignored the final
Windows completion result. A write completing during that race now counts as
success. Confirmed zero-byte deadline cancellations for single-report feedback
drop that update without closing controller monitoring; real driver errors,
short writes and uncertain multi-report writes remain faults. Connection-state
transitions are logged persistently, with Windows error codes for USB faults
and deadline/completion counters in Connection details.

Nine focused suites pass, including 40 injected overlapped-write checks and
152 CV-window checks. Deployed executable SHA-256:
`62E2A5C7C937B9167E068CE1B577882FBF40E34546C93FB156D4DA182C5B5D46`.
The real application was observed 234 times over two minutes, including four
L2/R2 changes. All samples retained Connected, enabled aiming, running vision
and populated memory slots; the Python worker PID stayed unchanged. L2 was
restored and the user's current model/tuning preserved. No USB timeout or
disconnect occurred during this recording, so it does not establish that every
previously reported random interruption came from the completion race.
Evidence: `artifacts/titan-disconnect/` and `build/titan-disconnect-tests.xml`.

## Automatic Titan memory-slot refresh - 2026-09-12

The reported aim-strength "disconnect" was the slot directory expiring after
60 seconds while the Titan remained connected. Apollo now renews the list after
45 seconds through the existing native HID owner and retains verified titles
and the active marker during the read. Missing/failed lists retry after five
seconds. Requests coalesce and wait for slot activation/import operations.
An in-flight read never extends the original metadata timestamp; actual expiry
and disconnect still clear unverifiable entries, and programming still requires
its independent fresh inspection. Aim tuning, capture and runtime slot selection
are unaffected by a directory read.

Four targeted suites pass: slot protocol/refresh scheduling, slot-window
lifecycle, live CV settings and the aim receiver. The application is deployed
with the user's model and tuning preserved. Evidence: `artifacts/slot-auto-refresh/`
and `build/slot-refresh-tests.xml`.
Live verification sampled the real application 145 times over 75 seconds with
six strength edits (89 to 88 and back). Every sample retained the connected
Titan, slot titles, enabled aiming and running vision. Strength finished at 89%.

## CUDA meter search and full-bar prediction - 2026-09-12

Green Meter now offers Auto, CPU and CUDA processing in its script settings.
The optional CuPy backend accelerates wide rail-mask searches on the RTX 3070;
small tracking regions and geometry/motion fitting stay on CPU. GPU buffers are
reused and warmed at vision startup. Auto reports a CPU fallback on CUDA failure;
explicit CUDA reports a fault. The installer pins and verifies optional wheels
without replacing the existing aim runtime or installing a global CUDA toolkit.

Full-bar mode predicts the inner-top contact at negative, zero and positive
offsets. It fits normalized progress over recent capture times, supports bounded
acceleration/deceleration, revises future countdowns and cancels inconsistent,
missing or stalled tracking. Timing remains adjustable for the next shot.
Physical Square gating, the existing APMG receiver and slot contents are unchanged.

Verification: six targeted test suites pass (including 70 detector/script tests,
14 predictor tests, six backend tests and 139 UI checks). Real CUDA masks match CPU
across 63 fixtures and all 8-bit BGR threshold combinations. Final replay of 13
saved sources matches observations, decisions, feedback and preview exactly.
Before the live-calibration predictor correction, full-script broad search had
a pooled median of 5.866 ms CPU / 3.290 ms CUDA;
steady tracking is 1.637 / 1.623 ms. These are offline processing measurements,
excluding capture, encoding, IPC, USB and console latency. Actual CuPy processing
followed by the existing Hero model's ONNX CUDA inference also passes in one process.

The built application and Python files are deployed. Live capture runs at 1080p60,
and the script log confirms CUDA search on the RTX 3070. Green Meter is selected
with auto-release enabled in slot 3 at the user's chosen 0 ms baseline. The user
reported late shots. A bounded real-shot trace confirms bar observations and
exposed quadratic fits overreacting to pixel rounding. Curvature now requires
more than one pixel of linear-fit error and at least half a pixel of RMS
improvement. Two recorded-trajectory regressions and a supported-deceleration
test pass. Offline replay removes nine false motion resets while retaining a
real reversal cancellation; it does not prove a change in actual Titan output
or game timing. The corrected script is deployed and temporary trace settings
are removed. Earlier offset calibration and green-shot accuracy remain open;
a learned bar locator is discussed but has not been trained or integrated.
Use 1080p for the meter's thin-outline geometry. No detector guarantees every shot.
Evidence: `artifacts/meter-cuda-v2/`, `build/meter-cuda-tests.xml`.
References: `docs/green-meter.md`, `docs/apollo-green-meter.md`,
`docs/gpu-meter-benchmark.md`.

## Stronger upper-range aim response - 2026-09-11

Assist strength above 50% now progressively increases proportional gain and
reduces smoothing. At 100%, gain is eight times the previous maximum with
smoothing bypassed; near-target proportional taper and immediate per-axis
stopping still apply. Strengths through 50% retain their prior behavior.
The settings window explains the response curve and smoothing interaction.
Receiver v1.03 already supports the bounded output, so no Titan slot rewrite
was required. Manual-stick priority and freshness/hold gates remain unchanged.

The tracking, receiver and live-settings suites passed, including 18 Python
algorithm tests. Source and deployed hashes match. Apollo was restarted with
the user's completed YOLO11n model, capture, vision, R2 activation and aiming
restored; strength remains 100%, confidence 52%, radius 233, aim point 21%,
deadzone 8, stopping distance 3 and saved smoothing 35 ms (bypassed at 100%).
Live status confirms direct Titan USB and active vision. In-game snap quality
and overshoot still need user assessment; software output is not a measured
camera response. Evidence: `artifacts/aim-snap/`, `build/aim-snap-tests.xml`.

## YOLO family and size choices - 2026-09-11

Dataset Studio now exposes separate Starting model and Model size selectors for
YOLOv5u, v8, v9, v10, 11 and 12: 31 named detection variants plus a custom .pt
choice. Missing base weights download only when training starts. The catalog is
packaged as `aim/models.json`. Existing v8/custom selections migrate correctly;
new settings persist by weight filename. Both selectors ignore mouse-wheel edits.

YOLOv10's NMS-free `[1,N,6]` output has an explicit runtime decoder. Existing
`yolov8` manifests retain the original `[1,4+C,N]` contract used by v5u/v8/v9/11/12.
The trainer validates detection heads before training and validates ONNX types
and shapes before publishing exports. Receipts retain architecture, output shape
and the hash of downloaded starting weights. No runtime environment upgrade is
required; the installed Ultralytics 8.3.221 does not offer YOLO26 in this catalog.

Verification: 78 Qt interface checks, export/catalog contract checks, and runtime
decoder tests passed. Real one-epoch RTX 3070 training/evaluation/export and Apollo
CUDA inference passed for YOLO11n, YOLOv10n, YOLO12n, YOLOv9t and YOLOv5nu on a
disposable eight-training/four-validation-image fixture. This verifies the added
families' smallest variants and both output formats, not gameplay accuracy or
memory/performance for every model size. Evidence: `artifacts/yolo-options/` and
`build/yolo-options-tests.xml`.

## Model improvement and dataset history - 2026-09-10

Dataset Studio's Train tab now supports Improve an existing model: choose a
checkpoint or the last completed run, inspect recorded data history, retain
original examples, add multiple ZIP/YAML/folder datasets, review their combination
and train a separate numbered version. Dataset rows show source names, counts
and classes, with image browsing and removal of additions. Selections persist.
Legacy runs show recovered receipts without claiming image hashes; external
checkpoints without matching receipts explicitly show unknown training history.

The local lineage worker preserves class meanings, normalizes known aliases,
deduplicates exact decoded images, rejects conflicting labels and excludes split
overlap (including earlier recorded model exposures). Combinations stage into new
folders and support cancellation. Training rechecks reviewed content and parent
identity, records image/label inventories and parent ancestry, and hashes exported
checkpoints. Original model files and datasets are preserved.

Verification: 61 Qt workflow checks and Python history/merge tests cover versions,
unknown/missing history, class reordering, duplicates, cross-generation leakage,
changed inputs, cancellation and persistence. A real one-epoch RTX 3070 refinement
of a disposable test checkpoint completed evaluation and ONNX export with
verified version-2 history; it is an integration check, not an accuracy result.
Evidence: `artifacts/model-data-ui/`, `build/model-data-tests.xml`.

## Training resource presets and Windows progress reliability - 2026-09-10

The Train tab now has a wheel-protected Training resources slider: Light
(batch 8 / workers 0), Balanced (16 / up to 2), and Fast (32 / up to 4). Existing
settings are preserved; manual changes display Custom. Presets affect the next
run and do not imply a GPU usage percentage. Live training reports measured
images/s and reserved CUDA memory along with actual batch size and loader workers.

The user's first BO2 run had stopped during epoch 2 because an atomic status-file
replacement raised WinError 5. TrainingPanel now reads with FILE_SHARE_DELETE;
the worker retries temporary PermissionError failures without aborting training.
A separate final-status.json preserves terminal outcomes even if status.json is
locked, and the UI prefers that record. The original first-epoch checkpoint and
run files are preserved.

Dataset Studio, training panel, import and runtime suites passed, including an
actual Windows handle without delete sharing. Real RTX 3070 runs on a disposable
256-train/64-validation BO2 sample completed training/evaluation/export at all
three presets. Second epoch times were 5.04 s Light, 2.33 s Balanced and 2.12 s
Fast; these compare epochs after startup, not total short-job wall time or model
accuracy. Evidence and logs: `artifacts/training-resources/`.

## Roboflow ZIP duplicate-entry fix - 2026-09-10

BO2.v7-bo2v1.4.yolov8.zip contains three byte-identical `data.yaml` members.
The importer now keeps one copy of identical files and repeated directories,
while rejecting conflicting contents or file/directory collisions with a named
path. Duplicate files are compared in cancellable chunks, not trusted by CRC.
All 12 importer tests passed, including this regression and conflict handling.
The fixed worker is deployed without restarting Apollo. The actual BO2 archive
imported successfully: 2,110 training, 264 validation and 263 test images; class
`enemy`; CUDA RTX 3070. The user's 80-epoch setting was preserved. Evidence:
`artifacts/training-zip-fix/`.

## Dataset Studio training interface - 2026-09-10

The new Train tab imports Roboflow YOLO detection ZIPs, folders or YAML files and
uses the existing local CUDA trainer. It validates split images and detection
labels, displays classes and counts, and lets users choose target classes,
model size/checkpoint, name, epochs, batch size and advanced settings. Training
still learns all classes. UI defaults are Nano / 100 epochs / batch 8 / 640 px,
with early stopping off. Model output names are now configurable for BO2 and
other games; older CLI scripts retain their default filenames.

Epoch/batch progress, elapsed time, training ETA, metrics and a bounded live log
are shown in Studio. Stop and close request cancellation; completed checkpoints
and earlier runs are kept. Errors cannot enable loading a stale model. Successful
runs export ONNX plus an Apollo manifest; Use model selects the detection script
and model without starting vision or enabling Titan output. GPU jobs block live
vision and other Studio jobs, while capture alone remains available. Export has
a Train exported dataset handoff. Separate training settings and recent job
status/logs persist across launches.

Validation: Dataset Studio, training UI subprocess, local importer, CV UI and
annotation backend suites passed. A disposable 16-training/8-validation image
sample completed one real RTX 3070 epoch, evaluation and ONNX export, and the
result loaded and inferred using Apollo's actual CUDA detector. This verifies
pipeline compatibility, not model accuracy. Evidence is in
`artifacts/training-interface/` and `build/training-interface-tests.xml`.
Usage and limitations: `docs/dataset-studio.md`.

## Adjustable SAM ignore rectangle - 2026-09-10

Auto-label's Adjust ignore area opens a dedicated mode in Review. The shaded
rectangle can move, resize from eight edge/corner handles, or be replaced by a
new drag. Arrow keys nudge it; Reset to top-right restores the original ninth.
Done or Escape returns to label review, with an unfinished drag cancelled on
Escape. Enemy-label edits and approval actions are disabled in region mode.

Completed adjustments persist as normalized image boundaries and travel in the
SAM request and receipts. Display and inference share whole-pixel rounding,
including at zoom/pan and mixed image resolutions. Custom region changes update
the prediction signature; the original default keeps its previous signature.
Source images, labels and approvals are not changed by adjusting the region.

Validation: 96 Dataset Studio checks passed at normal and 200% display scaling,
plus 15 annotation backend tests (`build/dataset-ignore-region-tests.xml`).
The updated desktop is deployed and the user has saved a custom rectangle.
Evidence: `artifacts/dataset-ignore-region/`; usage: `docs/dataset-studio.md`.

## SAM kill-feed exclusion and live speed - 2026-09-10

Auto-label now defaults to ignoring the top-right ninth of each image. SAM sees
a masked copy; proposed boxes overlapping the region are removed, with source
coordinates and source files preserved. Review displays the region as an overlay.
Changing the mask queues untouched pending suggestions for a backed-up rerun;
approved, edited and excluded annotations remain protected by the existing rules.

The Processing speed slider ranges from Background to Fastest and stays editable
during SAM annotation. Fastest removes the prior 750 ms minimum frame interval;
50 retains that interval and 0 uses 1500 ms. Live changes atomically update the
job request without changing inference options, image resolution or precision.
Speed is excluded from the prediction signature and never forces a rerun.

Validation: 77 Dataset Studio checks and 14 annotation backend tests passed
(`build/dataset-speed-tests.xml`). A real RTX 3070 comparison of six warm masked
frames took 4.50 s at the old pacing and 2.31 s at Fastest, excluding model load
and project writes. Live UI changes 100 -> 75 -> 100 were acknowledged within
the same real SAM job. Evidence: `artifacts/dataset-speed/`; usage details:
`docs/dataset-studio.md`.

The current pink-healthbar dataset was rerun with masking at Fastest: 339
untouched frames completed in 144 s, producing 289 proposed boxes. Five protected
review records were excluded from the job. All 344 source images and the project
index were unchanged. Verification accounts for the user's manual review actions
after completion; untouched regenerated records had no boxes overlapping the
excluded region. Per-frame backups and the completed run receipt remain in the
dataset's `runs/` directory.

## Dataset Studio workflow - 2026-09-10

Dataset Studio now separates Add videos, Auto-label, Review and Export into
four tabs. New/open/import actions name datasets and videos explicitly; creation
and export use name/location dialogs that reject existing folders. Sampling is
visible during import, confidence is shown as a percentage, and model/runtime
details are collapsible. Numeric values and selectors ignore wheel edits.
Review gives the image the full panel width by default, with a frame-list toggle,
selection-aware edit actions and separate approve/exclude decisions. Export
counts approved frames and disables itself when no frames are approved, including
immediately after editing the last approved frame. Match split controls fit long
recording names in a narrow dock.

Validation: 62 Dataset Studio checks, the CV window suite and annotation backend
suite passed (`build/dataset-ui-tests.xml`). All four tabs were inspected in the
running 1200px-wide Apollo window; capture and vision resumed at 1080p/60 FPS target.
Hashes verified 301 existing dataset files unchanged, and annotation settings were
preserved. Evidence: `artifacts/dataset-ui/`; workflow: `docs/dataset-studio.md`.

## Script controls open with vision - 2026-09-10

An explicit Start vision opens the selected script's modeless settings window:
aim or meter controls for the bundled profiles, Advanced JSON/logs for other
scripts. One window is reused, including when minimized. Closing it leaves
vision running; automatic capture-mode recovery does not reopen hidden settings.
Validation: `build/vision-settings-open-tests.xml` and `artifacts/vision-settings-open/`.

## Live capture mode selection - 2026-09-10

Resolution and FPS dropdowns remain enabled during capture. A change coalesces
for 300 ms, stops the worker, verifies the selected source identity and reopens
it with the newest mode. Running vision resumes after fresh capture returns;
Titan output is disarmed and requires explicit enablement. Stop capture and
closing cancel pending changes, and a missing source or capture fault prevents
an automatic reopen. The preview indicates when a mode is being applied.
Validation: `build/capture-live-mode-tests.xml` and `artifacts/capture-live-mode/`.

## Capture mode presets - 2026-09-10

Capture resolution now uses 1080p (1920x1080), 720p (1280x720) and 480p
(640x480) dropdown presets. Frame rate offers 15, 30, 60 and 120 FPS; preview
scheduling follows that request instead of a fixed 60 FPS cap. The menus retain
wheel protection; live selection is covered by the update above. Settings still persist as
width/height/fps. Direct Elgato checks returned frames at each preset resolution
and reported all four frame-rate modes at 720p; driver reports do not establish
unique frame delivery cadence. UI and worker tests passed, including preview
cadence bounds at each rate. Evidence: `artifacts/capture-presets/` and
`build/capture-presets-tests.xml`.

## Steady capture target display - 2026-09-10

The video footer shows the selected FPS target instead of a fluctuating measured
preview rate. Per-paint timestamp collection, history traversal and FPS calculation
were removed; unchanged footer text no longer triggers a label update. Capture
freshness, asynchronous decoding and script diagnostics continue independently.
This removes counter overhead without claiming a measured capture speedup.
Validation: `build/preview-target-tests.xml` and `artifacts/preview-target/`.

## Assist strength range - 2026-09-10

Assist strength now supports 0-100% across the settings window, live Python
configuration, native APAI router and Titan receiver. Aim Engine v1.03 compiled
to 1,007 bytes and was installed and reloaded in slot 2; other reported slot
fingerprints were unchanged. Manual stick priority and the 50 ms maximum lease
remain intact. The deployed UI exposes 100%, retained the user's current 35%,
and capture/vision resumed. Receiver, Python engine and live UI tests passed.
Evidence: `artifacts/aim-strength-100/` and `build/aim-strength-tests.xml`.

## Python settings usability - 2026-09-09

The compact Python dock opens one reusable modeless settings window. Common aim
controls have synchronized sliders and exact values, with advanced tuning folded
away and raw JSON/logs in an Advanced tab. Meter timing also has a slider. Wheel
input over numeric fields (including their text editors), sliders and closed
dropdowns scrolls the surrounding panel without changing values or settings
revisions. Aim edits coalesce for 60 ms; closing the settings window preserves
the worker and enabled output. Closing the Python dock or app still stops them.
Evidence: `artifacts/python-settings/` and `build/python-settings-tests.xml`.

## Full HD live preview - 2026-09-09

Live capture now retains up to 1920x1080 at JPEG quality 92, including the
bundled diagnostic and meter scripts. Transport bounds accommodate 1080p
images while preserving bounded drains, latest-frame queues and source ages.
JPEG decoding runs off the UI thread with replaceable pending input/output;
stop/restart invalidates old decodes. Display scaling uses physical pixels on
high-DPI screens. Imported Dataset
Studio frames continue to load at their native dimensions with Fit/100% zoom.
The Elgato 4K S check captured 1920x1080 at 59.91 result fps and 58.61 preview
updates/s; saved preview dimensions were verified independently. CV host,
worker, diagnostic, meter and UI tests passed, including the UI at 200% scaling.
After moving decoding off the UI thread, six live desktop samples over 30 seconds
reported 59.8-60.3 painted preview fps at 1920x1080 with capture still running.
Evidence: `artifacts/preview-1080/verification.json`.

## Dataset review and SAM recovery - 2026-09-09

Dataset Studio now distinguishes unprocessed frames from completed SAM results,
has an explicit Run SAM 3 button, non-destructive Previous/Next navigation,
elapsed inference time per frame and a running ETA. Skipped frames can be
reprocessed with backups while approved annotations stay protected. Job receipts
persist through interruption. Imported images support Fit, true 100% zoom and
middle-button panning without changing original dimensions or box coordinates.
The user's current clip decodes to 1920x1072. Its 150 frames and four manually
approved annotations survived the PC restart. Evidence: `artifacts/annotation-fix/`.
The recovered local CUDA run completed all 146 eligible frames (including the
138 previously skipped) in 140.5 seconds, proposing 188 boxes across 87 frames.
All four approved annotation files remained byte-identical. Proposals still need
review: SAM can miss players or select HUD/weapon regions. Completion evidence:
`artifacts/annotation-fix/completion.json`; both targeted test suites passed,
including a separate editor run at 200% display scaling.

## Dataset Studio - 2026-09-09

Added a dockable local recording-import, SAM 3 annotation and box-review panel.
The user's 1038lab/sam3 safetensors checkpoint is downloaded, hash checked,
strictly converted and running on the RTX 3070 in a separate Python 3.12 runtime.
The default short prompt is `red player`; every exported frame requires review.
Imports resume, edited/approved boxes are preserved, and full match groups share
one split. Export creates enemy-only YOLO data with provenance and duplicate checks.
The existing training importer accepts exports with independent Train/Validation
matches and no test set. Details and measured limitations: `docs/dataset-studio.md`.
Evidence: `artifacts/annotation/` and `build/annotation-tests.xml`.

## Manual aim priority - 2026-09-09

Receiver v1.02 fixes the inability to look away while holding L1. It preserves
physical right-stick input, adds a correction that fades between 8% and 40%
deflection, and yields both axes immediately when deliberate input opposes the
pull. At 40% it is entirely manual. A centered target no longer holds the physical
stick at zero. The APAI bounds, physical hold and lease expiry remain enforced.
Apollo requires v1.02 and labels enabled assistance correctly in the controller
panel. Receiver/algorithm tests passed; hardware installation and acceptance
evidence is recorded in `artifacts/aim-manual-priority/`.
Receiver v1.02 is installed and reloaded in slot 2; all other slot fingerprints
were preserved. With the user's latest R2 activation setting, the user confirmed:
"Yes, manual aim works now." See `live-acceptance.json` in that evidence directory.

## Combined-dataset refinement started - 2026-09-08

The user's `Overwatch.v7i.yolov8.zip` was combined with the original v2 export.
Names `Enemy`/`Friendly` and `enemy`/`friends` map explicitly to enemy=0, ally=1.
Three identical-pixel duplicates were removed. No cross-split source-name or
identical-pixel groups were found; adjacent video frames may remain correlated.
The merged dataset contains 10,985 train / 621 validation / 441 test images.
Four dataset-integrity tests passed, followed by validation of every real label.

`artifacts/aim-training-v2` is an active 100-epoch fine-tuning run on the RTX 3070,
initialized from v1's `training/weights/best.pt` (355/355 weight entries loaded).
Settings: batch 8, 640 pixels, stretch preprocessing, AdamW LR 0.0005, mosaic 0,
patience 0 (early stopping disabled). Best validation checkpoint is evaluated and
exported after training. The original model remains selected in Apollo.
The separate visible progress viewer can close without terminating training.
See `artifacts/aim-training-v2-launch.json`, `aim-training-v2-provenance.json`,
`aim-training-v2.stdout.log` and the run's `status.json` for current progress.
Improved live enemy/friendly classification is not established by starting training.

## Aim pull and receiver update - 2026-09-08

Receiver v1.01 is installed and running in slot 2. It drives the right stick
toward the selected visible target during the configured physical hold, replacing
the former additive correction. The Python controller compensates for stick
deadzone, stops each axis within a tunable pixel tolerance and cancels obsolete
smoothing when the target crosses the crosshair. Deadzone and Stop within tune
live. Strength zero sends neutral; release, target loss and the 50 ms watchdog
restore manual control. Connection details includes separate physical and Titan
output readings. Four targeted suites passed, including 13 Python cases.
Installation preserved all other slot fingerprints. Evidence: `artifacts/aim-lock/`.
Real-device telemetry recorded 364 tracking samples with near-neutral physical
stick and automatic output above 10%, plus passthrough after activation release.
The private-match pull quality and sensitivity calibration await user feedback.

## Aim setup corrections — 2026-09-08

The trained model loads in the deployed CUDA runtime. The Python dock now scrolls
instead of clipping controls at the current window size, and Enable Titan aiming
is immediately below the model picker. The Overwatch v2 manifest selects stretch
preprocessing to match its exported training images; detector boxes map back with
independent horizontal and vertical scales. Nine algorithm checks and the two
UI/workspace suites passed. Actual gameplay effectiveness remains under review.

## Double-click memory-slot activation — 2026-09-08

Double-clicking an installed memory-slot row now switches the Titan directly over
PROG USB. Single-click remains selection only; Active follows device runtime
metadata. The user confirmed slot 2 on both the physical display and Apollo.
Switching disarms Apollo feedback; capture continues. Five relevant suites passed.
The observed command and confirmation contract are documented in
`docs/titan-two-slot-activation.md`; evidence is under `artifacts/slot-activation`.

## Independent capture controls — 2026-09-08

Capture has explicit Start capture / Stop capture buttons and opens without a
script or model. Start vision / Stop vision operate inside that capture session;
stopping vision disables feedback and retains the feed. A missing aim model was
verified on the actual Elgato feed: the same worker continued at 1920×1080 and
approximately 60 preview fps. Six relevant suites passed, with host/UI suites
repeated after the final shutdown fix. Evidence: `artifacts/capture-controls`,
`build/capture-tests.xml`, `build/capture-final-tests.xml`.

## Aim engine implementation — 2026-09-08

Apollo now includes an optional local CUDA/ONNX aim profile with configurable
activation and aim point, live strength/radius/smoothing/confidence/lead controls,
target tracking and a separate APAI/GPC receiver. The receiver compiled to 768
bytes and, with the user's explicit choice, replaced Apollo Import Probe in slot 2.
The importer verified its title and unchanged other-slot fingerprints. Actual aim
output remains unverified. The RTX 3070 executed a convolution on CUDA,
confirmed by an ONNX Runtime trace. The full 22-suite run passed; seven relevant
suites passed again after the final UI/native changes, including live aim tuning.

**Training launched; not yet ready for Overwatch use:** the user's version 2 export
passed label and exact cross-split duplicate checks (4,158 train / 260 validation /
260 test images; `enemy` and `friends`, canonicalized to `ally`; CC BY 4.0).
The separate CUDA training environment passed an RTX 3070 computation check.
Run `artifacts/aim-training-v1` trains YOLOv8n at 640, batch 8, up to 60 epochs;
its `status.json` records progress. Trained weights, accuracy/latency measurements
and Titan output verification remain pending. Missing weights produce an error,
never simulated detections. See
[the aim engine reference](docs/apollo-aim-engine.md). Evidence is under
`artifacts/aim-engine`, `build/aim-engine-tests.xml` and
`build/aim-engine-final-tests.xml`.

Updated: **2026-09-08**. Apollo **0.4** provides a compact eight-panel workspace with a large central video display, following the visible Helios arrangement requested by the user. Panels move between sides, resize, and stack as tabs; geometry and dock arrangements persist. Real controller monitoring remains independent of Gtuner. Apollo's own Python 3.11+ API processes real video; the tested Python 3.12.10 environment processed the Elgato 4K S feed at 1080p and approximately 60 frames/s. Native GCV transport is now verified, and the optional Green Meter sender/receiver is implemented with output disabled by default. `Apollo Green Meter v1.00` is installed in slot 3; its active slot/title/version/author have been verified through native USB. Live USB input/output now verifies Square release during two physical holds; game timing calibration remains pending.

## Native memory-slot listing (2026-09-08)

- **Slot viewing no longer opens Gtuner.** Apollo issues the captured zero-payload `03` read through its existing HID worker. Connecting loads all nine entries; Refresh uses the same connection and can connect a disconnected Titan. Script titles, versions and author tooltips come from the directory; the active marker uses the existing passive runtime metadata. No slot-selection or programming command was added.
- Existing authorized captures supplied the wire evidence, so **no new Wireshark capture or Gtuner session was needed**. Two sanitized directory fixtures preserve the one-script and three-script cases. The [standalone protocol reference](docs/titan-two-slot-usb-reference.md) documents the exact request, fragmentation, record format, bounds and reproduction steps.
- Three direct hardware reads returned the current **Creative GPC**, **Apollo Import Probe** and **Apollo Green Meter** metadata in slots 1–3. They completed in **0.5435, 0.8358 and 0.5080 ms**, while native input continued at about **99.26 states/s**. The active script remained **Creative GPC in slot 1** before and after. These are native query measurements, excluding UI presentation. Evidence: `artifacts/native-slots/direct-first.json`.
- The deployed desktop passed automatic listing, Refresh, disconnect clearing, and reconnect-by-Refresh using public UI Automation. All three script titles matched the real-device receipt and no Gtuner/Helios process was present. Vision was stopped during this desktop check. Evidence: `artifacts/native-slots/desktop-verified.json` and `desktop-final.png`.
- **All 20 suites passed** with the native reader integrated (`build/native-slots-tests.xml`). Six relevant suites passed after the final occupied-slot veto and connection-readiness adjustments (`build/native-slots-final-tests.xml`), including **230 protocol checks** and **103 slot UI/lifecycle checks**. Truncation, malformed/unknown records, fragment order/length/deadline, interleaved input, disconnect, expiry presentation, native-only refresh, and separation from programming authorization are covered without hardware.
- Native absence means **No script**, not verified available storage. Unsupported secondary/translator forms fail the complete read. The snapshot expires after 60 seconds and clears on disconnect. Compilation/installation still use the existing Gtuner backend and its independently verified target fingerprints; native directory data cannot grant permission to write. The current script, capture configuration and Timing value are preserved.

## Compact workspace verification (2026-09-08)

- Inspected the installed Helios 1.3.0.1 window through normal desktop controls. Apollo independently implements the observed arrangement: Files/Controller on the far left, Python/Capture beside them, Video display in the center, Titan connection/Memory slots on the right, and Output below. The controller now uses two small stick plots, trigger bars, and compact numeric/button values. Reference screenshots remain local and are not product assets.
- The deployed maximized desktop has a **230 px** file/controller column, **300 px** Python/capture column, **1,105 px** central video area, and **270 px** Titan column. Output is approximately **150 px** tall. The actual desktop separators were resized, and all nine slot rows fit in the final arrangement. The slot panel scrolls at smaller heights.
- A real cold restart exposed a Qt dock-layout crash: the saved split tree was being restored while some docks were still absent, then replaced during panel installation. Restoration now runs only after every dock exists. The previously failing layout opens successfully; its Apollo-generated split tree is retained as `tests/fixtures/workspace-maximized.ini`. Reset also preserves maximized window geometry and saves after final sizing.
- **All 19 suites passed the initial layout build.** After the final restoration and sizing fixes, all **five affected suites pass**, including **92 workspace checks**, **40 CV window checks**, and **94 slot UI/lifecycle checks**. These cover the separated preview's resize/worker continuity, guarded closes, tabbing, migration and restart. The fixture's original physical-monitor geometry is not required to fit the smaller offscreen test display. Evidence: `build/compact-layout-tests.xml`; the initial full run remains in `build/test-results.xml`.
- The final deployed process restored all eight panels and the exact column widths without a crash. Vertical sizes adjusted by at most eight pixels during startup layout. The built and installed executable hashes match. Apollo is left connected directly to the Titan, with vision stopped and auto-release off. The selected Green Meter script, 1080p/60 capture settings, and the user's currently selected **+150 ms** Timing were preserved. No memory-slot programming or detector change was part of this layout work.
- Evidence: `artifacts/compact-layout/helios-reference.png`, `apollo-before.png`, `apollo-final.png`, `desktop-proportions.json`, `restart-verified.json`, and `findings.md`. Source/settings backups are in the same local evidence directory. The desktop verification used real native input; automated window tests used explicit fixtures without hardware.

## Green Meter and native feedback

- **Full-bar detector is deployed:** Apollo PID 22520 loaded source `d6ff43967a01...` into the existing direct-Titan session, with Auto-release **On** and Timing preserved at **-110 ms**. Source, build and deployed script bytes match. The five-second real UI check contained physical Square holds, five tracked-meter labels and 13 release-queued labels at roughly 60 script/preview fps, followed by idle. These independently sampled UI labels verify live tracking/intent, not Titan output or the game result. Receipts: `artifacts/green-meter/bar-top-deployed.json` and `bar-top-live-ready.jsonl` (summary: `bar-top-live-summary.json`). GPC/APMG v1 and active slot 3 are unchanged.
- **Outline CPU measurement:** one-thread detection-only replay measured 0.410-0.413 ms median tracking (0.45-0.48 ms p95) on three saved 1080p meter frames, compared with 1.03-1.39 ms in the prior thin-green path. Outline discovery took 4.31-4.74 ms; the busy no-meter frame took 5.56 ms. Capture, preview, IPC, USB and game timing are excluded. See `artifacts/green-meter/bar-top/outline-benchmark.json` and `detector-findings.md`. The measured top is 18-24 source pixels above the old green-entry target, so the previous offset is not a calibrated result for this target.
- **Full-bar target passes verification:** the default `bar_top` mode measures paired rails, the inner apex and the fill's V-notch bottom, independent of green. A one-source-pixel inward guard excludes the rasterized white border from the fill. Fractional gap history removes whole-bar resizing from speed; release timing still uses current pixel distance/speed plus live Timing. All **70 Green Meter tests** pass (`build/bar-top-tests.xml`), including no-green process/feedback, zero/positive contact, physical hold resets, meter loss, zoom and legacy replay compatibility. The final independent review passes **31/31** actual-image and explicitly edited/synthetic cases (`artifacts/green-meter/bar-top/independent_outline_review-final.json`). The two-minute diagnostic captured no qualifying held frames, so actual invisible-green and fully filled gameplay remain unverified; no arbitrary stall timer or missing-edge estimate was added.
- **Square-gated detection is implemented:** the native USB thread timestamps physical Square and counts observed presses before GUI/worker coalescing. Python skips all meter searches while Square is up or input is older than 75 ms, keeps the clean preview running, and resets tracking for every new hold. Active feedback must match the current press in the desktop and native USB queue. Live Timing and the installed APMG v1 receiver are unchanged. The user confirmed that the new annotated image illustrates distance/speed; their actual meter is still the straight bar.
- **Deployed hold-gate verification:** 809 UI observations over 90 seconds showed idle → search/tracking/release → idle during real physical holds, with vision and auto-release continuously enabled. Script FPS averaged about 59.9; the UI-reported script processing median was 1.6 ms idle and 2.4 ms during held samples. UI labels were sampled independently; they are not an atomic USB output trace. The user reported late shots at -78 ms, then closer to green after a live change to -110 ms, and identified missed small green caps. Evidence: `artifacts/green-meter/square-gate-live-summary.json` and `square-gate-calibration-110.json`.
- **Earlier thin-green experiment:** source-mask pooling and bounded 1-7-pixel caps improved small-cap detection and preserved all 17 saved-image observations. Its final legacy suite had 49 tests. The user reported continued misses when the captured green signal disappeared, leading to the new outline-based default. Historical deployment and timing evidence remain in `artifacts/green-meter/thin-tip-deployed.json` and `thin-cap-findings.md`; those detector benchmarks describe the earlier color-dependent path.
- Nominal `#16FF16`/`#FFFFFF` colors are covered with capture tolerance. Neither original crop contains exact matches for both nominal colors; strict equality would miss the observed meter. Existing color/shape thresholds were retained after narrower bounds and geometry vectorization failed to show an improvement. In offline replay of four saved 1080p frames, skipping detection reduced idle no-meter script cost by about 60% (6.58–6.70 ms to 2.54–2.69 ms, including preview), with zero idle detector calls and essentially unchanged held processing. Evidence: `artifacts/green-meter/color-detector-findings.md` and `square-gating-benchmark.md`; these exclude live capture/IPC/USB.
- **Live Timing is deployed:** changing the compact control keeps the Python worker, capture, feedback session and auto-release enabled; the latest value applies to the next acquired meter cycle. Actual Elgato validation preserved worker PID 23028 and about 59.9 script fps through two timing changes. The user's -78 ms value observed before validation was restored afterward. Evidence: `artifacts/green-meter/timing-tune/live-ui.json` and `restored-user-value.json`. Feedback now reaches the native route before preview JPEG decoding and scaling.
- The early predictor uses five recent observations and can advance a pending forecast as the fill accelerates; it never postpones an accepted target. Initial arming requires net travel strictly greater than max(4 pixels, 18% of cap width), rejecting stationary ±2-pixel jitter. At -90 ms, replay of six recorded shots changed the modeled advance from 65.4–73.7 ms to 81.0–89.6 ms with no missing/canceled releases. These are offline source-time results; noisy fill, capture latency and actual game calibration remain limitations. Evidence: `artifacts/green-meter/forecast-experiments.md` and `timing-tune/updated-replay.json`.
- The user-authorized Gtuner capture recorded **42 payloads and 42 receiver acknowledgements** across 14 boundary lengths. A separate direct Windows HID probe, with Gtuner closed, then verified **all 14 lengths**. Direct startup requires the observed read-only `0x01` device-information request before monitor `0xf0`; payloads use the verified `0x60` carrier with 60-byte fragments. Evidence: `artifacts/titan-gcv-native/verified-wire.json` and `direct-identity.json`. Earlier unsuccessful direct runs are retained as investigation evidence.
- The explicit occupied-slot replacement installed **Apollo Green Meter v1.00** into **slot 3**, replacing our original receive-only probe. Slot 1 and 2 fingerprints remained unchanged and the programmer exited. Evidence: `artifacts/green-meter/program.json`, its immutable before-install metadata receipt, and the preserved original `artifacts/titan-gcv/program.json`. This is reported-title verification, not bytecode/configuration backup or device readback.
- `scripts/cv/green_meter.py` now tracks the full upright bar outline and aligned white fill without requiring green, keeps the preview clean, and supports **-150 to +250 ms** timing adjustment. Negative offsets predict arrival at the measured inner top; positive offsets delay after contact. **Auto-release Square** starts off and requires the matching active receiver, fresh CV and a direct Titan connection. General Python feedback does not bypass the typed 24-byte APMG route.
- The paired GPC receiver only overrides a physically held Square to zero. It requires a valid session, increasing sequence, current shot and bounded heartbeat lease. Lost/expired feedback cancels a pending release; an already completed release remains latched until physical Square is let go, preventing an unintended new press. Host feedback has a 75 ms source-age ceiling and a one-item queue that is cleared on stop/disconnect; unsent expired messages are dropped.
- CPU is the selected detector backend. Offline composed tracking fixtures measured about **0.21 ms CPU versus 0.49 ms GPU** including transfers and detector work. Complete script plus preview measured about **1.87–1.90 ms mean** at the normal OpenCV thread setting. These are offline computation tests, not measured live shot latency. See [GPU benchmark evidence](docs/gpu-meter-benchmark.md).
- Live Python tracing recorded six shot cycles with rising fill and release requests at observed green contact. The separate real USB capture then verified two physical holds: Titan output Square became zero while physical input remained 100, for **185** and **152** subsequent monitor samples before the user let go. There were 3,596 valid APMG packets, no sequence regressions or lease gaps, and 6,000 paired input/output updates. Evidence: `artifacts/green-meter/live-feedback-analysis.json`. This establishes automatic release at Titan's reported output; game timing and the final console path remain distinct.
- **Still to calibrate:** earlier/later timing and standing/fading shot accuracy in the actual game. The user confirmed the game shoots while Square remains held, but reported late shots even at **-90 ms** with the original predictor. The controller panel displays physical input, so its held Square indicator is not proof of an unreleased output. The recorded USB tests used **+20 ms**. Capture-to-console latency and live cable-loss recovery have not been measured by these results.

## Capture processing optimization

- The worker now wakes processing when a new frame is published instead of polling every 2 ms. It still keeps only the latest frame, retains its read-only owning copy, and checks Stop again after waiting. The bundled diagnostic returns a smaller, clean preview; scripts still receive full-resolution capture. Brightness analysis and all diagnostic text overlays were removed at the user's request after the measurements below.
- Before overlay removal, sequential live Elgato 4K S measurements used actual 1920x1080 frames at approximately 59.94 results/s, discarded two seconds of warmup and recorded 600 baseline / 599 optimized results. Callback-plus-validation time improved from **2.58 ms mean / 3.25 ms p95** to **1.41 ms mean / 1.84 ms p95**. Driver-return-to-processing handoff, including the ownership copy, improved from **2.41 to 1.03 ms mean**. Driver return through event enqueueing improved from **6.91 to 3.54 ms mean**. These results compare the earlier annotated scripts. Evidence: `artifacts/cv-optimize/before-isolated.json` and `after-pipeline.json`.
- These profiler measurements exclude hardware transport, delivery to the desktop and painting. Output uses the actual bounded writer directed to a discard sink. The first baseline in `before-pipeline.json` overlapped another benchmark and is retained separately; the isolated comparison above is the reported result. Offline replay of one captured frame is additional computation evidence, not a live latency test: `artifacts/cv-optimize/diagnostic-alternatives.json`.
- The [CV API reference](docs/apollo-cv-api.md#measuring-processing-cost) documents metric boundaries and the bounded `tools/cv/profile_capture.py` tool for future scripts. Processing time depends on each script's work; this is not a guarantee that arbitrary inference finishes in 1.6 ms.
- Before overlay removal, the deployed desktop's separate 40-observation check averaged **1.30 ms Processing**, **59.53 preview fps** and **59.99 script fps**; Stop released its Python processes and explicit restart worked. Direct Titan input remained fresh at **98.53 states/s**. Evidence: `artifacts/cv-optimize/after-ui.json`, `stop-restart.json` and `native.json`. The script-processing figures from the full instrumented run above remain the primary before/after comparison.

## Docked workspace verification

- All four panels share one Apollo window. Actual desktop mouse dragging moved the CV/slots tab group from right to left, and dragging the separator enlarged CV while keeping Titan input visible. Evidence: `artifacts/dock-preview/drag-validated.json` and `artifacts/dock-live/resized.json`. The first drag observer selected an inactive, offscreen tab; that attempt is explicitly marked invalid in `drag.json` and is not movement evidence.
- A fresh deployed process restored the moved panels without `--show-cv`; capture remained stopped until Start was selected. Switching between CV and memory-slot tabs preserved the same Python processes and continued approximately 60 script results/s. Closing CV released the worker; reopening the panel did not auto-start capture, and explicit restart worked. Closing Apollo also removed its Python processes. Evidence: `artifacts/dock-live/restored.json`, `tab-switch.json`, `close.json`, `reopened.json` and `cleanup.json`.
- With the real Elgato 4K S feed in the docked CV panel, 40 observations over ten seconds measured **59.31 average preview fps** (57.7–60.3) and **59.95 script fps** at 1920x1080. The concurrent direct Titan reader received **97.55 states/s**. These are widget paint, script-result and USB input rates, respectively. Evidence: `artifacts/dock-live/samples.json`, `native.json` and `workspace.png`.
- The tested arrangement was saved to the normal application settings, with previous settings backed up under `artifacts/dock-live/default-settings-backup`. A final normal-settings launch restored the arrangement and was left open with direct Titan input and live CV running. Evidence: `artifacts/dock-live/default-restored.json`, `final-native.json` and `results.json`.

## Apollo CV and slot-import verification

- **60 fps preview update:** the original preview encoder was capped at 10 fps even while script processing reached 60 results/s. It now targets 60 fps with a high-resolution scheduler that tolerates capture jitter. Preview identity uses source sequences, and the UI reports distinct images painted separately from script FPS. On the actual Elgato feed, 40 observations over ten seconds measured **59.25 average preview fps** (53.8–60.5 across rolling windows) and **59.88 script fps**. Evidence: `artifacts/cv-preview-60/results.json` and `samples.json`. The deployed update passed all 11 suites, including 19 Python worker tests and preview sequence/expiry regressions. Apollo was left open with live preview running.
- The original CV diagnostic processed **673 actual 1920x1080 frames at 59.98 results/s** with Python 3.12.10, NumPy 2.3.5 and OpenCV 4.13.0. Maximum observed diagnostic processing time was 5.96 ms. Evidence: `artifacts/cv-live/first.json` and its real-frame preview. This is not a camera-to-console latency measurement.
- The actual desktop Start, Stop and Restart controls were exercised against the real feed. Stop cleared results and released the worker; restart returned to approximately 60 results/s. Closing Apollo left no owned Python processes. Evidence: `artifacts/cv-ui/running.json`, `stopped.json`, `restarted.json` and `running.png`.
- The final deployed `dist/Apollo/Apollo.exe` passed actual slot refresh, programmer exit, native reconnection and concurrent CV capture. Native input resumed at **98.42 Hz**; the bundled diagnostic processed the real feed at **59.9 results/s** on Python 3.12.10. CV Stop removed both venv/base Python processes; only Apollo remained, connected directly. The simplified slot window shows all nine rows with compiler details collapsed. Evidence: `artifacts/apollo-03-deployed/results.json`, `native.json`, `cv.json`, `slots.json` and screenshots. The first observation script missed the trailing period in the running label; the corrected observer resumed the same already-running worker and completed the checks.
- CV results and previews have independent 250 ms expiry. Capture and sender queues retain only the newest item. Host framing, stale data, crashes, worker lifetime, descendant cleanup and Python API boundaries have automated tests. Selected local scripts retain normal user permissions; process isolation is not a security sandbox.
- Gtuner's offline Build Bytecode and native Save Bytecode dialog were automated without user interaction. An actual **ProgramSlot 3** run installed `Apollo GCV Probe v1.00` and verified that slots 1 and 2 retained their prior fingerprints. Gtuner exited afterward. Evidence: `artifacts/titan-gcv/program.json`. The probe only reads feedback and prints diagnostics; no slot activation or controller-output action was invoked by the importer.
- Installation evidence is the reported script title and unchanged other-slot metadata, not device bytecode readback. Identical compiler inputs yielded different raw artifact hashes; the importer retains reviewed artifacts and records later builds separately while pinning source, dependencies, compiler and settings.
- The actual table-row drop event and Prepare → Compile → fresh Inspect → Program sequence passed **91 fixture-only UI checks**, including failures and occupied targets. This is separate from the real programmer result. Source/import preflight tests do not launch Gtuner or touch the Titan.
- The user confirmed installing their own `Apollo Import Probe` into slot 2 manually; that slot remains preserved. Slots 1–3 are occupied, now including `Apollo Green Meter v1.00` in slot 3 after the explicit replacement above. Slots 4–9 were unavailable on the tested device. The replacement archive contains metadata; restorable bytecode/configuration backups are not implemented.

Use **Tools > Computer Vision** and **Tools > Titan memory slots**. The [CV API](docs/apollo-cv-api.md), [Green Meter guide](docs/green-meter.md) and [GPC import reference](tools/gtuner/README-import.md) describe authoring, dependencies, lifecycle and limitations. Feedback remains local unless the explicit Green Meter route is enabled.

## Native protocol evidence

The user explicitly instructed USB traffic capture with Wireshark/USBPcap and controlled Cross/right-stick movements. This superseded the earlier restriction on inspecting protocol traffic for the Titan investigation. The later GPC-import request separately authorized the deliberate slot workflow above. Private binary inspection, firmware/authentication changes and arbitrary controller output are not part of the input-monitor investigation.

**Installed:** Wireshark **4.6.8** and USBPcap **1.5.4.0**, from official distribution links. Both installer signatures and the installed driver signature are valid; Wireshark's installer SHA-256 matches its official release feed. After the user's restart, the USBPcap driver is **Running** and exposes two capture interfaces. Original setup evidence: `artifacts/titan-usb-setup/setup-results.json`; post-restart captures and evidence are under `artifacts/titan-usb/`.

Post-restart Windows hub metadata identified Titan Two `2508:0032` at port 8, device address **2** on **USBPcap1**. A device-restricted capture recorded Gtuner startup, user-operated Cross/stick samples and normal Gtuner close. It contains 21,183 input updates at **100.0036 Hz**. This selection was session-specific; recheck it before another capture. No all-device/new-device capture or synthesized descriptor injection was used.

The original bounded PCAP analyzer has **44 parser-fixture tests**. The native input decoder uses observed 64-byte report framing, 172-byte input messages and signed big-endian fixed-point values. Its input fixtures and malformed/order/drop/expiry cases remain separate from the new GCV carrier and application-message tests. [Native protocol evidence and limits](docs/titan-native-protocol.md), [GCV reference](docs/titan-two-gcv-usb-reference.md) and [capture workflow](docs/titan-usb-capture.md) document reproduction.

## Implemented

- One Qt desktop with eight movable panels and a compact controller monitor. Schema 4 persists panel positions, split sizes, tab groups, visibility and window geometry; schemas 2 and 3 retain geometry and adopt the new default arrangement. Files supports Python selection and source-file drags into the existing GPC importer.
- No simulation runtime linked into Apollo and no generated input fallback. Missing, invalid, stale or disconnected input shows dashes.
- Default native HID connection with exclusive ownership, cancellable reads, bounded monitor commands, a latest-state snapshot and 250 ms freshness expiry. GUI updates at approximately 60 Hz; USB input is read independently on a worker thread. Gtuner, Python and capture tools are unnecessary for this path.
- Optional native Green Meter output through validated APMG messages, a single latest feedback queue, source-age expiry and the matching Square-only GPC receiver. Feedback uses the same exclusive HID thread as monitoring; stop wakes pending reads and outstanding I/O is cancelled/drained before its buffers are destroyed.
- Documented Gtuner `get_actual` and `get_val` readers, original Python adapter, bounded local named pipe and C++ receiver. This helper fallback remains read-only.
- Same-user pipe permissions, expected Gpython process identity, bounded framing, strict normalized values, increasing sequence checks and timestamp expiry. A separate public Gtuner status heartbeat guards against getters retaining cached values after disconnect.
- Dedicated helper launcher with isolated compatibility dependencies, Null Video Input and no GPC feedback. Its Windows job terminates owned Gtuner/Gpython descendants when the supervisor exits. A preexisting dedicated host is refused rather than adopted with an unknown session.
- Hash-checked setup script for official Gtuner, CPython 3.8.10, NumPy 1.19.5 and OpenCV Python 4.2.0.34. No vendor DLL is loaded into Apollo and no vendor binary is committed or included in `dist/Apollo`.

## Verification

The current C++20/Qt 6.10.3 Windows x64 build passed **all 19 CTest suites** after physical-Square gating and per-frame controller identity were integrated. There are **42 Python worker tests**, **41 Green Meter tests**, and a new native physical-input tracker suite covering observed release/repress, stale recovery, reconnect, expiry and timestamp boundaries. Host/window checks cover controller coalescing, independent settings/input counters, old-press and pre-press rejection, plus the existing live Timing and output continuity behavior without capture/Titan access. The capture optimization also includes a diagnostic-image suite and worker synchronization/shutdown tests. The current 0.4 workspace suite has **92 checks** for docking, tabs, guarded closes, reset, saved layout restoration, schema migration and normalization of saved floating panels. Current full-build evidence is recorded in `build/test-results.xml`; desktop evidence remains under `build/smoke`. Pipe receiver tests contain **214 checks**. The replacement importer separately passed all **16** hardware-free boundary tests. Automated fixtures and real-hardware results are reported separately.

Real-device evidence is separate from those tests:

| Run | Observation | Evidence |
|---|---|---|
| First standalone native connection | Gtuner/Python closed; **979** valid controller states at **98.410 Hz**; clean disconnect | `artifacts/titan-usb/native-first.json` |
| Deployed native desktop | **949** valid states at **98.015 Hz**, approximately **62.14** displayed updates/s, fresh data, no helper, no physical output | `artifacts/titan-native-desktop/results.json` |
| Final deployed build | **956** valid states at **98.749 Hz**, approximately **62.24** displayed updates/s; fresh direct HID input, no helper; second native client correctly rejected as busy | `artifacts/titan-native-final/results.json`, `exclusive-ownership.json` |
| User control check | User confirmed "looks correct" after requested face-button, stick and trigger checks in direct mode; UI observation separately recorded changing physical left-stick values | `artifacts/titan-native-desktop/controls.jsonl`, `user-controls-confirmed.txt` |
| Native physical cable recovery | Actual PROG unplug cleared all six axes and live-data status; reconnect restored live hardware readings | `artifacts/titan-native-desktop/recovery-results.json`, `recovery.jsonl` |
| First Apollo connection | Titan USB present, verified helper, fresh controller data, 85 observed updates and non-neutral real input within the startup report window | `artifacts/titan-live/results.json` |
| Measured connection | 88 observed updates; **12.0628 observed monitor updates/s** after the first accepted sample; live data and USB present | `artifacts/titan-final/results.json` and `apollo-hardware.png` |
| Separate settings-directory retry | 87 observed updates, **11.6747 observed monitor updates/s**, valid live data | `artifacts/titan-retry/results.json` |
| Supervisor cleanup | Graceful stop and forced supervisor termination both removed owned Gtuner and Gpython; subsequent actual Apollo close also left no helper process | Local process checks and `docs/titan-host-research.md` |
| Fresh helper installation | Pinned downloads, extraction/layout and compatibility imports passed in a separate ignored setup directory | `tools/setup-gtuner.ps1`; local setup-check artifacts |
| Apollo process isolation | 84 loaded modules; zero from the reference installation or Gtuner/Python. Qt Core/Gui/Widgets/Network came from Apollo's bundle | `artifacts/titan-retry/modules.json` |
| Complete real-device UI lifecycle | **Passed:** Connect, actual numeric axes, Disconnect with six dashes and no live data, owned helper exit, Reconnect with changing physical stick readings, application close and helper cleanup | `artifacts/titan-lifecycle-complete/lifecycle-results.json` |

The final real-device lifecycle check passed without forced application termination or controller writes. Earlier failed runs are retained: startup required explicit activation of Gtuner's Computer Vision tab, and the accessibility test initially read axis labels instead of values. The launcher now activates that panel; axis accessible names include their actual displayed values, and the test uses scoped, paced queries. It allows the documented connection-start timeout instead of requiring every host startup to finish before the ten-second diagnostic snapshot.

During native development one layout-restart check transiently failed; the focused rerun and final full seven-suite run passed. The restart report now includes restored geometry dimensions and connection/data flags to make recurrence diagnosable. The native hardware, decoding and recovery checks passed separately.

## Latency and integration limits

The native monitor receives approximately **98 Hz**, compared with roughly **5–13 displayed updates/s** through the earlier GCV helper. USB capture measured the Titan's monitor stream near **100 Hz** (10 ms between updates). These are update rates at different stages, not end-to-end latency measurements, controller/console polling rates, guarantees that every short press is captured, or a 1000 Hz native processing claim.

The native contract comes from the user's authorized traffic capture and independent real-device validation, rather than a released Titan Two SDK. The tested firmware is **1.12.3.1**; compatibility with other firmware revisions is not established. No private vendor binary or Helios implementation was inspected. The older public-API research is retained in [the helper integration guide](docs/titan-integration.md).

Apollo's optional output is the Green Meter receiver's release of a physically held Square; it does not generate presses or change other controller values. Firmware, Titan configuration, console authentication and wiring remain unchanged. The separate importer writes selected empty slots or explicitly reviewed replacements through Gtuner. The native carrier is verified, but a live camera-to-console shot round trip has not yet been measured. The user's existing reference bridge was left unchanged. Untrusted plugin containment, ACL, graph/profile editing and installer distribution remain incomplete.

The helper relies on public GUI controls in the tested Gtuner release and legacy Python compatibility packages; it is not sandboxed. The host-status allowance is 1250 ms and the adapter packet allowance is 250 ms; neither is a complete device-side disconnect/watchdog guarantee. Device metadata enumeration is asynchronous, but an outstanding Windows query can still delay application shutdown. Normal Disconnect permits a bounded supervisor stop wait before forced cleanup.

## Run and next task

Local executable: `dist/Apollo/Apollo.exe`. Select **Connect Titan** to monitor the attached Titan. Reopening starts disconnected. Setup/build and the optional real-hardware lifecycle script are documented in [README.md](README.md).

Native input monitoring, modern Apollo CV, verified native GCV delivery and the paired Green Meter script are implemented. Slot 3 now reports the new receiver. Native USB also confirms that receiver is active. The next step is to calibrate actual game timing and validate failure recovery on the user's console path; live USB already verifies Square release during physical holds. Keep the successful diagnostic carrier proof separate from that gameplay evidence. The [Green Meter guide](docs/green-meter.md), [receiver contract](docs/apollo-green-meter.md) and [ROADMAP.md](ROADMAP.md) record the remaining integration work.
