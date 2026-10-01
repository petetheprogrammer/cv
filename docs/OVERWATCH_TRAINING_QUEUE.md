# Overwatch dataset batch queue

The queue watches for explicitly selected Roboflow ZIP downloads and produces
one combined, separately saved model. It never selects the new model in Apollo.
The active batch configuration and review evidence live in
`artifacts/overwatch-red-blue-refresh`.

## Running and viewing progress

Use the desktop **Apollo Overwatch Training** shortcut created for this batch.
The progress terminal shows missing downloads, preparation, epochs, export, and
comparison. Closing the terminal leaves the background job running. Press **S**
to request a stop; existing models and completed checkpoints are preserved.

The underlying entry point is:

```powershell
tools/aim/start_queue.ps1 -Config <config.json> -QueueDirectory <queue-folder>
```

`-WatchOnly` opens progress without launching a worker. `-NoWindow` launches the
background worker without a progress terminal. For a read-only ZIP discovery
check, use the training environment's Python:

```powershell
.deps/ApolloTraining/Scripts/python.exe tools/aim/training_queue.py --config <config.json> --queue-dir <queue-folder> --check
```

## Order of work

1. Wait until all configured project/version ZIPs are present and unchanged for
   20 seconds. Browser partial downloads are ignored. Match embedded metadata,
   never the ZIP filename. Select only one export of each project/version.
2. Import into separate staging directories. Convert OBB rectangles to enclosing
   ordinary detection boxes if needed. Require exact reviewed class mappings.
3. Apply orientation and color/annotation checks. Preserve per-image reasons and
   original ZIPs. Unknown classes, mismatched versions, or insufficient usable
   data stop the queue with an audit, rather than silently guessing labels.
4. Exclude additions matching previously downloaded/exposed image bytes,
   decoded pixels, or original Roboflow frame identities. Exclude groups that
   cross train/validation/test splits. Replay the current compatible dataset
   once, with separate counts for old data and new contributions.
5. Pause Apollo vision through its normal Stop Vision control, then fine-tune
   from the recorded checkpoint using CUDA, two data-loader workers, bounded
   CPU threads, 640-pixel input, batch 16, and AdamW at 0.0005. The default batch
   runs up to 100 epochs, with early stopping after 20 epochs without validation
   improvement. Hue/channel swaps and mosaic are disabled for this color job.
6. Export `training/weights/best.pt`, `overwatch-red-blue.onnx`, and Apollo's
   `overwatch-red-blue.json`. Compare old and new models on protected test data
   at the same confidence threshold. Save reports alongside the model.

## Receipts and limits

`queue-status.json` reports current state. `prepared.json` links the immutable
combination, per-source counts, and `batch-audit.json[l]`. Each run also includes
training receipts, original frame identities, inherited exposures, actual
augmentation settings, metrics, and comparison reports. Images are not stored
inside model weights; these receipts document what was supplied to training.

Exact identity checks do not prove that crops, re-encoded images, or nearby
frames come from independent matches. Color checks can be confused by effects
and map colors; they are a quality filter, not proof that annotations are
complete. Provider train/test splits may contain nearby frames. Validate the
result on fresh recordings with the user's actual red/blue settings before
equipping it. Both teams are detection classes; only `enemy` is an aim target.

Adding permissively licensed data does not erase the starting model's dataset
or software license history. The current ancestry includes a noncommercial
dataset; consult the recorded sources before distributing models commercially.

## Interruptions

The job prevents automatic sleep while its queue process is alive, without
changing persistent Windows power settings. Keep the PC running. A duplicate
launch cannot obtain the queue's OS lock. Preparation and completed-training
comparison stages can resume with unchanged configuration even if ZIPs move.
Partial training runs are preserved and never overwritten automatically.
Changing a frozen configuration requires a new queue directory. A deliberate
stop leaves `cancel.request`; remove it only when intentionally restarting.

## Verification

The relevant unit suites are `batch_data`, `training_queue`, `training_color`,
`team_comparison`, and `model_data`. They cover malformed/OBB input, source
identity, color checks, cross-split exposure, immutable replay, actual Windows
locking, cancellation, receipts, matching metrics, and augmentation arguments.
They do not substitute for a completed GPU training run or fresh gameplay tests.
