"""Local model history and immutable dataset combinations for Dataset Studio.

Receipts describe training inputs; weights do not contain recoverable images.
This module never loads a checkpoint or starts a GPU training job.
"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import shutil
import tempfile
import uuid

from train import inspect_dataset


def digest(path):
    with Path(path).open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def read_json(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))


def write_json(path, value):
    Path(path).write_text(json.dumps(value, indent=2), encoding='utf-8')


def check_cancel(cancelled):
    if cancelled():
        raise InterruptedError('Data preparation stopped. Existing models and datasets are unchanged.')


def describe_dataset(data, cancelled=lambda: False, *, require_validation=True):
    clean, original, counts, metadata = inspect_dataset(data, cancelled, require_validation=require_validation)
    provenance = metadata.get('apollo_sources') or [metadata.get('roboflow', {})]
    names = []
    for source in provenance:
        if isinstance(source, dict) and source.get('project'):
            names.append(str(source['project']) + (f" · v{source['version']}" if 'version' in source else ''))
    imported = Path(data).parent / 'apollo-import.json'
    origin = read_json(imported) if imported.is_file() else {}
    title = metadata.get('apollo_name') or ' + '.join(dict.fromkeys(names)) or origin.get('name') or Path(data).parent.name
    return {'data': str(Path(data).resolve()), 'name': str(title),
            'classes': clean['names'], 'source_classes': original, 'images': counts,
            'provenance': provenance, 'imported_from': origin.get('source', ''),
            'components': metadata.get('apollo_components', [])}


def inspect_model(source, cancelled=lambda: False):
    source = Path(source).resolve(strict=True)
    if source.is_dir():
        checkpoint = source / 'training/weights/best.pt'
    elif source.suffix.lower() == '.pt':
        checkpoint = source
    elif source.suffix.lower() == '.json':
        checkpoint = source.parent / 'training/weights/best.pt'
    else:
        raise ValueError('Choose an Apollo run folder, its model JSON, or a .pt checkpoint.')
    if not checkpoint.is_file():
        raise ValueError('The best.pt checkpoint is missing. Choose a run with training/weights/best.pt, or select the .pt file directly.')
    check_cancel(cancelled)
    checksum = digest(checkpoint)
    run = checkpoint.parent.parent.parent
    canonical = checkpoint.name in {'best.pt', 'last.pt'} and checkpoint.parent.name == 'weights' and checkpoint.parent.parent.name == 'training'
    receipt_path = run / 'training-receipt.json' if canonical else checkpoint.parent / 'training-receipt.json'
    receipt = read_json(receipt_path) if receipt_path.is_file() else {}
    # New receipts bind the history to a checkpoint. Legacy records can only be
    # associated with their original best.pt location, not arbitrary nearby files.
    expected = receipt.get('checkpoint_hashes', {}).get(checkpoint.name)
    known = bool(receipt) and (expected == checksum if expected else canonical and checkpoint.name == 'best.pt')
    history = receipt.get('model_data', {}) if known else {}
    result = {'checkpoint': str(checkpoint), 'sha256': checksum, 'run': str(run if canonical else checkpoint.parent),
              'name': receipt.get('model_name', checkpoint.stem) if known else checkpoint.stem,
              'history': 'verified' if known and expected else 'legacy' if known else 'unknown',
              'version': history.get('version', 1) if known else 0,
              'classes': receipt.get('classes', []) if known else [],
              'images': receipt.get('images', {}) if known else {},
              'sources': history.get('sources', receipt.get('dataset_sources', [])) if known else [],
              'ancestors': history.get('ancestors', []) if known else [],
              'input_size': receipt.get('input_size', 640) if known else 640,
              'preprocessing': receipt.get('preprocessing', 'letterbox') if known else 'letterbox',
              'target_classes': receipt.get('target_classes', []) if known else [],
              'inventory': str(receipt_path.parent / 'dataset-inventory.jsonl') if history.get('inventory_sha256') else '',
              'inventory_sha256': history.get('inventory_sha256', ''),
              'exposure': str(receipt_path.parent / 'training-exposure.jsonl') if history.get('exposure_sha256') else '',
              'exposure_sha256': history.get('exposure_sha256', ''),
              'original': None}
    if known:
        original = receipt.get('dataset', '')
        try:
            result['original'] = describe_dataset(original, cancelled)
        except (OSError, ValueError) as error:
            result['missing_data'] = original
            result['data_error'] = str(error)
    return result


def inventory_dataset(data, names=None, cancelled=lambda: False, progress=lambda *_: None, *, require_validation=True):
    """Hash the exact images and labels; remap labels by name for comparison."""
    import cv2
    import numpy as np
    clean, _, counts, _ = inspect_dataset(data, cancelled, require_validation=require_validation)
    names = names or clean['names']
    mapping = {i: names.index(name) for i, name in enumerate(clean['names'])}
    records = []
    total = sum(counts.values())
    for split in ('train', 'val', 'test'):
        if split not in clean:
            continue
        directory = Path(clean[split])
        for path in sorted(directory.iterdir()):
            if not path.is_file() or path.suffix.lower() not in {'.png', '.jpg', '.jpeg'}:
                continue
            check_cancel(cancelled)
            encoded = path.read_bytes()
            image = cv2.imdecode(np.frombuffer(encoded, np.uint8), cv2.IMREAD_COLOR)
            if image is None:
                raise ValueError(f'Cannot decode image: {path}')
            label_path = directory.parent / 'labels' / (path.stem + '.txt')
            labels = []
            for line in label_path.read_text(encoding='utf-8').splitlines():
                values = line.split()
                labels.append([mapping[int(values[0])], *map(float, values[1:])])
            labels = sorted(set(tuple(row) for row in labels))
            records.append({'split': split, 'path': str(path), 'sha256': hashlib.sha256(encoded).hexdigest(),
                'pixels_sha256': hashlib.sha256(str(image.shape).encode() + image.tobytes()).hexdigest(),
                'labels_sha256': digest(label_path), 'labels': labels,
                'roboflow_frame': path.stem.split('.rf.')[0].casefold() if '.rf.' in path.stem else ''})
            if len(records) % 100 == 0:
                progress(len(records), total)
    return records


def inventory_identity(records):
    return sorted((r['split'], r['sha256'], r['labels_sha256']) for r in records)


def read_inventory(path):
    with Path(path).open(encoding='utf-8') as stream:
        return [json.loads(line) for line in stream if line.strip()]


def write_inventory(path, records):
    with Path(path).open('w', encoding='utf-8') as stream:
        for record in records:
            stream.write(json.dumps(record, separators=(',', ':')) + '\n')
    return digest(path)


def prepare_combination(request, cache, cancelled=lambda: False, progress=lambda *_: None):
    import yaml
    parent = request.get('parent') or {}
    inputs = request.get('sources', [])
    if not inputs:
        raise ValueError('Add at least one labeled dataset.')
    if parent and not any(s.get('role') == 'original' for s in inputs):
        raise ValueError('Locate the original training data before adding new data.')
    if parent:
        if digest(parent['checkpoint']) != parent['sha256']:
            raise ValueError('The starting checkpoint changed. Choose the model again.')
    descriptors = [dict(describe_dataset(s['data'], cancelled,
        require_validation=not parent or s.get('role')=='original'), role=s.get('role', 'added')) for s in inputs]
    names = list(parent.get('classes', []))
    for source in descriptors:
        for name in source['classes']:
            if name not in names:
                names.append(name)
    if len(names) > 256:
        raise ValueError('The combination exceeds 256 classes.')
    records = []
    prior = []
    if parent.get('exposure'):
        if digest(parent['exposure']) != parent['exposure_sha256']:
            raise ValueError('The parent model exposure inventory changed. Restore training-exposure.jsonl from its run.')
        prior = read_inventory(parent['exposure'])
    for index, source in enumerate(descriptors):
        if source['role'] == 'original' and parent.get('classes') and source['classes'] != parent['classes']:
            raise ValueError('The original dataset class names or ID order differ from the model receipt. Locate the unchanged original dataset; add other class layouts as additional data.')
        progress(f"Checking {source['name']} ({index+1}/{len(descriptors)})")
        samples = inventory_dataset(source['data'], names, cancelled,
            lambda done, total: progress(f"Checking {source['name']}: {done}/{total} images"),
            require_validation=not parent or source['role']=='original')
        if source['role'] == 'original' and parent.get('inventory'):
            path = Path(parent['inventory'])
            if not path.is_file() or digest(path) != parent['inventory_sha256']:
                raise ValueError('The original image inventory is missing or changed. Restore dataset-inventory.jsonl from the parent run.')
            if inventory_identity(samples) != inventory_identity(read_inventory(path)):
                raise ValueError('The original dataset differs from the data recorded for this model. Locate the unchanged original dataset; import edits as additional data.')
        records.extend(dict(record, source=index) for record in samples)
        if source['role'] == 'original' and parent:
            prior.extend(samples)
    incoming = len(records)
    records.extend(dict(record, audit_only=True) for record in prior)
    # Link exact decoded images and Roboflow augmentations of the same frame.
    # Any group crossing train/validation/test is excluded from all splits.
    roots = list(range(len(records)))
    def root(i):
        while roots[i] != i:
            roots[i] = roots[roots[i]]
            i = roots[i]
        return i
    seen = {}
    for i, record in enumerate(records):
        check_cancel(cancelled)
        keys = [('pixels', record['pixels_sha256'])]
        if record['roboflow_frame']:
            keys.append(('rf', record['roboflow_frame']))
        for key in keys:
            if key in seen:
                roots[root(i)] = root(seen[key])
            else:
                seen[key] = i
    groups = defaultdict(list)
    for i, record in enumerate(records):
        groups[root(i)].append(record)
    retained, excluded, duplicates = [], [], 0
    for group in groups.values():
        if len({r['split'] for r in group}) > 1:
            excluded.extend({'path': r['path'], 'split': r['split'], 'reason': 'overlapping splits'} for r in group if not r.get('audit_only'))
            continue
        pixels = {}
        for record in group:
            if record.get('audit_only'):
                continue
            key = record['pixels_sha256']
            if key in pixels:
                if record['labels'] != pixels[key]['labels']:
                    raise ValueError(f"The same image has conflicting labels: {pixels[key]['path']} and {record['path']}. Resolve the labels before combining.")
                duplicates += 1
            else:
                pixels[key] = record
                retained.append(record)
    counts = dict(Counter(r['split'] for r in retained))
    if not counts.get('train') or not counts.get('val'):
        raise ValueError('No separate training or validation images remain after removing overlap. Use datasets with independent splits.')
    cache = Path(cache).resolve()
    cache.mkdir(parents=True, exist_ok=True)
    destination = cache / ('combined-' + uuid.uuid4().hex)
    with tempfile.TemporaryDirectory(prefix='.combine-', dir=cache) as temporary:
        staged = Path(temporary)
        for split in counts:
            (staged / split / 'images').mkdir(parents=True)
            (staged / split / 'labels').mkdir()
        samples = []
        for index, record in enumerate(retained):
            check_cancel(cancelled)
            source = Path(record['path'])
            filename = f"{index:07d}_{record['sha256'][:12]}{source.suffix.lower()}"
            relative = Path(record['split']) / 'images' / filename
            shutil.copyfile(source, staged / relative)
            if digest(staged / relative) != record['sha256']:
                raise ValueError('A source image changed while copying. Review the dataset again.')
            label_file = staged / record['split'] / 'labels' / (Path(filename).stem + '.txt')
            label_file.write_text(''.join(' '.join(map(str, row))+'\n' for row in record['labels']), encoding='utf-8')
            samples.append(dict(record, path=str(destination / relative), labels_sha256=digest(label_file)))
        provenance = [p for source in descriptors for p in source['provenance'] if p]
        components = [part for source in descriptors for part in (source.get('components') or [
            {key: source[key] for key in ('name', 'data', 'images', 'classes')}])]
        metadata = {'names': names, 'nc': len(names), 'train': 'train/images', 'val': 'val/images',
                    'apollo_sources': provenance, 'apollo_name': ' + '.join(dict.fromkeys(p['name'] for p in components)),
                    'apollo_components': components}
        if counts.get('test'):
            metadata['test'] = 'test/images'
        (staged / 'data.yaml').write_text(yaml.safe_dump(metadata, sort_keys=False), encoding='utf-8')
        checksum = write_inventory(staged / 'dataset-inventory.jsonl', samples)
        prior_checksum = write_inventory(staged / 'prior-exposure.jsonl', prior)
        report = {'schema': 'apollo.dataset-combination/1', 'data': str(destination / 'data.yaml'),
                  'parent': parent, 'sources': descriptors, 'classes': names, 'images': counts,
                  'duplicates_removed': duplicates, 'overlap_removed': len(excluded),
                  'inventory_sha256': checksum, 'excluded': excluded,
                  'prior_exposure_sha256': prior_checksum, 'input_images': incoming,
                  'new_classes': [n for n in names if parent and n not in parent.get('classes', [])],
                  'class_maps': [{name: names.index(name) for name in s['classes']} for s in descriptors]}
        write_json(staged / 'combination.json', report)
        check_cancel(cancelled)
        staged.rename(destination)
    return dict(describe_dataset(destination / 'data.yaml'), report=str(destination / 'combination.json'),
                duplicates_removed=duplicates, overlap_removed=len(excluded), new_classes=report['new_classes'])


def record_training_data(data, output, weights, combination=None, cancelled=lambda: False):
    """Freeze provenance and recheck reviewed data immediately before training."""
    report = read_json(combination) if combination else {}
    if report and Path(report['data']).resolve() != Path(data).resolve():
        raise ValueError('The reviewed combination does not match the selected training data.')
    if report and describe_dataset(data, cancelled)['classes'] != report['classes']:
        raise ValueError('The combined dataset classes changed after review. Review it again before training.')
    parent = report.get('parent') or {}
    if parent and (Path(weights).resolve() != Path(parent['checkpoint']).resolve() or digest(weights) != parent['sha256']):
        raise ValueError('The starting checkpoint differs from the reviewed parent model.')
    samples = inventory_dataset(data, cancelled=cancelled)
    if report:
        inventory = Path(combination).parent / 'dataset-inventory.jsonl'
        reviewed = read_inventory(inventory)
        if digest(inventory) != report['inventory_sha256'] or inventory_identity(samples) != inventory_identity(reviewed):
            raise ValueError('The combined dataset changed after review. Review it again before training.')
        # Hashed combination filenames no longer encode the original frame.
        # Restore provenance only after validating both the frozen inventory
        # checksum and every current image/label identity.
        identities = {(r['split'], r['sha256'], r['labels_sha256']): r for r in reviewed}
        for record in samples:
            original = identities[(record['split'], record['sha256'], record['labels_sha256'])]
            record['roboflow_frame'] = original.get('roboflow_frame', '')
            if 'source' in original:
                record['source'] = original['source']
    checksum = write_inventory(Path(output) / 'dataset-inventory.jsonl', samples)
    prior = []
    if report.get('prior_exposure_sha256'):
        previous = Path(combination).parent / 'prior-exposure.jsonl'
        if digest(previous) != report['prior_exposure_sha256']:
            raise ValueError('The reviewed training history changed. Review the data again.')
        prior = read_inventory(previous)
    # Preserve earlier exposures even if overlap removal omitted an image from
    # this version. It must never become a fresh validation example later.
    exposure = {(r['split'], r['pixels_sha256'], r.get('roboflow_frame', '')): r for r in prior + samples}
    exposure_checksum = write_inventory(Path(output) / 'training-exposure.jsonl', exposure.values())
    ancestors = list(parent.get('ancestors', []))
    if parent:
        ancestors.append({key: parent[key] for key in ('checkpoint', 'sha256', 'name', 'version', 'history', 'images', 'sources')})
    result = {'schema': 'apollo.model-data/1', 'version': parent.get('version', 0)+1,
              'parent': {k: parent[k] for k in ('checkpoint', 'sha256', 'name', 'version', 'history')} if parent else None,
              'ancestors': ancestors, 'sources': report.get('sources') or [describe_dataset(data, cancelled)],
              'inventory_sha256': checksum, 'duplicates_removed': report.get('duplicates_removed', 0),
              'overlap_removed': report.get('overlap_removed', 0), 'exposure_sha256': exposure_checksum}
    write_json(Path(output) / 'model-data.json', result)
    if report:
        write_json(Path(output) / 'combination.json', report)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--action', choices=('model', 'prepare'), required=True)
    parser.add_argument('--source')
    parser.add_argument('--request', type=Path)
    parser.add_argument('--cache', required=True)
    parser.add_argument('--cancel', type=Path, required=True)
    args = parser.parse_args()
    def emit(value):
        print(json.dumps(value), flush=True)
    try:
        if args.action == 'model':
            result = inspect_model(args.source, args.cancel.exists)
            emit({'state': 'model', **result})
        else:
            result = prepare_combination(read_json(args.request), args.cache, args.cancel.exists,
                lambda message: emit({'state': 'checking', 'message': message}))
            import torch
            result.update(cuda=torch.cuda.is_available(), gpu=torch.cuda.get_device_name(0) if torch.cuda.is_available() else '')
            emit({'state': 'prepared', **result})
    except InterruptedError as error:
        emit({'state': 'cancelled', 'message': str(error)})
    except Exception as error:
        emit({'state': 'error', 'message': str(error)})
        raise SystemExit(1)


if __name__ == '__main__':
    main()
