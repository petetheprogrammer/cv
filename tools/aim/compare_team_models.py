"""Compare two local Apollo team detectors on protected test images, without device I/O.

Runs raw CUDA model predictions only: no Apollo settings, color filter, target
tracking, controller, or Titan output. Verified team classes and stretch remain
the default contract. Explicit flags allow a legacy target-only baseline and
receipt-verified letterbox preprocessing. Receipts bind both checkpoints and
exposure inventories.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
import os
from pathlib import Path
import time


ALIASES = {
    'ally': 'ally', 'allies': 'ally', 'teammate': 'ally', 'teammates': 'ally',
    'friend': 'ally', 'friends': 'ally', 'friendly': 'ally', 'friendlies': 'ally',
    'enemy': 'enemy', 'enemies': 'enemy',
}


def named_classes(value):
    if isinstance(value, dict):
        try:
            pairs = {int(key): name for key, name in value.items()}
        except (ValueError, TypeError) as error:
            raise ValueError('Class IDs must be contiguous integers') from error
        if len(pairs) != len(value) or set(pairs) != set(range(len(pairs))):
            raise ValueError('Class IDs must be contiguous integers')
        value = [pairs[index] for index in range(len(pairs))]
    if not isinstance(value, list) or not value or any(not isinstance(name, str) or not name.strip() for name in value):
        raise ValueError('Expected nonempty named model classes')
    if len(set(value)) != len(value):
        raise ValueError('Class names must be unique')
    return value


def canonical_names(value):
    value = named_classes(value)
    names = [ALIASES.get(name.strip().casefold(), '') for name in value]
    if len(names) != 2 or set(names) != {'ally', 'enemy'}:
        raise ValueError('Comparison requires exactly one ally and one enemy body class')
    return names


def prediction_names(value, target_class=None):
    """Explicit legacy target attempts are not inferred enemy classifications."""
    if target_class is None:
        return canonical_names(value)
    names = named_classes(value)
    if target_class not in names:
        raise ValueError(f'Explicit baseline target class is absent: {target_class}')
    return ['enemy' if name == target_class else None for name in names]


def parse_labels(text, names, width, height):
    """Map YOLO normalized labels to the actual prediction canvas dimensions."""
    names = canonical_names(names)
    if width <= 0 or height <= 0:
        raise ValueError('Image dimensions must be positive')
    labels = []
    seen = {}
    duplicate_labels = 0
    for line_number, line in enumerate(text.splitlines(), 1):
        if not line.strip():
            continue
        try:
            row = [float(value) for value in line.split()]
            if len(row) != 5 or not all(math.isfinite(value) for value in row):
                raise ValueError()
            cls, x, y, w, h = row
            if cls != int(cls) or not 0 <= int(cls) < len(names) or not (0 < w <= 1 and 0 < h <= 1):
                raise ValueError()
            box = (x-w/2, y-h/2, x+w/2, y+h/2)
            if min(box) < -1e-6 or max(box) > 1+1e-6:
                raise ValueError()
            box = tuple(max(0., min(1., value)) for value in box)
        except (ValueError, OverflowError) as error:
            raise ValueError(f'Invalid detection label at line {line_number}') from error
        name = names[int(cls)]
        if box in seen:
            if seen[box] != name:
                raise ValueError(f'Conflicting team labels at line {line_number}')
            duplicate_labels += 1
            continue
        seen[box] = name
        labels.append((name, (box[0]*width, box[1]*height, box[2]*width, box[3]*height)))
    return labels, duplicate_labels


def box_iou(first, second):
    intersection = max(0., min(first[2], second[2])-max(first[0], second[0])) * \
                   max(0., min(first[3], second[3])-max(first[1], second[1]))
    first_area = max(0., first[2]-first[0])*max(0., first[3]-first[1])
    second_area = max(0., second[2]-second[0])*max(0., second[3]-second[1])
    return intersection/max(1e-12, first_area+second_area-intersection)


def match_predictions(rows, truth, model_names, confidence=.29, match_iou=.5, *, target_class=None):
    """Confidence-ordered, one-to-one matching of enemy predictions to truth."""
    names = prediction_names(model_names, target_class)
    counts = Counter(enemy_predictions=0, ally_predictions=0, matched_enemy=0,
                     matched_ally=0, unmatched=0, duplicate_predictions=0)
    predictions = []
    for row in rows:
        if len(row) != 6 or not all(math.isfinite(float(value)) for value in row):
            raise ValueError('Model returned an invalid prediction row')
        x1, y1, x2, y2, score, class_id = map(float, row)
        if class_id != int(class_id) or not 0 <= int(class_id) < len(names) or not 0 <= score <= 1 or x2 <= x1 or y2 <= y1:
            raise ValueError('Model returned an invalid box or class ID')
        if score < confidence:
            continue
        if names[int(class_id)] is None:
            counts['ignored_predictions'] += 1
        elif names[int(class_id)] == 'ally':
            counts['ally_predictions'] += 1
        else:
            counts['enemy_predictions'] += 1
            predictions.append((score, (x1, y1, x2, y2)))
    matched = set()
    for _, box in sorted(predictions, key=lambda prediction: prediction[0], reverse=True):
        overlaps = [(box_iou(box, target), index) for index, (_, target) in enumerate(truth)]
        eligible = [(score, index) for score, index in overlaps if score >= match_iou and index not in matched]
        if eligible:
            _, index = max(eligible)
            matched.add(index)
            counts['matched_enemy' if truth[index][0] == 'enemy' else 'matched_ally'] += 1
        elif any(score >= match_iou for score, _ in overlaps):
            counts['duplicate_predictions'] += 1
        else:
            counts['unmatched'] += 1
    counts['unique_enemies_found'] = counts['matched_enemy']
    counts['unique_allies_called_enemy'] = counts['matched_ally']
    # Allies, duplicates, and unmatched boxes are all enemy-class false positives.
    counts['false_positive_enemy_predictions'] = counts['enemy_predictions']-counts['matched_enemy']
    return dict(counts)


def check_cancel(path):
    if path and path.exists():
        raise InterruptedError('Model comparison cancelled; models and Apollo settings are unchanged.')


def digest(path, cancel=None):
    result = hashlib.sha256()
    with Path(path).open('rb') as stream:
        while block := stream.read(1024*1024):
            check_cancel(cancel)
            result.update(block)
    return result.hexdigest()


def atomic_json(path, value):
    path = Path(path)
    temporary = path.with_name(path.name+f'.{os.getpid()}.tmp')
    payload = json.dumps(value, indent=2)
    for attempt in range(4):
        try:
            temporary.write_text(payload, encoding='utf-8')
            temporary.replace(path)
            return
        except PermissionError:
            if attempt == 3:
                raise
            time.sleep(.01*(attempt+1))


def read_contract(checkpoint, cancel=None, *, baseline_target_class=None, allow_letterbox=False):
    checkpoint = Path(checkpoint).resolve(strict=True)
    if checkpoint.parent.name != 'weights' or checkpoint.parent.parent.name != 'training':
        raise ValueError('Choose an Apollo training/weights checkpoint with its bound receipt')
    run = checkpoint.parent.parent.parent
    receipt = json.loads((run/'training-receipt.json').read_text(encoding='utf-8-sig'))
    checksum = digest(checkpoint, cancel)
    if receipt.get('checkpoint_hashes', {}).get(checkpoint.name) != checksum:
        raise ValueError(f'Checkpoint does not match its training receipt: {checkpoint}')
    names = named_classes(receipt.get('classes')) if baseline_target_class is not None else canonical_names(receipt.get('classes'))
    prediction_names(names, baseline_target_class)
    manifest = json.loads((run/(receipt['model_name']+'.json')).read_text(encoding='utf-8-sig'))
    size = receipt.get('input_size')
    if not isinstance(size, int) or size not in (320, 416, 512, 640, 800, 960):
        raise ValueError('Invalid model input dimensions in receipt')
    preprocessing = receipt.get('preprocessing')
    allowed_preprocessing = ('stretch', 'letterbox') if allow_letterbox else ('stretch',)
    if preprocessing not in allowed_preprocessing or manifest.get('preprocessing') != preprocessing:
        raise ValueError('Receipt and manifest must agree on verified stretch or letterbox preprocessing'
                         if allow_letterbox else 'This comparison requires verified stretch preprocessing for both models')
    manifest_names = named_classes(manifest.get('classes')) if baseline_target_class is not None else canonical_names(manifest.get('classes'))
    if manifest.get('schema') != 'apollo.aim-model/1' or manifest_names != names or manifest.get('input_size') != size:
        raise ValueError('Model manifest and training receipt disagree')
    if not receipt.get('model_sha256') or manifest.get('sha256') != receipt['model_sha256']:
        raise ValueError('Model manifest is not bound to the training receipt')
    targets = [baseline_target_class] if baseline_target_class is not None else ['enemy']
    if manifest.get('target_classes') != targets or receipt.get('target_classes') != targets:
        if baseline_target_class is not None:
            raise ValueError('Explicit baseline target must match the sole target in its manifest and receipt')
        raise ValueError('Only enemy-targeting team models can be compared')
    exposure = run/'training-exposure.jsonl'
    expected = receipt.get('model_data', {}).get('exposure_sha256')
    if not expected or digest(exposure, cancel) != expected:
        raise ValueError('Protected comparison requires the verified training exposure inventory')
    contract = {'checkpoint': str(checkpoint), 'sha256': checksum, 'classes': names,
                'preprocessing': preprocessing, 'input_size': size, 'exposure': str(exposure)}
    if baseline_target_class is not None:
        contract.update(baseline_target_class=baseline_target_class, team_classification_supported=False,
                        target_mapping={name: 'enemy_target_attempt' if name == baseline_target_class else 'ignored' for name in names},
                        prediction_semantics='Target-only baseline: every selected-class prediction is a target attempt. It cannot distinguish allies from enemies; ally predictions of other classes are not credited as team classification.')
    return contract


def prediction_canvas(frame, contract, cv2):
    """Predict/score in the same coordinate system, preserving trained resizing."""
    if contract['preprocessing'] == 'letterbox':
        # Ultralytics rect=False letterboxes to imgsz and returns boxes mapped
        # back to the original source dimensions; truth uses those dimensions.
        return frame
    size = contract['input_size']
    return cv2.resize(frame, (size, size), interpolation=cv2.INTER_LINEAR)


def exposure_keys(contracts, cancel=None):
    keys = {'sha256': set(), 'pixels_sha256': set(), 'roboflow_frame': set()}
    for path in dict.fromkeys(contract['exposure'] for contract in contracts):
        with Path(path).open(encoding='utf-8') as stream:
            for line in stream:
                check_cancel(cancel)
                if not line.strip():
                    continue
                record = json.loads(line)
                if record.get('split') not in ('train', 'val', 'valid'):
                    continue
                for key in keys:
                    if record.get(key):
                        keys[key].add(record[key])
    return keys


def audit_test_images(data, protected, cv2, np, cancel, progress):
    import yaml
    metadata = yaml.safe_load(data.read_text(encoding='utf-8-sig'))
    if not isinstance(metadata, dict):
        raise ValueError('Expected local YOLO dataset metadata')
    names = canonical_names(metadata.get('names'))
    root = Path(metadata.get('path') or data.parent)
    if not root.is_absolute():
        root = data.parent/root
    def split_path(name):
        value = metadata.get(name)
        if not isinstance(value, str) or not value or '://' in value:
            raise ValueError(f'An explicit local {name} image directory is required')
        path = Path(value)
        return (path if path.is_absolute() else root/path).resolve(strict=True)
    directory = split_path('test')
    if not directory.is_dir() or directory.name.casefold() != 'images':
        raise ValueError('Test split must be an images directory with sibling labels')
    for name in ('train', 'val'):
        if metadata.get(name) and split_path(name) == directory:
            raise ValueError('Test split cannot be the training or validation directory')
    images = sorted(path for path in directory.iterdir() if path.is_file() and path.suffix.lower() in ('.jpg', '.jpeg', '.png'))
    valid, excluded, duplicates = [], [], []
    seen = {'sha256': set(), 'pixels_sha256': set(), 'roboflow_frame': set()}
    totals = Counter(ally=0, enemy=0)
    for index, path in enumerate(images):
        check_cancel(cancel)
        progress('checking_test', images=index, total=len(images))
        try:
            encoded = path.read_bytes()
            frame = cv2.imdecode(np.frombuffer(encoded, np.uint8), cv2.IMREAD_COLOR)
            if frame is None:
                raise ValueError('Cannot decode image')
            label_path = directory.parent/'labels'/(path.stem+'.txt')
            label_text = label_path.read_text(encoding='utf-8-sig')
            truth, duplicate_labels = parse_labels(label_text, names, frame.shape[1], frame.shape[0])
            identity = {'sha256': hashlib.sha256(encoded).hexdigest(),
                        'pixels_sha256': hashlib.sha256(str(frame.shape).encode()+frame.tobytes()).hexdigest(),
                        'roboflow_frame': path.stem.split('.rf.')[0].casefold() if '.rf.' in path.stem else ''}
            overlap = [key for key, value in identity.items() if value and value in protected[key]]
            if overlap:
                excluded.append({'image': str(path), 'kind': 'training_overlap', 'identity': overlap})
                continue
            repeated = [key for key, value in identity.items() if value and value in seen[key]]
            if repeated:
                excluded.append({'image': str(path), 'kind': 'duplicate_test_image', 'identity': repeated})
                continue
            for key, value in identity.items():
                if value:
                    seen[key].add(value)
            if duplicate_labels:
                duplicates.append({'image': str(path), 'duplicate_labels_removed': duplicate_labels})
            valid.append({'path': str(path), 'labels': label_text, **identity})
            totals.update(name for name, _ in truth)
        except (OSError, UnicodeError, ValueError) as error:
            excluded.append({'image': str(path), 'kind': 'invalid_image_or_labels', 'error': str(error)})
    if not valid or not totals['ally'] or not totals['enemy']:
        raise ValueError(f'Protected test images must contain both teams; eligible counts: {dict(totals)}')
    return names, valid, totals, {'source_images': len(images), 'eligible_images': len(valid),
                                 'exclusions': excluded, 'duplicate_labels': duplicates}


def compare(args, progress):
    os.environ['OMP_NUM_THREADS'] = '2'
    os.environ['MKL_NUM_THREADS'] = '2'
    os.environ['YOLO_AUTOINSTALL'] = 'false'
    import cv2
    import numpy as np
    import torch
    from ultralytics import YOLO
    cv2.setNumThreads(2)
    torch.set_num_threads(2)
    torch.set_num_interop_threads(2)
    if not torch.cuda.is_available():
        raise RuntimeError('CUDA is required for this comparison')
    check_cancel(args.cancel)
    contracts = {'previous': read_contract(args.parent, args.cancel, baseline_target_class=getattr(args, 'baseline_target_class', None),
                                          allow_letterbox=getattr(args, 'allow_letterbox', False)),
                 'new': read_contract(args.run/'training/weights/best.pt', args.cancel, allow_letterbox=getattr(args, 'allow_letterbox', False))}
    protected = exposure_keys(contracts.values(), args.cancel)
    names, images, totals, audit = audit_test_images(args.data, protected, cv2, np, args.cancel, progress)
    results = {}
    for title, contract in contracts.items():
        check_cancel(args.cancel)
        model = YOLO(contract['checkpoint'])
        model_names = named_classes(model.names) if contract.get('baseline_target_class') is not None else canonical_names(model.names)
        if model_names != contract['classes'] or model.task != 'detect':
            raise ValueError(f'{title} checkpoint classes/task disagree with its receipt')
        counts = Counter()
        size = contract['input_size']
        try:
            for index, sample in enumerate(images):
                check_cancel(args.cancel)
                progress('comparing', model=title, images=index, total=len(images))
                # Each model keeps its verified training preprocessing. Truth
                # and returned prediction boxes share this canvas's dimensions.
                frame = cv2.imread(sample['path'], cv2.IMREAD_COLOR)
                if frame is None:
                    raise ValueError(f'Image became unreadable after audit: {sample["path"]}')
                pixels = hashlib.sha256(str(frame.shape).encode()+frame.tobytes()).hexdigest()
                if pixels != sample['pixels_sha256']:
                    raise ValueError(f'Image changed after audit: {sample["path"]}')
                canvas = prediction_canvas(frame, contract, cv2)
                result = model.predict(source=canvas, device=0, imgsz=size, batch=1, rect=False,
                                       conf=args.confidence, iou=.45, max_det=300, verbose=False)[0]
                rows = result.boxes.data.detach().cpu().tolist()
                truth, _ = parse_labels(sample['labels'], names, canvas.shape[1], canvas.shape[0])
                counts.update(match_predictions(rows, truth, contract['classes'], args.confidence,
                                               target_class=contract.get('baseline_target_class')))
                check_cancel(args.cancel)
            results[title] = {key: value for key, value in contract.items() if key != 'exposure'}
            results[title].setdefault('team_classification_supported', True)
            results[title].update(counts)
            results[title].update(total_enemies=totals['enemy'], total_allies=totals['ally'],
                                  enemy_recall_at_iou_50=counts['unique_enemies_found']/totals['enemy'],
                                  ally_false_target_rate=counts['unique_allies_called_enemy']/totals['ally'])
        finally:
            del model
            torch.cuda.empty_cache()
    return {'schema': 'apollo.team-model-comparison/2', 'images': len(images),
            'confidence': args.confidence, 'nms_iou': .45, 'match_iou': .5,
            'dataset': str(args.data.resolve()), 'dataset_classes': names,
            'preprocessing': 'Each verified model keeps its trained preprocessing: explicit INTER_LINEAR stretch, or explicitly allowed letterbox with rect=False. Labels and predictions share the returned box coordinate system.',
            'matching': 'Confidence-ordered one-to-one IoU matching; duplicate enemy predictions are false positives, never extra unique hits.',
            'protection': 'Exact bytes, decoded pixels and Roboflow frame identity checked against both models\' verified train/validation exposure; test duplicates excluded.',
            'audit': audit, 'results': results,
            'limitations': 'Raw detector predictions only; no color filter, tracking, Apollo settings, or Titan output. An explicitly mapped baseline scores its selected-class target attempts, not enemy classification; ignored classes receive no ally-detection credit. Enemy recall and ally false-target rates compare target behavior on the same images, not equivalent team-classification heads. Excludes malformed examples separately. Unknown annotation mistakes and related video frames can remain; a small test split is not a gameplay accuracy guarantee.'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run', type=Path, required=True)
    parser.add_argument('--parent', type=Path, required=True)
    parser.add_argument('--data', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--confidence', type=float, default=.29)
    parser.add_argument('--baseline-target-class', help='Opt in to a target-only legacy baseline; exact sole target class from its bound receipt, e.g. Hero. Other classes are ignored. Does not imply team classification.')
    parser.add_argument('--allow-letterbox', action='store_true', help='Allow receipt-verified letterbox preprocessing for either model, preserving its trained resizing and scoring boxes in original-image coordinates.')
    parser.add_argument('--cancel', type=Path)
    args = parser.parse_args()
    if not math.isfinite(args.confidence) or not 0 < args.confidence < 1:
        parser.error('Confidence must be between zero and one')
    args.output = args.output.resolve()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    status_path = args.output.with_name(args.output.stem+'-status.json')
    started = time.monotonic()
    last = 0.
    def progress(state, **values):
        nonlocal last
        now = time.monotonic()
        if state not in ('complete', 'error', 'cancelled') and now-last < 1:
            return
        atomic_json(status_path, {'state': state, 'elapsed_seconds': now-started, **values})
        last = now
    try:
        progress('preparing')
        report = compare(args, progress)
        check_cancel(args.cancel)
        atomic_json(args.output, report)
        progress('complete', report=str(args.output), images=report['images'])
        print(json.dumps({'state': 'complete', 'report': str(args.output), 'images': report['images']}), flush=True)
        return 0
    except (Exception, KeyboardInterrupt) as error:
        state = 'cancelled' if isinstance(error, (InterruptedError, KeyboardInterrupt)) else 'error'
        progress(state, message=str(error))
        print(json.dumps({'state': state, 'message': str(error)}), flush=True)
        return 130 if state == 'cancelled' else 1


if __name__ == '__main__':
    raise SystemExit(main())
