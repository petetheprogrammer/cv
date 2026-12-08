# Minecraft auto-fishing

Minecraft auto-fishing is a legacy custom-script workflow. The **Roblox** tile
in **Scripts** opens the independent
[Auto X Clicker](workspace-and-resources.md#roblox-auto-x-clicker).

Apollo uses a CUDA ONNX detector to find the bobber, tracks the downward
displacement of its bounding box, and uses a separate Titan Two receiver to
send short **L2** presses, the user's PS5 cast/reel binding.

## Start and stop

1. Select a Titan slot running **Apollo Universal v1.00** or the earlier
   **Apollo Fishing v1.00** receiver.
2. Choose the existing `scripts/cv/minecraft_fishing.py` file through
   **Scripts → Custom script...**, then choose **Start capture**. If Apollo
   already has fishing selected, you can start capture directly.
3. In script settings, choose `minecraft-bobber-v2/minecraft-bobber.json`, then
   **Start vision**. The earlier two-class model remains supported.
4. Equip a rod, face open water and enable **Auto-fishing**. If no bobber is
   detected for **four seconds**, Apollo sends one recovery L2 press and starts
   a new four-second interval. A visible bobber is tracked while waiting for a
   downward dip. No starting-state setting is needed.
5. Disable **Auto-fishing** to cancel immediately. Physical L2 also stops
   automation. Stopping vision/capture, switching slots or losing the connection
   disarms it. Reconnecting does not turn it back on.

If Auto-fishing is unavailable, check **Connection details → Active script**.
Titan can keep running the previous script after its active slot is overwritten.
Double-click the slot to reload its receiver. The installer also activates the
receiver after a verified active-slot replacement. The runtime should report
**Apollo Universal v1.00** or **Apollo Fishing v1.00** before enabling fishing.

Defaults: confidence **40%**, bite drop **12 pixels at 1080p**, recast delay
**1,000 ms**. All change live. Bite drop scales with capture height (12 at
1080p is 8 at 720p). Increase it to ignore small bobs, decrease it to catch
smaller dips. Changing it moves the trigger line live, retains the resting-height
guide, and starts fresh bite confirmation without disarming fishing.
The preview shows detections, state and **reel attempts**, not confirmed catches.
Detection reads only the **top two-thirds** of each frame (top 720 rows at
1080p, 480 at 720p, 320 at 480p). The bottom third never enters the detector.
The full picture stays visible, with a horizontal guide at the detection boundary.
Keep the bobber above that guide, including its downward dip. Bobbers outside
this region count as missing for the four-second recovery timer.
Detection confidence can be adjusted live from **1% to 95%**; lower values can
pick up faint bobbers but also more false detections. Your saved value is retained.
Model selection requires stopped vision. Hovering and scrolling does not change
numeric settings accidentally.

The new model uses a single `bobber` class; legacy `on_water` and `under_water`
boxes are also supported. Class changes alone never trigger a reel. Apollo
waits at least 500 ms after an automatic cast for the bobber to land, then learns
its resting center height from at least 200 ms of stable observations. A median
cluster tolerates isolated box jitter without accepting an ongoing vertical trend.
It then requires downward displacement of
at least **Bite drop** in two consecutive detections separated by at least
15 ms. Missing boxes and upward movement cannot trigger a reel. A gap over
750 ms relearns the reference. During shorter detection gaps, the reference guide
remains visible in gray with **Reacquiring bobber**; it is not a current drop
measurement. Missing frames never count toward the two-detection bite check.
The tracker rejects abrupt position/size changes while retaining the last valid
reference. A persistent different position is acquired only after the old track
expires and the new observations settle. Large upward jumps cannot inherit an
old baseline and leave a stuck negative drop.
The preview marks the resting height and trigger line, with measured drop in
pixels. Keep the view steady: camera movement can also move a model's box.

The current model sometimes labels the held rod as a bobber. Boxes wider than
6% of capture width or taller than 10% of capture height are excluded before
tracking, drawing and recovery decisions. These bounds reject the large held-rod
boxes observed in a live trace; they are a geometry filter, not a new classifier.
The normal bobber must fit within those bounds. Rejected boxes cannot anchor the
guide or keep postponing recovery. The **top two-thirds** region remains in effect.

Each detected downward dip sends one reel and schedules a
separate L2 cast after the configured recast delay, even if an old bobber box
lingers during the retrieval animation. Stopping/disabling cancels that cast.
Four seconds of fresh frames without a bobber triggers one recovery L2. Any
bobber in the detection region resets the missing timer, including detections near its edges.
After a recovery press, another press requires a new complete four-second
interval with no detection. This applies on startup and after tracking loss.
A scheduled recast after a detected bite has priority, so recovery cannot add
an extra press to the same reel/recast sequence. The user's selected recast
delay controls the cast after a bite; recovery is always four seconds.
Only fresh detection results count. A result older than 75 ms is rejected and
pending L2 output is cancelled, but a brief delay no longer unchecks Auto-fishing.
Apollo requests a new neutral session when needed, at most four times per second,
and rejects old-revision frames. A processing gap over 150 ms clears the old
bobber baseline, pending recast and missing timer. Fresh frames reestablish neutral
for 200 ms and reacquire the bobber; stale time never counts toward recovery casts.
A fresh four-second missing interval is required after that interruption.
Longer capture outages that trip the host's 250 ms freshness limit, actual Titan
loss, manual L2, or stopping/changing the script still disarm and require explicit
re-enabling. Recovery never overrides an intentional stop. Stop/recovery reasons
remain visible in script settings and are written to Apollo's session log.
Recovery is based
on the absence of model detections: it cannot distinguish an uncast rod from
a submerged or missed bobber. L2 may therefore cast or reel. If the model
keeps missing the bobber, the requested recovery repeats every four seconds.

This version assumes a stationary view, usable rod and open water. It does not
navigate, recognize inventory/menus, repair rods or verify catches. Enable only
with the rod selected and the game view open.

## Current bobber model - 2026-09-22

Source: user-downloaded `Minecraft.v1i.yolov8-obb.zip`. All 182 images are
512x512; 179 annotated bobber boxes and three negative images. Converted OBB
corners into axis-aligned boxes in a separate dataset. No duplicate decoded
images were found. Timestamp-minute groups stay together: 116 training,
35 validation, 31 test. These groups can still share scenery/session; this
split is not an independent PS5 gameplay evaluation.

Trained YOLO11n from the general pretrained checkpoint on RTX 3070 CUDA, 640px,
batch 16, two workers, AdamW 0.001, no mosaic, restrained color augmentation.
Maximum 100 epochs; early stopping after 60, best checkpoint from epoch 40.
Held-out test precision 0.909, recall 0.963, mAP50 0.947, mAP50-95 0.484.

Model folder: `C:/Users/Peter/Desktop/models/minecraft-bobber-v2/`.
Apollo selects `minecraft-bobber.json`; ONNX weights are `minecraft-bobber.onnx`;
the reusable PyTorch checkpoint is `training/weights/best.pt`. Runtime resize
uses letterboxing. The old model is preserved in `minecraft-fishing-v1/`.

The exported callback was checked on real held-out images and recorded PS5
frames, with all controller output neutral. CUDA was confirmed; median callback
time was 11.46 ms. Boxes appeared in 10 of 22 unlabelled PS5 frames; this count
does not establish accuracy or a successful fishing cycle. See
`artifacts/minecraft-bobber-v2/` for preparation, training and runtime evidence.

## Earlier model and evidence - 2026-09-22

Source: user-downloaded `Minecraft fishing.v8-70_20_10.yolov8-obb.zip`,
[Roboflow Minecraft fishing v8](https://universe.roboflow.com/u/minecraft-fishing-cdeb5).
257 PC screenshots. Rotated boxes were converted to axis-aligned boxes; the
inconsistently labeled rod class was excluded. The original ZIP is unchanged.
Source hashes, preparation and split audit are in `artifacts/minecraft-fishing/`.

Known recording IDs stay within one split: 176 train / 50 validation / 31 test.
Validation has only two underwater boxes; shared scenery also limits independence.
These small image sets cannot establish PS5 bite-detection reliability.

YOLO11n pretrained base, 640px, batch 16, RTX 3070 CUDA, two loader workers,
AdamW 0.001. Maximum 100 epochs, early stopping at 50, best checkpoint selected
by validation. Test mAP50 0.995, mAP50–95 0.550.

The exported model's Apollo callback processed 31 test images resized to 1080p
at median 8.27 ms, maximum 10.52 ms. This offline measurement excludes console
and capture latency. All test outputs were neutral. Neural inference uses CUDA;
capture, preprocessing, state logic and drawing still use CPU.

Model: `C:/Users/Peter/Desktop/models/minecraft-fishing-v1/minecraft-fishing.json`.
Checkpoint: `training/weights/best.pt` in the same folder.

## APFI v1 USB feedback contract

Fixed **28 bytes**, multibyte fields big-endian:

| Offset | Type | Meaning |
|---|---|---|
| 0 | uint32 | `0x41504649` (`APFI`) |
| 4 | uint8 | Version 1 |
| 5 | uint8 | 0 neutral, 1 heartbeat, 3 heartbeat + pulse |
| 6 | uint16 | Length 28 |
| 8 | uint32 | Nonzero random session |
| 12 | uint32 | Nonzero increasing packet sequence |
| 16 | uint16 | Increasing pulse action ID; otherwise zero |
| 18 | uint16 | Pulse duration 40–150 ms; otherwise zero (profile uses 80) |
| 20 | uint16 | Lease 1–150 ms |
| 22 | uint32 | Nonzero UI enable revision |
| 26 | uint16 | Sum of bytes 0–25 |

Native routing requires the fishing profile, explicit enabled toggle, matching
revision, a frame captured after enabling, direct USB, and a supported receiver
authored by `Apollo` in the currently active slot. The bridge checks receiver
identity again immediately before writing. Source age must be under 75 ms and
is deducted from the lease. Old-generation frames cannot arm a new toggle.

A neutral handshake must precede pulses. Invalid packets, replay, lease expiry
or physical L2 cancel and disarm the receiver; a new neutral handshake is then
required. Repeated action IDs never restart a pulse. Heartbeats refresh only
the lease, never pulse duration. Only synthetic L2 is written while the bounded
timer is active; other physical controls pass through normally. Disabling
clears pending feedback and sends fresh neutral. If transport is lost, the
bounded device timer/lease ends pending input without the PC.

Tests compile the actual GPC receiver header with a mocked GCV reader, exercise
native packet routing, UI disarm behavior and Python state transitions.
Installation receipts verify reported slot metadata, not binary readback.

## Restore Green Meter

Original sources remain at `gpc/apollo_green_meter.gpc` and
`scripts/cv/green_meter.py`. A separate backup includes source, receiver header,
Python helpers, model and settings: `backups/green-meter-20260922-003310/`.

Stop fishing; drop Green Meter's GPC into slot 3 with Apollo's normal import
flow; double-click the installed slot; choose `green_meter.py`; start vision
and enable Auto-release Square. The saved model, backend and timing remain in
Apollo. Keep the GPC beside its `include` folder when importing. The backed-up
INI is a reference; restoring it wholesale also overwrites unrelated settings.
