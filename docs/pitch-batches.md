# MLB pitch batches

Dataset Studio → **Pitch batches** collects pitches directly from Apollo's capture stream, labels them with local SAM 3, and lets you review a pitch at a time. It does not press controller buttons or change Auto Swing timing.

## Collect

For a whole-queue gap check, click **Find missing in all pitches** beside **Find pitch ranges**. Apollo runs the latest ball model across every labeled pitch awaiting review, then loads SAM 3 once for all unresolved gaps. It keeps each engine loaded between pitches in that pass. Progress shows the current pitch and total missing frames. Approved/excluded pitches and pitches that have not been labeled are skipped. **Find missing boxes** under the replay still checks only the selected pitch. Stop live vision first; capture can remain open. **Stop** retains completed suggestions so you can resume. Recovered boxes still require review before **Approve pitch**.

**Find pitch ranges** fills unset start/end boundaries across queued, unlabeled pitches in one pass. It uses the latest completed ball model (or the selected recovery model) to find a moving sequence of at least three measured ball detections. The default start is four recorded frames before the first detection in that sequence; adjust **Frames before first ball** in setup. The end is the first frame of a sustained strike-zone return after the zone was absent, using the visibility scores saved during capture. Camera/HUD calibration still matters. A weak model can miss an early ball, so check the proposed range before labeling.

The ranges save automatically and remain editable with **Set pitch start/end**. Existing boundaries, labeled pitches, and approved/excluded pitches are preserved. No frames are deleted by range finding. If the ball or zone return cannot be verified, that boundary remains unset for manual review; the pitch is not silently sent to labeling. Stop live vision before running range finding; capture can remain open. Workflow: **Find pitch ranges → check/adjust → Label queued ranges → review checks → Approve pitch → Train batch**.

1. Start capture. Open **Pitch batches** and create or open a pitch project.
2. **Build on** defaults to **Latest completed (automatic)**, showing your newest completed ball model's version and training date. **Model details** shows its recorded data sources and training settings. Expand **Collection and training setup** to check the local SAM 3 folder. Confidence starts at 25%.
3. While the game's strike-zone rectangle is visible, click **Set strike-zone box**. Fit this box tightly around that actual rectangle; click **Done adjusting**. This box watches the HUD disappear and return.
4. Click **Set SAM window** and surround the ball's entire flight, from release through the plate. This is larger than the release-only window in Auto Swing. Click **Done adjusting**.
5. Click **Calibrate and collect**. Apollo waits until all four sides of the game rectangle are visible before calibrating. Let it remain visible briefly, then take pitches. The match percentage and recording state show whether calibration is working.
6. Click **Stop collection**. Select a recorded pitch and scrub or play its raw replay. Click **Set pitch start** at the first frame to keep, then **Set pitch end** at the last. Both choices save immediately, before SAM runs.
7. Repeat for other pitches if you want to label several together. The list shows **Set range**, **Ready to label**, **Review labels**, **Approved**, or **Excluded**. The selected-frame count shows how much of each recording will be processed.
8. Stop live vision if it is running, then click **Label queued ranges**. SAM processes only the selected frames. Pitches without both boundaries wait; approved and excluded pitches are left alone. Capture may remain open. Automatic labeling after collection is optional and off by default; it also requires selected ranges.

Use one session name for a continuous recording session. All pitches from that session belong to Training, Validation, or Test; a session cannot cross splits. New training batches normally use Training, retaining the parent model's existing validation data. Use a separate session to add an independent validation set.

Changing camera angle, resolution, or HUD placement requires recalibration. A scene/menu change can resemble a disappearing HUD, so inspect the recorded pitches before approving them.

## Storage after labeling

**Delete outside frames after successful labeling** is enabled in Collection and training setup. After a pitch's complete SAM labels are saved, Apollo permanently deletes recorded images before its chosen start and after its chosen end. It does not delete selected images or trim a pitch whose labeling failed. This saves disk space as well as the inference time saved by labeling only the range.

After deletion, the replay and timeline cover only the retained frames. Original frame numbers, timestamps, hashes and review records remain for provenance. You can narrow the range further, but cannot expand into deleted footage. Uncheck this setting **before labeling** if you want to keep the whole recording adjustable. Existing approved/excluded pitches are not automatically cleaned up.

Cleanup uses a saved deletion plan limited to recorded image files within that pitch's `frames` folder. If Apollo closes during cleanup, the next processing job resumes it. Selected images shared by multiple frame records are protected. Frame hashes and saved-label coverage are checked before deletion. Metadata journals remain small; the removed image files provide the space savings.

## Review

Select a pitch and play its annotated replay. Quarter, half, and normal speed use the original capture timestamps. The editor shows the saved capture image with the current frame's editable annotation box. It does not draw a ball trail, so earlier box positions cannot obscure the baseball. SAM, gap recovery and training exports read the original recorded image files; review overlays never enter those images.

