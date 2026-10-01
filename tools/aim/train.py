"""Local, explicit YOLO detection training/export. No cloud jobs or Titan I/O.

Run in a separate training environment with CUDA PyTorch, ultralytics and onnx.
Use an extracted Roboflow YOLOv8 export. Runtime inference uses only ONNX Runtime.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sys
import os
import time
import re


def canonical_class(name):
    aliases = {'enemy': 'enemy', 'enemies': 'enemy', 'ally': 'ally', 'allies': 'ally',
               'friend': 'ally', 'friends': 'ally', 'friendly': 'ally', 'friendlies': 'ally'}
    return aliases.get(name.strip().lower(), name.strip())


def color_augmentation_options(preserve_team_colors):
    # Keep hue and channel order stable when red/blue carry team semantics.
    # This does not correct mislabeled images or guarantee team recognition.
    return {'hsv_h': 0.0, 'hsv_s': 0.2, 'hsv_v': 0.2, 'bgr': 0.0} if preserve_team_colors else {}


def resolved_augmentation_settings(trainer_args):
    # Record the resolved trainer configuration, not assumed library defaults.
    # close_mosaic explains the scheduled change during the final epochs.
    keys = ('hsv_h', 'hsv_s', 'hsv_v', 'bgr', 'degrees', 'translate', 'scale',
            'shear', 'perspective', 'flipud', 'fliplr', 'mosaic', 'close_mosaic',
            'mixup', 'cutmix', 'copy_paste', 'copy_paste_mode')
    return {key: getattr(trainer_args, key) for key in keys if hasattr(trainer_args, key)}


def write_status(output, value):
    payload = json.dumps(value, indent=2)
    # Windows readers/scanners can briefly deny replacement. Progress reporting
    # must never abort a GPU run; retain the previous complete JSON and retry.
    def replace(name):
        temporary = output / (name + '.tmp')
        for attempt in range(4):
            try:
                temporary.write_text(payload, encoding='utf-8')
                temporary.replace(output / name)
                return True
            except PermissionError:
                if attempt < 3:
                    time.sleep(.005 * (attempt + 1))
        return False
    # A separate terminal record survives even a permanently locked progress
    # file. Apollo checks it before status.json, including after a restart.
    final = value.get('state') in {'complete', 'error', 'cancelled'}
    recorded = replace('final-status.json') if final else False
    return replace('status.json') or recorded


def register_pitch_batches(exports, output, combination, started):
    # App-owned sibling tools only; never import code from a dataset.
    annotation = Path(__file__).resolve().parent.parent / 'annotation'
    sys.path.insert(0, str(annotation))
    from pitch_history import register_batch, finish_batch
    registered = []
    try:
        for data in exports:
            registered.append(register_batch(data, output, combination, started))
    except Exception:
        for path in registered:
            finish_batch(path, 'error', message='Another pitch batch could not be registered')
        raise
    return registered


def finish_pitch_batches(records, state, **details):
    if not records or state not in ('complete', 'error', 'cancelled'):
        return
    from pitch_history import finish_batch
    for path in records:
        try:
            finish_batch(path, state, **details)
        except (OSError, RuntimeError, ValueError) as exc:
            # The terminal run status also recovers the queue after a crash/lock.
            print(f'Batch history will recover from the saved training status: {exc}', file=sys.stderr)


def inspect_dataset(data_path, cancelled=lambda: False, *, require_validation=True):
    import yaml
    data_path = Path(data_path).resolve(strict=True)
    root = data_path.parent
    metadata = yaml.safe_load(data_path.read_text(encoding="utf-8-sig"))
    if not isinstance(metadata, dict):
        raise ValueError('Expected a YOLO dataset YAML with named classes')
    names = metadata.get("names")
    if isinstance(names, dict):
        if set(names) != set(range(len(names))):
            raise ValueError("Class IDs must be contiguous, starting at zero")
        names = [names[i] for i in range(len(names))]
    if not isinstance(names, list) or not 1 <= len(names) <= 256 or any(not isinstance(x, str) or not x or len(x)>100 for x in names):
        raise ValueError("Dataset requires named detection classes")
    original_names = list(names)
    names = [canonical_class(name) for name in names]
    if len(set(names)) != len(names):
        raise ValueError('This export needs numeric class merging before training')
    # Use only local export directories. Ignore download hooks and remote URLs.
    sanitized = {"path": str(root), "names": names}
    counts = {}
    for split in ("train", "val", "test"):
        directory = root / ("valid" if split == "val" else split) / "images"
        if split == 'val' and not directory.is_dir():
            directory = root / 'val' / 'images'
        if not directory.is_dir():
            if split == "test" or (split == 'val' and not require_validation):
                continue
            raise ValueError(f"Missing {split} images: {directory}. Training needs separate train/images and valid/images (or val/images) folders.")
        images = sorted(p for p in directory.iterdir() if p.suffix.lower() in {".jpg", ".jpeg", ".png"})
        if not images and split == "test" and not metadata.get("test"):
            continue
        if not images:
            if split == 'val' and not require_validation:
                continue
            if split == 'val':
                raise ValueError('No validation images. Add a separately reviewed clip as Validation and export again, or prepare a training/validation split before importing. Training has not started.')
            raise ValueError(f"{split} has no images")
        labels = directory.parent / "labels"
        if not labels.is_dir():
            raise ValueError(f"Missing {split} labels")
        for image in images:
            if cancelled():
                raise InterruptedError('Dataset import stopped')
            label = labels / (image.stem + ".txt")
            if not label.is_file():
                raise ValueError(f"Missing label file: {label.name}")
            for row in label.read_text().splitlines():
                values = row.split()
                if len(values) != 5:
                    raise ValueError("Expected detection boxes in class x y width height format")
                class_id = int(values[0])
                x, y, w, h = map(float, values[1:])
                if class_id < 0 or class_id >= len(names) or not (0 <= x <= 1 and 0 <= y <= 1 and 0 < w <= 1 and 0 < h <= 1):
                    raise ValueError(f"Invalid box in {label.name}")
        sanitized[split] = str(directory)
        counts[split] = len(images)
    return sanitized, original_names, counts, metadata


def prepare_dataset(data_path, destination, targets):
    import yaml
    sanitized, original_names, counts, _ = inspect_dataset(data_path)
    names = sanitized['names']
    if not targets or any(target not in names for target in targets):
        raise ValueError(f"Choose target classes explicitly from {names}")
    target = destination / "dataset.yaml"
    target.write_text(yaml.safe_dump(sanitized, sort_keys=False), encoding="utf-8")
    (destination / 'class-map.json').write_text(json.dumps([
        {'id': index, 'source': old, 'canonical': new}
        for index, (old, new) in enumerate(zip(original_names, names))], indent=2), encoding='utf-8')
    return target, names, counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--target-class", action="append", required=True)
    parser.add_argument("--weights", default="yolov8n.pt")
    parser.add_argument("--epochs", type=int, default=60)
    parser.add_argument("--patience", type=int, default=15, help="Early stopping patience; 0 runs all requested epochs")
    parser.add_argument("--optimizer", choices=("auto", "AdamW", "SGD"), default="auto")
    parser.add_argument("--learning-rate", type=float, default=0.01)
    parser.add_argument("--size", type=int, default=640)
    parser.add_argument("--batch", type=int, default=8)
    parser.add_argument("--mosaic", type=float, default=1.0)
    parser.add_argument('--preserve-team-colors', action='store_true',
                        help='Disable hue/channel swaps and limit saturation/brightness jitter for color-based team labels')
    parser.add_argument("--preprocessing", choices=("letterbox", "stretch"), default="letterbox",
                        help="Live-frame resize matching the source export preprocessing")
    parser.add_argument("--inspect-only", action="store_true")
    parser.add_argument('--model-name', default='overwatch')
    parser.add_argument('--cancel', type=Path, help='Cooperative stop request file')
    parser.add_argument('--workers', type=int, default=0)
    parser.add_argument('--combination', type=Path, help='Reviewed combination.json from Dataset Studio')
    parser.add_argument('--reset-classifier', action='store_true',
                        help='Transfer features with fresh class outputs; requires an explicit reviewed parent recipe')
    parser.add_argument('--pitch-batch', action='append', type=Path, default=[], help='Approved pitch export included as new data in this run')
    args = parser.parse_args()
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_-]{0,63}', args.model_name):
        parser.error('Model name must use letters, digits, hyphens or underscores (up to 64 characters)')
    if not 0 <= args.workers <= 16:
        parser.error('Workers must be between 0 and 16')
    if not 0 <= args.patience <= 1000 or not 0 < args.learning_rate <= 0.1:
        parser.error("Invalid patience or learning rate")
    if not 0 <= args.mosaic <= 1 or not 1 <= args.epochs <= 1000 or not 1 <= args.batch <= 64 or args.size not in (320, 416, 512, 640, 800, 960):
        parser.error("Invalid epochs, batch or input size")
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    started = time.time()
    pitch_batches = []
    def status(state, **value):
        write_status(output, {'state': state, 'pid': os.getpid(), 'epochs': args.epochs,
            'started_unix': started, 'elapsed_seconds': time.time()-started, **value})
        finish_pitch_batches(pitch_batches, state, **{key: value[key] for key in ('manifest', 'message') if key in value})
    def cancelled():
        return bool(args.cancel and args.cancel.exists())
    def check_cancel():
        if cancelled():
            raise InterruptedError('Training stopped. Completed checkpoints are kept.')
    status('preparing')
    # Persist failures even if the UI is closed or the machine restarts later.
    def record_failure(exc_type, exc, tb):
        try:
            status('cancelled' if issubclass(exc_type, InterruptedError) else 'error', message=str(exc))
        except OSError as report_error:
            print(f'Could not save failure status: {report_error}', file=sys.stderr)
        sys.__excepthook__(exc_type, exc, tb)
    sys.excepthook = record_failure
    check_cancel()
    dataset, names, counts = prepare_dataset(args.data, output, args.target_class)
    import yaml
    source_metadata = yaml.safe_load(args.data.read_text(encoding="utf-8-sig"))
    dataset_sources = source_metadata.get("apollo_sources", [source_metadata.get("roboflow", {})])
    initial_weights = Path(args.weights).resolve()
    initial_hash = hashlib.sha256(initial_weights.read_bytes()).hexdigest() if initial_weights.is_file() else None
    evidence = {"dataset": str(args.data.resolve()), "classes": names, "target_classes": args.target_class,
                "images": counts, "dataset_sources": dataset_sources,
                "dataset_url": dataset_sources[0].get("url", "") if len(dataset_sources)==1 else "",
                "epochs": args.epochs, "input_size": args.size, "batch": args.batch, "seed": 0, "mosaic": args.mosaic,
                "preprocessing": args.preprocessing, "patience": args.patience, "optimizer": args.optimizer,
                "learning_rate": args.learning_rate, "initial_weights": str(initial_weights), "initial_weights_sha256": initial_hash,
                "model_name": args.model_name, "workers": args.workers,
                "reset_classifier": args.reset_classifier,
                "preserve_team_colors": args.preserve_team_colors,
                "color_augmentation_overrides": color_augmentation_options(args.preserve_team_colors)}
    from lineage import record_training_data
    evidence['model_data'] = record_training_data(args.data, output, args.weights, args.combination, cancelled)
    (output / "dataset-inspection.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
    print(json.dumps(evidence, indent=2))
    if args.inspect_only:
        return
    check_cancel()
    if args.pitch_batch:
        pitch_batches = register_pitch_batches(args.pitch_batch, output, args.combination, started)
    os.environ.setdefault('YOLO_CONFIG_DIR', str(output / 'ultralytics-settings'))
    Path(os.environ['YOLO_CONFIG_DIR']).mkdir(parents=True, exist_ok=True)
    os.environ['YOLO_AUTOINSTALL'] = 'false'
    import torch
    import ultralytics
    from ultralytics import YOLO
    if not torch.cuda.is_available():
        raise RuntimeError("CUDA PyTorch is required in the training environment")
    ultralytics.settings.update({'sync': False})
    model = YOLO(args.weights)
    from model_formats import output_contract, validate_export
    contract = output_contract(model)
    from lineage import digest as file_digest
    if initial_weights.is_file():
        evidence['initial_weights_sha256'] = file_digest(initial_weights)
    evidence['output'] = contract
    evidence['architecture'] = str(model.model.yaml.get('yaml_file', Path(args.weights).name))
    (output / 'dataset-inspection.json').write_text(json.dumps(evidence, indent=2), encoding='utf-8')
    from class_transfer import validate_class_transfer
    recipe = json.loads(args.combination.read_text(encoding='utf-8-sig')) if args.combination else {}
    parent_names = [canonical_class(model.names[i]) for i in range(len(model.names))]
    validate_class_transfer(parent_names, names, args.reset_classifier,
                            bool(evidence['model_data']['parent']), recipe.get('classifier_policy'))
    training_options = color_augmentation_options(args.preserve_team_colors)
    if args.reset_classifier:
        from class_transfer import class_reset_trainer
        training_options['trainer'] = class_reset_trainer()
    status('starting', gpu=torch.cuda.get_device_name(0))
    batch_number = 0
    last_update = 0.
    epoch_started = time.monotonic()
    def epoch_start(trainer):
        nonlocal batch_number, epoch_started
        check_cancel()
        batch_number = 0
        epoch_started = time.monotonic()
    def batch_end(trainer):
        nonlocal batch_number, last_update
        # Cancel promptly after a batch; preserve completed epoch checkpoints.
        check_cancel()
        batch_number += 1
        if time.monotonic()-last_update >= .5:
            last_update = time.monotonic()
            status('training', epoch=trainer.epoch+1, completed_epochs=trainer.epoch,
                batch=batch_number, batches=len(trainer.train_loader), gpu=torch.cuda.get_device_name(0),
                batch_size=trainer.train_loader.batch_size, workers=trainer.train_loader.num_workers,
                images_per_second=min(batch_number*trainer.train_loader.batch_size, len(trainer.train_loader.dataset))/max(.001,time.monotonic()-epoch_started),
                gpu_memory_gib=torch.cuda.memory_reserved()/1024**3)
    def progress(trainer):
        completed = trainer.epoch + 1
        status('training', epoch=completed, completed_epochs=completed,
            eta_seconds=(time.time()-started)/completed*max(0, trainer.epochs-completed),
            metrics={str(k): float(v) for k, v in trainer.metrics.items()},
            checkpoint_directory=str(trainer.save_dir / 'weights'), gpu=torch.cuda.get_device_name(0),
            batch_size=trainer.train_loader.batch_size, workers=trainer.train_loader.num_workers)
        check_cancel()
    model.add_callback('on_train_epoch_start', epoch_start)
    model.add_callback('on_train_batch_end', batch_end)
    model.add_callback('on_fit_epoch_end', progress)
    model.train(data=str(dataset), epochs=args.epochs, imgsz=args.size, batch=args.batch, device=0,
                workers=args.workers, seed=0, deterministic=True, project=str(output), name="training",
                exist_ok=False, cache=False, patience=args.patience, plots=True, mosaic=args.mosaic,
                optimizer=args.optimizer, lr0=args.learning_rate,
                warmup_bias_lr=0.0 if args.optimizer=="AdamW" else 0.1,
                **training_options)
    evidence['augmentation_settings'] = resolved_augmentation_settings(model.trainer.args)
    (output / 'dataset-inspection.json').write_text(json.dumps(evidence, indent=2), encoding='utf-8')
    check_cancel()
    status('evaluating')
    trained = YOLO(str(output / "training/weights/best.pt"))
    trained.add_callback('on_val_batch_end', lambda _: check_cancel())
    metrics = trained.val(data=str(dataset), split="test" if "test" in counts else "val", device=0,
                          imgsz=args.size, batch=args.batch, workers=args.workers, project=str(output), name="evaluation")
    check_cancel()
    status('exporting')
    exported = Path(trained.export(format="onnx", imgsz=args.size, batch=1, dynamic=False, half=False,
                                  simplify=False, nms=False, opset=17, device=0))
    contract = output_contract(trained)
    evidence['output_shape'] = validate_export(exported, contract, len(names), args.size)
    check_cancel()
    model_path = output / (args.model_name + ".onnx")
    shutil.copyfile(exported, model_path)
    with model_path.open("rb") as stream:
        digest = hashlib.file_digest(stream, "sha256").hexdigest()
    manifest = {"schema": "apollo.aim-model/1", "model": model_path.name, "sha256": digest,
                "output": contract, "architecture": evidence['architecture'], "input_size": args.size, "classes": names, "preprocessing": args.preprocessing,
                "target_classes": args.target_class, "dataset_url": evidence["dataset_url"], "dataset_sources": dataset_sources,
                "training_receipt": "training-receipt.json", "model_version": evidence['model_data']['version']}
    manifest_path = output / (args.model_name + '.json')
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    evidence.update(torch=torch.__version__, ultralytics=ultralytics.__version__, python=sys.version,
                    gpu=torch.cuda.get_device_name(0), metrics=metrics.results_dict, model_sha256=digest)
    if args.reset_classifier:
        evidence['class_transfer'] = json.loads((output/'class-transfer.json').read_text(encoding='utf-8'))
    from lineage import digest as file_digest
    evidence['checkpoint_hashes'] = {p.name: file_digest(p) for p in (output / 'training/weights').glob('*.pt')}
    (output / "training-receipt.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")
    status('complete', model=str(model_path), manifest=str(manifest_path), metrics=metrics.results_dict)


if __name__ == "__main__":
    main()
