# Dataset Studio

Availability: currently withheld from normal/customer builds. The instructions
below apply only to explicitly enabled private Debug builds. See
[internal tool availability](workspace-and-resources.md#internal-tools-withheld-for-now).
Existing datasets, models and studio settings are preserved.

Dataset Studio prepares **enemy-only YOLO detection data** from local gameplay
recordings and trains detection models from existing YOLO datasets, including
BO2 or Overwatch exports from Roboflow. Open **View > Dataset Studio** in Apollo. The panel can move or share
tabs with the other panels in the same window.

## Workflow

The studio has seven tabs: **Add videos**, **Auto-label**, **Review**, **Export**, **Train**, **Models and history**, and **Pitch batches**.
You can switch between them at any time. An existing dataset with SAM results
opens in Review; new imports open in Auto-label.

**Pitch batches** records MLB pitches from live capture, uses the game strike-zone
rectangle to find pitch boundaries, and provides annotated replay review with
flagged gaps. **Train batch** combines approved pitches with a selected ball
model's retained data and starts a new version. See [the pitch-batch guide](pitch-batches.md)
for calibration, review, storage and recovery details.

**Train exported dataset** starts a separate recipe using only that export. It
clears the previous recipe before checking the files, so a failed import cannot
leave an older dataset ready to train. Training requires nonempty training and
validation sets. For a new recording, assign a separately reviewed clip to
Validation before exporting; avoid randomly dividing adjacent video frames.
To deliberately combine data with an older model, use **Improve model** instead.

Apollo does not scan the last annotation dataset during application startup.
Choose **Continue last dataset** in the annotation tabs to reopen it at the saved
review position, or use **Open dataset...** for another folder. Saved annotations,
review filters and training/model history remain on disk when a dataset is not open.

**Models and history** lists local models and saved training runs. Select a model
to see the data used in that run, source dataset names and versions, classes,
training/validation/test counts, starting weights, inherited model history,
training settings, requested and completed epochs, and recorded evaluation
results. Completed epochs come from saved results rather than the configured
epoch limit. Older or incomplete records are labeled explicitly; the model
weights themselves do not reveal their training images.

When a run contains a validated `comparison-30k.json` report, history also shows
both models on the same held-out images at the same confidence threshold:
enemies found and teammates falsely targeted. This compares raw detector
outputs before Apollo's color filtering and tracking. A generic `Hero` baseline
is identified explicitly because it does not classify teams. Small tests from
one dataset are not evidence of better performance across every map or match.

Use **Improve model** to prepare a new version from that checkpoint. **Use in
Aim Engine** selects the export for Aim Engine. **Use in MLB Vision** selects
Auto Swing and requires a `ball` or `baseball` class. When vision is running,
these buttons unload the old detector and load the selected model while keeping
capture open. When vision is stopped, they save the selection without starting
it. Titan output is disabled during a model change; enable aiming or Auto Swing
again after loading. MLB timing and calibration boxes are preserved.
After a capture or worker error, a valid model selection clears the failed
session and equips the model without restarting capture. Invalid model files
leave the existing error and selection intact.
**Open folder** opens the saved run, and **Refresh** picks
up newly completed training. Model changes are disabled while Studio is working.
The library checks bounded local model folders and remembered paths; it does
not scan arbitrary drives, upload data, load checkpoints, or reverify every
image hash merely to display history.

Inside **Train**, **Data** contains the datasets and target classes, **Training
setup** contains the model/settings, and **Progress and result** contains the
active job, saved results and detailed log. A persistent recipe summary shows
what the next run will use. A combined dataset bundle lists its source
components separately without counting their images twice. **New model** uses
only the selected datasets; **Improve** includes the parent checkpoint and its
retained data. **Preserve team colors** disables hue/channel changes during
augmentation and is useful when red/blue are meaningful class cues.

1. Choose **New dataset...**, enter a **Dataset name** and **Save in** location,
   then choose **Create dataset**. To continue previous work, use **Open dataset...**
   and select the folder containing `project.json`.
2. In **Add videos**, choose the sampling interval with **Save one frame every**
   (0.01-60 seconds; default: 2 seconds), then **Add videos...** or drop recordings
   onto the panel. **Every frame (use video FPS)** keeps every original frame:
   a 120 FPS video has frames about 0.00833 seconds apart, while a 0.01-second
   interval samples 100 frames per second. The source video's FPS controls how
   many frames are available; changing live capture FPS cannot add frames to an
   existing recording. Faster sampling never duplicates source frames. There is
   a 200,000-frame limit per video; split longer clips or use a larger interval.
   Import clips from one match together. Give the match a name, or select the
   same name when adding more clips from that game. Changing the interval only
   affects future imports. Reimport an interrupted video with the same match
   name and sampling mode/interval to resume extraction. Every-frame imports
   decode consecutive frames without repeatedly seeking through the video.
   Import progress stays **above the tabs**: checking the video shows file-read
   progress, then loading frames shows percentage, saved/total frames, frames per
   second, and estimated time remaining for the current video. The estimate
   appears after enough frames load and updates from recent import speed; it is
   not a promise based on the video's playback FPS. Multi-video imports identify
   the current clip and video number. **Stop import** keeps saved frames for
   resuming. Completion, cancellation, and error messages remain visible.
   Imports encode JPEGs with up to four CPU workers and a bounded queue. Saved
   frames are recorded incrementally; the full project index is checkpointed
   every 512 frames and when stopping or finishing. This avoids rewriting the
   growing index after every image. After a process interruption, reimporting
   the same video recovers saved journal entries and preserves reviewed labels.
3. In **Auto-label**, enter a short visual phrase under **Describe the enemies**
   (for example, `player with red health bar`). Set **Minimum confidence**
   (default: 35%). Lower values propose more candidates and can add false detections.
   **Model & runtime** contains the model folder, download and GPU check controls.
   Stop live vision, then choose **Generate labels with SAM 3**; capture may stay
   open. Processing runs locally on CUDA. Progress shows completed frames,
   proposed boxes and estimated time remaining after model loading.
   **Stop processing** retains completed frames. Running again with the same
   settings skips completed suggestions. Approved frames are preserved.
   For a single target such as the baseball, enable **Keep only the
   highest-confidence box per frame**. After confidence and ignore-area
   filtering, Apollo keeps the remaining box with the highest SAM score and
   saves its matching confidence. Frames with no accepted boxes stay empty;
   equal scores keep the first candidate. This setting is saved and fixed for
   each run. Changing it regenerates untouched pending suggestions on the next
   run, with backups; approved or manually edited annotations remain protected.
   Disable it when labeling multiple players or other objects in one frame.
4. In **Review**, the image fills the main editing area, with filters, box tools
   and batch exclusion in a separately scrolling side panel. **Review tools**
   hides that panel for more image space; **Fit frame** shows the whole image.
   In a narrow dock the tools collapse automatically; use **Review tools** to
   reopen them when needed.
   Previous/Next and the approval/exclusion buttons stay below the image.
   Toggle **Frame list** to
   browse timestamps and review states. Drag empty space to draw a missed enemy;
   move boxes or resize them by their corners. Shift-drag adds an overlapping box.
   Select a box, then **Remove box** (or Delete). **Undo edit** (Ctrl+Z) restores edits.
   **Previous/Next** browse without changing approval.
   Use **Boxes per frame** to focus on **0**, **1**, **2**, **3+**, or **1+** boxes.
   Combine it with **Review status > Needs review** to hide approved/excluded
   frames. For example, **2 boxes + Needs review** lets you check likely duplicate
   or false ball detections together. A box count is a review aid, not a quality
   score: check the image before approving or excluding it.
   Other status filters include **Approved**, **Excluded**, **Auto-skipped
   downtime**, and **Not analyzed**. Untouched frames not analyzed by SAM do not
   count as zero detections. **Show all** clears both filters.
   The count and frame list show matching frames; Previous/Next and both review
   decisions follow that same sequence. Editing boxes keeps the current image
   visible until you move on, even if its new count no longer matches. Filters
   use cached label metadata without rerunning SAM, do not alter export decisions,
   and are remembered when reopening.
5. **Approve & next** includes a corrected frame in export. Approving an empty
   frame includes a negative training example. **Exclude & next** leaves the
   frame out and advances; you can return and approve it later. Editing an approved
   frame immediately returns it to pending and updates the export count. Edits
   save when changing frames, starting a job or closing Apollo.
   Approval and exclusion commit the current annotation atomically before
   advancing. If saving fails, Apollo stays on that frame and reports the error.
   Review actions update only affected rows and cached totals; they do not reread
   the whole dataset. Batch exclusion and undo likewise refresh only affected rows.
   Closing and reopening remembers the review position for the last project.
   **Batch exclude** adds a separate slider and number field (1-300 frames).
   **Exclude N & next** excludes that many consecutive frames starting with the
   current frame, stops at the current video's end, and advances. The hint shows
   the exact frame range and approximate video time; at 0.25-second sampling,
   20 frames is about five seconds. Images and boxes are retained. **Undo batch**
   restores the last batch's previous review states and returns to its start;
   newer edits are protected. Batch size is remembered, while undo history lasts
   for the current session until another batch, job, or project replaces it.
   Scrolling over the slider or number field scrolls the panel without changing
   the count. The original **Exclude & next** still handles one frame at a time.
   With filters active, **Exclude N matches & next** excludes only matching frames
   in the current video. Hidden frames stay unchanged. The hint shows the number
   of matches and the video time span, which can include gaps. **Undo batch** also
   works when the filtered queue becomes empty.
   To retry excluded frames, select **Auto-label > Include previously excluded
   frames**, then generate labels again. Previous records are backed up under
   `runs/<run-id>/before`; approved frames remain protected.
6. In **Export**, assign whole matches to **Training**, **Validation** or **Test**
   with **Save match split**. Use a separate match for validation. Once at least
   one frame is approved, **Export approved frames...** lets you choose a name
   and location for a new YOLO dataset folder. Existing folders cannot be replaced.
   **Train exported dataset** opens your latest export in Train. Both training
   and validation images are required. Export again to include later review edits.

## Train a model from Roboflow or reviewed labels

Open **Train** directly; an Apollo annotation project is not required.

1. Select **Train a new model**, then **+ Add ZIP or YAML...** for a downloaded
   YOLO detection ZIP or its `data.yaml`, or **+ Add folder...** for an extracted export.
   Required structure: `train/images`, `train/labels`, `valid/images` (or
   `val/images`) and the matching validation labels. Test images are optional.
   Labels use `class x_center y_center width height`, normalized to 0–1. Empty
   label files are valid negative examples. Segmentation polygons are not accepted.
2. Apollo validates labels, displays split counts, and checks the training GPU.
   ZIPs unpack into a separate managed import folder; existing dataset images
   and numeric class IDs are preserved. Dataset download hooks are not executed.
   Repeated directory entries and byte-identical duplicate files (including
   Roboflow exports with repeated `data.yaml` entries) are kept once. Conflicting
   duplicates are rejected with their path instead of silently choosing a version.
   Known aliases (`enemies`, `friends`, `allies`) become `enemy` or `ally`.
3. Check **Target classes in Apollo**. Training learns every class, including
   teammates, while the selected classes determine which detections Apollo targets.
   One-class datasets and an `enemy` class are preselected; teammates are not.
4. Set a **Model name**, **Starting model** family, **Model size**, **Epochs** and **Batch size**. Defaults:
   YOLOv8 Nano, 100 epochs, batch 8, 640-pixel input, no early stopping, and zero
   additional image-loading workers. Small/Medium models need more GPU memory;
   missing base weights download when you start. Custom `.pt` detection weights
   can initialize a new run, including a previous run's `best.pt` or `last.pt`.
   This starts new optimization; it is not an exact optimizer-state resume.
   The **Training resources** slider sets batch size and CPU image-loading
   workers together: **Light** = 8 / 0, **Balanced** = 16 / up to 2, and **Fast** =
   32 / up to 4. Worker counts are capped at half the machine's logical CPU count.
   Loading workers prepare images while the GPU processes the previous batch.
   Higher settings use more VRAM and RAM; they are presets, not GPU utilization
   targets. Existing values are preserved when opening Studio. Manual batch or
   worker changes show **Custom**. Apply the slider before starting a run;
   the active training loader is not rebuilt mid-run. Wheel scrolling is ignored.
5. **Advanced settings** includes input size, dataset preprocessing, early
   stopping patience (0 means off), CPU image-loading workers, custom checkpoint,
   and the Python executable from the separate CUDA training environment.
   Choose Stretch only to match a dataset exported with stretched images.
   Mouse-wheel scrolling never changes numeric or selection values.
6. Choose **Start GPU training**. SAM processing and live vision cannot run
   alongside this job in Apollo; capture alone can stay open. Progress includes
   epochs/batches, elapsed time, and estimated remaining training time after an
   epoch completes. Evaluation/export follow training, so total completion can
   take longer than the training ETA. **Training log** shows actual trainer output.
   The speed readout shows measured images per second, batch size, worker count,
   and PyTorch's reserved GPU memory. It excludes initial setup and model export;
   compare complete epoch times to assess overall training throughput.
7. When evaluation and ONNX export succeed, **Use last training result** selects the
   detection script and generated model manifest. Vision and Titan aiming remain
   off until you enable them normally. **Open last training run** shows checkpoints,
   metrics, the ONNX model and its Apollo `.json` manifest.

Every run uses a new named folder; earlier models are not overwritten. **Stop**
requests cancellation between batches and keeps completed epoch checkpoints.
The current partial epoch may be lost, and a cancelled run does not count as a
finished exported model. Closing Apollo stops its training job. A crash leaves
the prior run's files available; reopening Studio restores the latest dataset,
target selection, settings, run status, and the recent log. The full UTF-8 log is
saved beside the run folder as `<run-folder>.log`.

Training requires the existing CUDA PyTorch/Ultralytics/ONNX environment; this PC
uses `.deps/ApolloTraining/Scripts/python.exe`. Runtime detection continues to
use the separate Apollo CV environment and ONNX Runtime. Training creates local
receipts and status files; it does not upload recordings or start a cloud job.

Backend entry points are `tools/aim/studio.py` (local import/inspection) and
`tools/aim/train.py` (training/export). The UI passes structured process arguments
and polls atomic `status.json` updates. UI runs pass `--model-name`; the existing
CLI default remains `overwatch` for compatibility with older launch scripts.
On Windows, status reads allow atomic file replacement. The writer retries
temporary sharing errors and skips a blocked progress update instead of stopping
training. Terminal outcomes are also written to `final-status.json`, which takes
precedence over a stale `status.json`. A locked progress display cannot discard
a completed model or turn a reporting error into a training failure.

### YOLO versions and sizes

**Starting model** selects the family; **Model size** selects its actual weights.
The installed training environment supports these 31 presets:

| Family | Available sizes |
| --- | --- |
| YOLOv5u | Nano, Small, Medium, Large, Extra large |
| YOLOv8 | Nano, Small, Medium, Large, Extra large |
| YOLOv9 | Tiny, Small, Medium, C, E |
| YOLOv10 | Nano, Small, Medium, Balanced, Large, Extra large |
| YOLO11 | Nano, Small, Medium, Large, Extra large |
| YOLO12 | Nano, Small, Medium, Large, Extra large |

The selected filename appears below the controls. Missing weights download to
the local base-model cache only when training starts; choosing a family does not
download every size. **My checkpoint (.pt)** still opens the custom path controls.
Switching families keeps the size when available. Existing v8 and custom settings
migrate by their previous meaning, and new selections persist by weight filename,
not the position of a dropdown item. Epochs and resource settings are preserved.

These are detection models compatible with the installed Ultralytics 8.3.221
environment. Newer families that require a newer environment, including YOLO26,
are not advertised by this catalog. YOLOv5u means the Ultralytics anchor-free
variant, not an arbitrary checkpoint from the original YOLOv5 repository.
YOLO12 is labeled as a research model with higher memory requirements; see the
[official YOLO12 notes](https://docs.ultralytics.com/models/yolo12/).

Changing the family starts a new architecture using the selected datasets.
**Improve an existing model** retains the architecture of its parent checkpoint.
The family/size catalog is `tools/aim/models.json`, included in installed builds.
The trainer checks the detection head before training, validates the static ONNX
export before publishing a manifest, and records architecture and output format
in its receipt. Apollo supports both raw YOLO `[1,4+C,N]` output and YOLOv10's
end-to-end `[1,N,6]` output; it never guesses a decoder from an ambiguous shape.

## Improve an existing model and see its data

1. In **Train**, select **Improve an existing model**. Choose **Use last trained
   model**, or **Choose model...** and select the model's `.pt` checkpoint or
   Apollo `.json` file. Apollo needs `training/weights/best.pt` alongside a JSON
   export to continue learning; the ONNX file alone is an inference export.
2. The model summary shows its version and recorded training, validation and
   test counts. Expand **Data used by this model** for dataset names, Roboflow
   versions, component datasets and earlier model versions. These are recorded
   inputs, not images extracted from neural-network weights. Counts for sources
   are before combination; the reviewed total excludes duplicates and overlap.
3. **Kept from model** is the original dataset, included automatically to retain
   earlier examples. Use **+ Add ZIP or YAML...** or **+ Add folder...** for each
   new labeled dataset. Select a row to see counts and classes; **View images**
   opens its training images. **Remove addition** removes an added source from
   this recipe without deleting files. The original dataset cannot be removed
   from the improvement recipe.
   An addition may contain only training images: Apollo keeps the parent's
   validation images for evaluation. Missing or empty validation is allowed
   only for additions in improvement mode; any supplied validation images still
   have their labels checked. The final combined dataset must contain separate
   training and validation images after overlap removal. New-model imports and
   the training worker continue to require both splits. Do not randomly split
   neighboring video frames just to satisfy an import requirement.
4. Choose **Review combined data**. Apollo validates and decodes the images,
   matches classes by name, remaps their numeric IDs in a new copy, and reports
   the final counts before training. Known enemy/friendly aliases are normalized
   case-insensitively. Existing class IDs keep their meaning; new classes append
   and are shown explicitly so you can review target selection.
5. Review the result, choose epochs/resources, then **Train new version (v2)**
   (or the next recorded version). This starts from the chosen `.pt`, with a new
   optimizer and a new output folder. It never replaces the parent checkpoint.
   After export, **Use last training result** selects the new model for normal vision
   startup. Adding or reviewing data alone does not start GPU training.

An explicit change of label meaning (for example, `enemy_nameplate, enemy` to
`ally, enemy`) needs a separate transfer recipe, not an ordinary merge or rename.
The source trainer supports `--reset-classifier` with a reviewed parent
`combination.json` declaring `classifier_policy: reset-classifier`. For standard
YOLO Detect heads it preserves compatible feature and box-regression weights,
then restores freshly initialized final classification tensors at each scale.
The checkpoint, dataset inventory and prior exposure history are still verified;
ordinary same-size class-order mismatches remain rejected. `class-transfer.json`
and the final training receipt record the affected tensors and both class lists.
This explicit recipe is a CLI workflow; the existing improvement UI continues
to preserve and replay the original class schema.

The selected parent, source list and reviewed combination survive reopening.
Changing sources invalidates the review. Before training, Apollo rechecks the
parent checkpoint and the exact reviewed image and label inventory. Training
settings such as epochs and resources can change without repeating data review.

**Older and external models:** older Apollo runs can recover dataset names,
counts and paths from `training-receipt.json`, but are labeled as having no
original image hashes. A checkpoint without a matching receipt shows **Training
history unknown**; Apollo cannot infer which images were used. **Locate original
dataset...** attaches the user's original ZIP or YAML. Missing original data
blocks combination until it is located. For newer runs, relocated data must
match its saved inventory. Keep the full run folder and managed dataset folder,
not only `best.pt`, to retain complete history.

**Integrity checks:** identical decoded images in the same split are kept once;
different labels on the same image stop preparation with both paths. Images
(and Roboflow `.rf.` variants sharing a source frame name) crossing training,
validation or test splits are excluded from all splits. Earlier recorded model
exposures remain protected across versions, even if a later combination dropped
an image. These checks cannot recognize every recompressed/edited near-duplicate
or neighboring video frame. Assign entire matches to separate splits yourself.
Preparation publishes a new managed `combined-*` folder only on success; stopping
or failure removes only its own temporary staging directory.

New runs save `model-data.json`, `dataset-inventory.jsonl` (image/pixel/label hashes),
and `training-exposure.jsonl` (recorded split history across versions). Completed
`training-receipt.json` binds that history to SHA-256 hashes of `best.pt` and
`last.pt`. Combined runs also keep `combination.json`, source class mappings,
duplicate counts and excluded-image reasons. The worker is `tools/aim/lineage.py`;
the trainer accepts its reviewed report through `--combination`. These records
document local training inputs; they do not claim to audit any unknown training
history of an imported checkpoint or the base model's pretraining corpus.

## Review display and source files

**Fit frame** shows the whole imported image. **100%** displays one source pixel
per screen pixel; wheel over the image to zoom and middle-drag to pan. The
resolution label shows actual image dimensions and display scale. A source
1920x1072 image remains 1920x1072, even if its filename says 1080p. Zooming never
resizes training images or changes annotation coordinates. Imported frames load
at full size, independently of the live capture preview's JPEG transport.
Scrolling over numeric settings and match/split selectors scrolls the panel
without changing their values; use typing, arrow keys or clicking to edit them.

The frame list distinguishes **SAM not run** from **SAM: 0 boxes**. The project
header counts frames actually processed by SAM. After a run finishes, Apollo
opens a frame containing proposed boxes when available. A saved
`last-sam-run.json` records progress, completion or errors; after a crash, reopening
the project identifies an interrupted run and offers normal resume behavior.

The source videos are read, never moved or modified. Videos and prompts are not
uploaded for inference. Network access is only needed when installing the runtime
or downloading the model/tokenizer. Sampled images are JPEGs at their original
decoded dimensions. This version annotates individual sampled frames, without
temporal tracking, masks in the review UI, or full-video propagation.

## Focus SAM on a detection window

In **Auto-label**, enable **Use a detection window**, then choose **Adjust
detection window...**. Apollo opens the full-size Review editor with a cyan
rectangle. Drag inside it to move it, drag an edge or corner to resize it, or
Shift-drag to draw a replacement. Arrow keys nudge it; Shift-arrow moves ten
source pixels. Choose **Done adjusting** or press Esc when finished. Esc also
cancels an unfinished drag. **Use full frame** expands the rectangle to the
whole image; unchecking **Use a detection window** disables cropping.

For baseball, include the entire flight from the pitcher's release through the
plate, with extra room for breaking pitches and balls outside the strike zone.
This is separate from Auto Swing's pitching acquisition box. The SAM window
applies to every imported frame in this dataset; split recordings with different
camera views into separate projects or use a window that covers them all.

SAM receives a real crop before image preprocessing. Small targets occupy more
of its input and unrelated scenery is removed. The current SAM processor still
resizes each input to 1008 x 1008, so cropping does **not** proportionally reduce
GPU computation or guarantee a speedup. Accuracy depends on the chosen area and
prompt. Processing speed and downtime skipping remain separate controls.

Original images and export dimensions remain unchanged. Apollo offsets crop-local
boxes back into original image coordinates, applies the ignore-area filter, then
optionally retains only the highest-confidence box. The existing ignore area is
masked before cropping; an overlapping ignore area still takes precedence.
Review the **entire image** before approval: targets outside the window are not
annotated automatically and must be added manually or regenerated with a wider
window. An empty crop is not proof that the full image contains no targets.

The window is off by default. It is saved per dataset in
`detection-window.json`, using normalized `[left, top, right, bottom]` edges so
it scales with frame resolution. New datasets do not inherit another dataset's
crop. Worker requests, annotations and run receipts record `detection_region`
(null for full-frame processing). Changing or disabling it regenerates untouched
pending suggestions on the next **Generate labels with SAM 3** run. Approved
and manually edited annotations remain protected; previous replaced suggestions
are backed up as usual. The rectangle is locked during a running job.

## Adjust the ignored area and processing speed

**Auto-label > Ignore an area** enables the exclusion. Choose **Adjust ignore
area...**, or open **Review > Adjust ignore area**. In that mode:

- Drag inside the shaded box to move it.
- Drag an edge or any corner handle to resize it.
- Drag outside the box to draw a replacement rectangle.
- Arrow keys nudge it by one source pixel; Shift moves ten pixels.
- **Reset to top-right** restores the original top-right ninth.
- Choose **Done adjusting** or press Esc to return to label review. Esc during
  a drag cancels that unfinished gesture.

Enemy labels and review decisions are locked while adjusting the region. Each
completed adjustment saves automatically. Position and size are stored relative
to the full image, so the same region scales to different frame resolutions.
Zooming and panning do not change the saved coordinates. You can change the
region between SAM jobs; processing speed remains adjustable during a job.

The initial region is the top-right cell of a 3-by-3 grid. At 1920x1080 it covers
`x=[1280,1920), y=[0,360)`. For every region, Apollo rounds the left/top boundaries
down and right/bottom boundaries up to cover whole source pixels. SAM sees a
masked image copy, then proposed boxes overlapping the region are discarded.
Remaining boxes retain their full-image coordinates. Source and exported images
remain intact.

Run **Generate labels with SAM 3** after changing the area to regenerate untouched
pending suggestions; previous annotations are backed up. Approved and manually
edited frames remain protected. The overlay does not erase existing boxes:
remove old unwanted boxes from reviewed frames yourself and approve again.
Keeping or resetting the original default area retains the previous annotation
signature, so installing this update alone does not queue another run.

The normalized `[left, top, right, bottom]` rectangle is saved in `annotation.ini`
as `ignoreRegion`, passed to the worker as `ignore_region`, and recorded with
annotations and run receipts. The legacy `ignoreTopRight` setting and
`ignore_top_right` request flag still enable/disable the exclusion for compatibility;
missing rectangle coordinates select the original top-right ninth.

The **Processing speed** slider can be adjusted during a SAM run. **Fastest**
adds no pause between frames and is the default. Moving toward **Background**
leaves more time for other applications. Speed 50 retains the previous 750 ms
minimum per frame; speed 0 uses 1500 ms. Inference and saving take as long as they
need. The slider controls pacing, not a CPU/GPU utilization target, and does not
change model precision, image resolution or confidence. It controls annotation,
independently of YOLO model training.

Speed changes use an atomically replaced job request and are picked up between
frames or within 50 ms during a pacing pause. The ETA resets its timing history
when the speed changes. A speed change never invalidates completed annotations.
The ignore-region choice does affect the annotation signature, so changing it
queues untouched pending suggestions for regeneration.

## Skip downtime between pitches

In **Auto-label**, enable **Skip downtime between pitches** for recordings with
regular gaps between pitches. The defaults are **30** consecutive imported
frames with at least one retained detection, then **10** consecutive empty
frames, then skip the next **300** imported frames. All three counts are editable
before starting a run; scrolling over a count never changes it. Multiple boxes
in one frame count once. After the detection streak arms the rule, a detection
resets the empty-frame count. Each skip resets the rule and ordinary per-frame
inference resumes until the pattern occurs again. Clip boundaries and gaps in
the queued frames reset the streak; a skip never extends into another video.

Counts refer to imported frames, not seconds: 300 frames is about five seconds
at 60 FPS, or 2.5 seconds at 120 FPS when every frame was imported. Missed balls
can resemble downtime, and shorter pitch intervals can place action inside the
skip. This option is a time-saving heuristic, not a pitch-end classifier.

Skipped images remain on disk, with their prior annotations backed up. Review
shows **Auto-skipped: downtime**, distinctly from a frame SAM analyzed and found
empty. These frames are excluded from training until manually reviewed and
approved. Progress and run receipts report **analyzed** and **auto-skipped** counts
separately; the remaining-time estimate assumes the remaining frames need
inference because future skip opportunities are unknown.

Turning the option off and generating labels again queues untouched automatic
exclusions for SAM. Changing confidence, prompt, ignored area or the skip rule
also reconsiders automatic exclusions, while keeping matching completed labels.
**Include previously excluded frames** forces actual inference and bypasses the
skip rule for that run. Approved and manually edited annotations remain protected
unless an excluded frame is explicitly retried through that existing option.
Stopping retains completed predictions and exclusions. On resume, the streak
starts fresh rather than assuming a partially completed downtime window remains
valid. No frame is labeled as an empty training example merely because it was
skipped.

## Accuracy and prompts

SAM 3 suggests annotations; it does not reliably establish Overwatch teams. Review
all visible enemies, including missed small or occluded players, before approving.
An outline, nameplate, weapon or HUD portrait can produce a false detection.
There is no separate hard-coded red-pixel classifier: the phrase goes directly to
SAM 3. Changing it changes the model's concept query.

On two gameplay test frames from the existing dataset, **red player** proposed a
red-outlined robot and a small red enemy. Longer phrases such as **players outlined
in red** missed those examples at the same 0.35 confidence. That small test is not
an accuracy evaluation across maps/heroes. The first frame also contained another
enemy that the default query missed, so review remains necessary.

Lowering confidence can reveal more candidates and also more false detections.
Changing the prompt/confidence reruns untouched pending suggestions. Edited,
approved and skipped annotations are protected from automatic replacement.

## Training export

Exports contain `train/images`, `train/labels`, `valid/images`, `valid/labels`,
optional test data, `data.yaml` and `export-receipt.json`. The only class is
**enemy=0**. Coordinates use normalized YOLO `class center_x center_y width height`.
Boxes remain relative to the full original image; use **letterbox** preprocessing
when training/exporting the next live Apollo model.

Only approved frames are copied. Image hashes/dimensions and finite box bounds
are checked before export. Identical decoded frames are deduplicated within a
split; conflicting labels or cross-split copies block export. Frames are never
randomly split. Re-encoded or different clips of the same match must still be
given the same match name by the user; automatic match recognition is not present.

A train-only export is allowed as a data contribution, but has no validation
split and is not advertised as ready for standalone training. Add an independently
recorded validation match, review its frames and assign it to Validation. Test is
optional. The existing `tools/aim/train.py` accepts the export once Train and
Validation have reviewed images, including when the optional test directory is
empty. Use a fresh output directory for the next model; creating/exporting a
dataset does not start training or replace the current live model.

For example, after reviewing and exporting separate training and validation
matches (replace the example paths):

```powershell
& .deps/ApolloTraining/Scripts/python.exe tools/aim/train.py `
  --data 'D:/Datasets/overwatch-reviewed/data.yaml' `
  --output 'artifacts/aim-training-reviewed-v1' `
  --target-class enemy --weights 'artifacts/aim-training-v2/training/weights/best.pt' `
  --epochs 100 --patience 0 --batch 8 --size 640 --mosaic 0 --preprocessing letterbox
```

The existing models have enemy and ally classes. This dataset intentionally has
enemy labels only. Do not concatenate it into an enemy/ally training dataset
without deciding consistent class coverage first: unlabeled allies would become
background. A separate enemy-only fine-tune can initialize from previous weights,
with its detection head adapted to the new single-class task.

## Local runtime and checkpoint

Verified environment: Windows x64, Python 3.12.10, PyTorch 2.7.1+cu128,
Transformers 5.17.0, RTX 3070 8 GB. Annotation has its own environment at
`.deps/ApolloAnnotation`; Apollo's capture/inference and YOLO training packages
are not modified. Exact installed package versions are in
`tools/annotation/requirements-win64.lock`.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/setup-annotation.ps1
# Optional initial model download into a new model folder:
& .deps/ApolloAnnotation/Scripts/python.exe tools/annotation/worker.py download `
  --model .deps/models/sam3
```

The user selected [1038lab/sam3](https://huggingface.co/1038lab/sam3/tree/main).
Apollo pins revision `ea8e153c669a0284a496c0ec65a53b8e4f5ca7e7` and downloads
`sam3.safetensors` (3,449,860,632 bytes), SHA-256
`127037a7a11169c63a210b8e3e9caad24a66abdd65d3a78bbc3a7d8577d57026`.
The mirror retains Meta's model terms. Apollo retains its source README and a
download/conversion receipt with hashes and tokenizer provenance.

This is an original-format combined checkpoint, not a ready-made Transformers
directory. `download_model.py` uses the reviewed upstream conversion key mapping
from [Transformers](https://github.com/huggingface/transformers/blob/22278df3198c4219f033f2a4b0931da3e5c21af4/src/transformers/models/sam3/convert_sam3_to_hf.py),
converts the detector, verifies **every expected tensor with strict loading**, and
saves a local Transformers model/processor. Known video-only layers, computed
rotary buffers and unused point projections are recorded as omitted. Unknown
omissions or extra keys fail conversion. The `.pt` pickle file is not used.
Local inference checks the converted file hash and rejects missing model weights.
No remotely supplied Python or `trust_remote_code` is required.

The adapter uses [the official SAM 3 Transformers API](https://huggingface.co/docs/transformers/en/model_doc/sam3),
CUDA SDPA and BF16 on this GPU, one frame at a time. The prompt's text features
are cached for the run. After strict full-checkpoint validation, the adapter
skips the independent mask decoder because Studio consumes only bounding boxes.
The pinned Transformers implementation calculates boxes, scores and presence
before this head. Recheck that dependency when upgrading Transformers.
One CPU worker decodes and prepares the next image while the GPU processes the
current frame; only one future image is queued. Resolution, confidence,
precision and box postprocessing stay the same. Review previews load at most
twice per second during annotation, and only while the Review tab is selected.

A 24-frame comparison from the user's MLB project on this RTX 3070 measured
2.87 to 3.35 frames/second after loading (about 17% faster), including image
preparation, annotation saves and progress. All box coordinates and confidence
scores matched exactly. A separate 12-frame inference probe reduced peak
allocated GPU memory from 2,242,385,920 to 2,016,428,032 bytes (about 10%). These
are small-sample measurements, not an accuracy evaluation or a speed guarantee
for the entire project. Evidence: `artifacts/sam3-performance/`.

The Processing speed slider controls optional pacing; Fastest adds no pause.
A previous six-frame warm comparison on this RTX 3070 took 4.50 seconds at the former
750 ms pacing and 2.31 seconds at Fastest (1.95x for that sample). It included
frame decoding and masked SAM inference, but excluded model loading and project
writes. Peak allocated GPU memory was 2,241,940,480 bytes. Evidence:
`artifacts/dataset-speed/benchmark.json`. This is not a GPU utilization guarantee
or a promise of the same speedup on every recording. The displayed ETA includes
pacing and saves; it is an estimate, not a deadline.

## Implementation and recovery

- `src/app/dataset_studio.*`: dock content, source-coordinate box editor, saved
  review state, background process and bounded cancellation.
- `tools/annotation/project.py`: project validation, atomic writes, worker lock,
  match split assignments and reviewed-only export.
- `tools/annotation/worker.py`: import/resume, annotation, progress and cancellation.
- `tools/annotation/sam3_backend.py`: real model inference and checkpoint checks.
- `tools/annotation/download_model.py` and `sam3_conversion.py`: pinned acquisition
  and conversion with provenance.

Each project has `project.json`, sampled images under `frames/`, and one JSON
annotation per frame under `annotations/`. The index records video hashes, match
groups, split assignments, frame indices, timestamps, image hashes and dimensions.
Annotations record prompt, confidence, model identity, scores and review state.
Do not concurrently edit the same project from multiple Apollo instances or CLI
jobs. The background worker holds an OS lock; atomic per-file writes preserve
completed records if a process stops unexpectedly.
SAM scans saved annotations with progress and cancellation before loading the
model. Each replaced annotation is backed up under `runs/<run-id>/before`
immediately before saving its replacement, avoiding an upfront copy of every
candidate. Cancellation keeps finished suggestions and leaves remaining labels
untouched. Approved and manually edited labels retain their existing protections.

Model conversion and dataset export stage into a new `.partial-*` folder and
publish only after success. Failed partial folders remain available for diagnosis;
they are not complete datasets. Existing export/model directories are never
overwritten. Original recordings can be archived after a completed import because
review, annotation and export operate on the project's copied frames.

Verification: `build/annotation-tests.xml`, `artifacts/annotation/sam3-real-frame.json`,
`sam3-prompt-pilot.json`, `sam3-short-prompts.json`, and `pilot-project/`.
The pilot video is made from existing dataset frames for software verification;
it is not a newly recorded independent match and must not be used as a new
training or validation contribution.