- **Set pitch start / Set pitch end:** choose the range before labeling. Start stays on the current pitch. After both boundaries save, Set pitch end opens the next pitch that still needs a range, skipping ranges already set, approved/excluded pitches, submitted batches, and empty recordings. It wraps to earlier unfinished ranges; after the final one it stays open and points you to **Label queued ranges**. Invalid ranges or a failed save never advance. This action does not approve, label, or delete frames. Unlabeled ranges wait for your label action; they never trigger the ball detector prematurely. When staying on an already labeled pitch, adjusting both boundaries still schedules automatic gap filling; moving on keeps range setup uninterrupted, with gap filling available during labeling or through **Find missing boxes**.
- **Pitch list scrolling:** the mouse wheel moves smoothly in pixels without changing the selected pitch. Touchpad pixel scrolling follows the gesture directly. Background status refreshes keep existing rows and scroll position; new recordings preserve the visible row rather than jumping back to the selected pitch.
- **Find missing boxes:** rerun the trained ball detector for this pitch's unreviewed missing frames. It checks long gaps and range edges as well as short gaps. Existing boxes, manual edits, approved empty frames, and excluded frames are preserved.
- **Suggest this frame:** fill only the frame you are viewing. Choose **Latest ball model** or **SAM 3**, adjust the adjacent **Confidence** slider (1–95%), and click the button. Each engine remembers its own threshold; these controls do not change batch confidence or live vision settings. The latest-model choice uses the newest completed ball model even if batch gap filling is configured to use the starting model.
- The frame action chooses the highest-confidence plausible ball candidate inside the recorded flight window and adds **Check frame suggestion**. It stays on that frame so you can inspect the box, then use **Accept & next check**. Unlike unattended gap filling, this explicit suggestion can show the strongest candidate when several are present; it still requires review. A low threshold can produce a false box.
- If no box is found, lower confidence and retry or switch engines. Confidence retries reuse saved detections for that same image, engine, model and window, without reloading the model. The first SAM request for a frame can take longer while its GPU model loads; Latest ball model is usually faster. You can retry an unedited frame suggestion, but manual boxes and accepted/excluded frames are protected. A retry with no detection retains any previous suggestion.
- The **Gap fill** line identifies the model in use. By default Apollo finds the latest completed ball-only export among the configured training location, the starting model's family folder, and recent model history. Incomplete or non-ball models are ignored. Under setup, uncheck **Use the latest completed ball model** to use the **Build on** version for recovery instead.
- **Next missing** jumps to the next unreviewed empty frame in the selected range. **Next check** prioritizes missing boxes, then model suggestions and other warnings; navigation wraps inside the same pitch range.
- Click a flagged frame to inspect a missed box, ambiguous detection, sudden jump, stationary object, recording interruption, or model-recovered suggestion.
- Draw or adjust a box directly in the frame. Use Delete to remove a selected box. **Accept & next check** saves your review before advancing. If saving fails, the frame stays open.
- **No ball & next check** explicitly accepts an empty negative frame. Use it only when no baseball is visible. Accept alone cannot silently mark a missed annotation as an empty example.
- **Exclude & next check** omits an unusable frame; **Exclude pitch** omits the entire pitch while keeping its files.
- **Approve pitch** saves approval for the selected range once its warnings are resolved, then opens the next unfinished pitch in list order. It skips approved/excluded pitches and wraps to earlier unfinished pitches. When none remain, it keeps the final pitch open and reports that the review queue is complete. Unresolved warnings or a save failure keep the current pitch open. Continuous boxes still require your replay review; continuity does not prove the correct object was labeled.

Edits and review decisions save locally as you make them. Interrupted recording recovers completed journal entries during the next labeling job. Interrupted SAM processing resumes saved suggestions. Existing approved/excluded pitches are protected from relabeling.

After successful labeling, automatic gap filling checks missing boxes throughout the selected ranges using CUDA inference. It tries the latest ball model first, starting at **Gap-fill model confidence** (15% by default), and lowers the threshold in five-percentage-point steps to **Minimum retry confidence** (1% by default, capped at the starting confidence). SAM 3 then checks only unresolved frames, starting at **SAM confidence**, with the same minimum. The two engines run in separate sequential processes so their GPU models do not have to reside in memory together.

Each engine computes low-threshold detections once per image/model/window and reuses them for confidence retries and interrupted jobs. The ball must be a real measured detection inside the recorded window. Neighboring, unflagged boxes provide a timestamp-based position/size expectation for short gaps; no interpolated box is written as a label. At an edge, two trusted measurements within 100 ms can provide a bounded one-sided estimate, which is flagged for review. Sudden size/position mismatches or ambiguous candidates remain missing and flagged rather than forcing an annotation. A unique detection without reliable neighbors is marked for an additional continuity check. New SAM proposals also receive neighboring size/position checks; reviewed/manual frames remain unchanged. Box growth is not forced to be monotonic, and boxes need not be perfectly square because blur and curved trajectories change their shape.

