"""Dataset Studio's local dataset importer. Does not train or rewrite source labels."""
import argparse
import json
from pathlib import Path, PurePosixPath
import stat
import tempfile
import uuid
import zipfile

from train import inspect_dataset


def same_zip_contents(archive, first, second, cancelled):
    """Compare duplicate members themselves, not ZIP names or CRC metadata."""
    if first.file_size != second.file_size:
        return False
    with archive.open(first) as left, archive.open(second) as right:
        while True:
            if cancelled():
                raise InterruptedError('Dataset import stopped')
            a, b = left.read(1024*1024), right.read(1024*1024)
            if a != b:
                return False
            if not a:
                return True


def find_yaml(source):
    source = Path(source).resolve(strict=True)
    if source.is_file() and source.suffix.lower() in {'.yaml', '.yml'}:
        return source
    if not source.is_dir():
        raise ValueError('Choose a YOLO dataset ZIP, folder, or data.yaml file')
    candidates = [p for name in ('data.yaml', 'data.yml', 'dataset.yaml') for p in source.rglob(name)]
    if len(candidates) != 1:
        raise ValueError('Choose the data.yaml file directly; this folder contains zero or multiple dataset YAML files')
    return candidates[0]


def import_dataset(source, cache, cancelled=lambda: False, *, require_validation=True):
    source = Path(source).resolve(strict=True)
    if source.suffix.lower() != '.zip':
        data = find_yaml(source)
        sanitized, original, counts, _ = inspect_dataset(data, cancelled, require_validation=require_validation)
    else:
        cache = Path(cache).resolve()
        cache.mkdir(parents=True, exist_ok=True)
        # Only this import's temporary directory is removed on failure/cancel.
        with tempfile.TemporaryDirectory(prefix='.import-', dir=cache) as temporary:
            root = Path(temporary)
            with zipfile.ZipFile(source) as archive:
                members = archive.infolist()
                if len(members) > 200000 or sum(m.file_size for m in members) > 40 * 1024**3:
                    raise ValueError('Dataset ZIP exceeds 200,000 entries or 40 GB unpacked; extract it yourself and select data.yaml')
                seen = {}
                for member in members:
                    if cancelled():
                        raise InterruptedError('Dataset import stopped')
                    name = member.filename.replace('\\', '/')
                    parts = PurePosixPath(name).parts
                    if not parts or name.startswith('/') or any(p in ('.', '..') or ':' in p or p.endswith((' ', '.')) for p in parts):
                        raise ValueError('Dataset ZIP contains an unsafe file path')
                    reserved = {'CON', 'PRN', 'AUX', 'NUL', *(f'COM{i}' for i in range(1, 10)), *(f'LPT{i}' for i in range(1, 10))}
                    if any(p.split('.')[0].upper() in reserved for p in parts):
                        raise ValueError('Dataset ZIP contains a reserved Windows file name')
                    if stat.S_ISLNK(member.external_attr >> 16):
                        raise ValueError('Dataset ZIP must not contain symbolic links')
                    path = root.joinpath(*parts).resolve()
                    if not path.is_relative_to(root):
                        raise ValueError('Dataset ZIP path escapes its import folder')
                    key = str(path).casefold()
                    if key in seen:
                        previous = seen[key]
                        if previous.is_dir() and member.is_dir():
                            continue
                        if not previous.is_dir() and not member.is_dir() and same_zip_contents(archive, previous, member, cancelled):
                            continue
                        raise ValueError(f'Dataset ZIP contains conflicting entries for "{name}". Re-export it or resolve the duplicate before importing.')
                    seen[key] = member
                    if member.is_dir():
                        path.mkdir(parents=True, exist_ok=True)
                        continue
                    if path.suffix.lower() not in {'.png', '.jpg', '.jpeg', '.txt', '.yaml', '.yml', '.md', '.json'}:
                        continue
                    path.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(member) as incoming, path.open('xb') as outgoing:
                        while chunk := incoming.read(1024*1024):
                            if cancelled():
                                raise InterruptedError('Dataset import stopped')
                            outgoing.write(chunk)
            data = find_yaml(root)
            sanitized, original, counts, _ = inspect_dataset(data, cancelled, require_validation=require_validation)
            (data.parent / 'apollo-import.json').write_text(json.dumps({'source': str(source), 'name': source.stem}), encoding='utf-8')
            relative = data.relative_to(root)
            destination = cache / ('dataset-' + uuid.uuid4().hex)
            root.rename(destination)
            data = destination / relative
    from lineage import describe_dataset
    return dict(describe_dataset(data, cancelled, require_validation=require_validation), imported_from=str(source))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True)
    parser.add_argument('--cache', required=True)
    parser.add_argument('--cancel', type=Path, required=True)
    parser.add_argument('--allow-train-only', action='store_true', help='Allow an addition to reuse its parent model validation data; final training still requires validation')
    args = parser.parse_args()
    try:
        result = import_dataset(args.source, args.cache, args.cancel.exists, require_validation=not args.allow_train_only)
        import torch
        result.update(cuda=torch.cuda.is_available(), gpu=torch.cuda.get_device_name(0) if torch.cuda.is_available() else '')
        print(json.dumps({'state': 'imported', **result}), flush=True)
    except InterruptedError as error:
        print(json.dumps({'state': 'cancelled', 'message': str(error)}), flush=True)
    except Exception as error:
        print(json.dumps({'state': 'error', 'message': str(error)}), flush=True)
        raise SystemExit(1)


if __name__ == '__main__':
    main()