Every added box is marked **Check model suggestion** for review, with **Check low-confidence recovery** when below the engine's starting confidence. Resolve these checks before whole-pitch approval and training. You can turn off automatic gap filling and use **Find missing boxes** manually. Live capture can stay on; collection, live vision and other GPU jobs must stop before inference runs. Cache entries live in the project's `automation-cache`; provenance and thresholds live in each row's `adaptive_attempts`. Automatic boundary provenance lives in `automatic_range`.

## Train

**Build on** replaces the starting-model file picker. Its default **Latest completed (automatic)** selects the newest completed ball-only model with an available training checkpoint and recorded training history. The list identifies versions by number, completion date, and model name. The line below shows recorded image counts and completed epochs; **Model details** opens the existing data/history report. The configured training destination, current model families and recent training history are searched using bounded metadata reads.

Automatic selection refreshes when you open the project, return to Pitch batches, click **Refresh**, or click **Train batch**. Existing projects adopt automatic selection by default. You can explicitly choose an older version from the same dropdown; that choice remains selected across refreshes and restarts until you select automatic mode again. A missing manual model is shown as unavailable rather than silently replaced. Running, failed, non-ball, and checkpoint-less exports cannot become the training parent. The selection is fixed while a batch is exporting or processing.

Click **Train batch** after reviewing pitches. The confirmation identifies the resolved version, completion date, model name and epochs. Apollo then:

1. Exports only approved pitch ranges, skipping excluded frames.
2. Resolves the starting model's checkpoint and retained original datasets.
3. Adds this batch, checks classes and duplicates, and builds the combined training recipe.
4. Starts a new version using the Train tab's batch size, workers, and other training options.

The parent must be a ball-only Apollo model with recoverable training history. Missing original data stops the handoff rather than silently training only the new clips. Inspect progress and source details on the Train tab. The existing equipped model remains selected; choose the new model from Models and history after training and evaluation.

Exports include new approved pitches that have not already been submitted successfully or reserved by a running training job. After the trainer finishes preparing and checking the combined dataset, it records the batch and its training run. Those pitches leave the normal review queue. **Show past batches** displays them as **In training** or **Trained**, with replay available and annotation edits disabled. Source frames and reviews remain on disk.

If export, data preparation, or process launch fails, pitches stay in the queue. If training fails, is cancelled, or its recorded process ends unexpectedly, they return as approved pitches for retry. A saved successful terminal status keeps them archived even if the final history update was interrupted. On Windows, crash detection checks the recorded process generation so a reused PID cannot keep a batch hidden. Unknown process state remains reserved until it can be determined safely.

The next export skips archived pitch IDs, including pitches whose frames were deduplicated within a submitted export. This prevents repeatedly adding the same batch as new data. Training continues to use the selected parent model's retained original data, including earlier successful batches, alongside the new batch. Archive membership is project history and does not change when choosing an older parent model. Exports created before batch tracking must be exported again with **Train batch**; existing historical runs are not guessed from filenames.

## Implementation reference

- The worker starts the pitch recorder thread on the first Start command.
  It sleeps until a command, frame or shutdown arrives. Commands take priority
  over frames, with room for four commands and twelve pending samples. A full
  sample queue drops the incoming frame and increments the drop count. Changing
  sessions clears older pending samples. Encoding and disk writes run outside
  the queue lock. Pre-roll, file writes and SHA-256 use the same JPEG buffer.
  The clip format and recording controls are unchanged. Synthetic tests in
  `pitch_tests.py` cover idle shutdown, slow writes, session changes and saved
  JPEG bytes and hashes.
- `python/apollo_cv/pitch_capture.py`: bounded raw-frame queue, source timestamps, HUD matching, pitch gate, frame journal. Frames are taken before script overlays, without opening the capture card a second time.
- `tools/annotation/pitch_worker.py`: separate SAM annotation, current-model gap recovery, and export processes. SAM and recovery use CUDA sequentially to avoid competing for GPU memory with live vision.
- `tools/annotation/pitch_data.py`: temporal checks, review validation, duplicate checks and YOLO ball exports.
- `tools/annotation/pitch_history.py`: durable batch registration, review/metadata fingerprints, duplicate-submission checks and recovery from training status or ended processes. The trainer passes the exact added export through `--pitch-batch`, checks its presence in the combined recipe, and registers it only after freezing the training data.
- `src/app/pitch_studio.cpp`: collection setup, replay, review persistence and explicit training action.
- `TrainingPanel::trainPitchBatch`: parent → additional data → combination review → training handoff.

HUD matching arms after 300 ms present, starts after 120 ms absent, includes up to 650 ms of pre-roll (bounded to 32 MiB), and ends after 300 ms present again. A 10-second timeout or a capture gap over 300 ms ends an interrupted clip. Smaller timestamp gaps over 60 ms are flagged in the labeled range. Capture format changes require recalibration.

The recorder queue holds at most 12 source frames and drops samples instead of blocking live capture. Disk use defaults to a 20 GB project limit with a 1 GB free-space floor. Original resolution and JPEG quality 94 are retained. These are lossy JPEG images, not resized preview screenshots. Recording FPS depends on capture and disk/encoding throughput; it is not inferred from the requested capture setting.

SAM keeps a bounded cache of 512 identical recorded images per annotation job. If both the image bytes and detection window match, it reuses the same proposals and retains the new frame's timestamp. It does not treat visually similar images as identical. Export also removes exact decoded-image duplicates before training.

For identical images in the same split, separately approved manual boxes may differ slightly: every pair must overlap with intersection-over-union of at least 0.5 and have each edge within 4 pixels. Export retains the first approved frame in stable pitch/frame order, using its original box without averaging. The export receipt records every duplicate frame and its original annotation; saved reviews are unchanged. Different objects, automatic-label disagreements, positive/negative disagreements, and cross-split duplicates still block export with the pitch IDs and frame numbers to review.

The selected-range pass after SAM checks every pending, non-manual empty frame inside the chosen boundaries without a gap-length limit. The worker also retains a legacy short-gap mode with three clean detections on either side and at most 40 ms between the bordering observations. Both use the recorded flight window to filter real full-frame model detections and require one plausible ball. For a range gap with clean observations on each side within 250 ms, interpolation supplies only a position/size plausibility hint. Long gaps and range edges still receive inference. No interpolated box becomes an annotation.

Recovery caches up to 512 exact image detections per job and commits each completed suggestion or failed-check record, so stopping preserves progress. A model suggestion carries its model path, manifest hash, confidence and review flag; unsuccessful attempts record the attempted model and threshold. Saved labels contain `range_start_set` and `range_end_set` after explicit boundary selection, plus `prelabel: true` until SAM finishes. Manual edits are preserved. `sam_range` records inference coverage; `proposal_range` describes the selected-only proposals array. The labels `frames` array retains its original index alignment, including metadata for discarded images. `pitch.json` stores `retained_range`, per-frame `discarded` markers, and cleanup state in `trim`.

Project files:

```text
pitch-project.json             project identity
setup.json                     calibration regions and chosen settings
capture-status.json            collection heartbeat and dropped-frame count
pitches/<id>/pitch.json        session, split, timestamps, frame hashes
pitches/<id>/frames/*.jpg      original capture-sized images
pitches/<id>/frames.jsonl      crash recovery journal
pitches/<id>/sam-progress.jsonl  resumable SAM suggestions
pitches/<id>/labels.json       boxes, source, warnings, review decisions
frame-suggestions/*.json       measured candidates for fast confidence retries
exports/<batch>/data.yaml      ball-class YOLO dataset
exports/<batch>/pitch-export.json  frame and annotation provenance
training-batches/<id>.json     submitted pitch fingerprints, training run and outcome
```

Validation: unit fixtures cover gates, journal recovery, temporal gaps, split isolation, approved-only export and changed-frame rejection. Qt tests cover flagged-frame approval, saved reviews, stale recorder status, and the complete training handoff using a fixture process. Separate archived-gameplay checks exercise real SAM 3 and the current CUDA ball model. These checks do not establish live segmentation accuracy for every batting camera or guarantee labeling accuracy.

Single-frame suggestions use `pitch_worker.py suggest --keep-alive` and `pitch_suggest.py`. The first uncached frame loads the model; subsequent frames reuse that model and its cached text features. Only one suggestion model is resident. Changing engines, opening another project, starting batch processing, training or live vision, closing Apollo, or five minutes without a request releases the worker and GPU memory. Updated model files force a reload. Cancellation or errors also end the session.

The initial request is passed by file; subsequent newline-delimited stdin commands carry `command: suggest`, `request` and `cancel` paths inside the same project. `command: shutdown` or stdin EOF ends the session. Output records include a matching `request_id`; a completed request does not keep the UI busy. The project lock is held only during a request, so reviewing between requests remains available. Completion includes processing seconds, session PID and model load count for performance diagnosis.

Each request binds the pitch ID, original frame index and capture sequence. Only that pending row can change; approval, edits elsewhere, cancellation and concurrent changes are checked before saving. Cache keys include the original image hash, resolution, flight window, engine and model fingerprint. Predictions are cached at 1% and filtered at the requested confidence. Cached boxes are real measurements, never interpolations. No raw frames are deleted by this action.
