"""Prepare an immutable hosted model version; copies public metadata/ciphertext only.

Stage the resulting directory under Storage:ArtifactRoot/model-delivery/versions,
then select it in the private owner Models dashboard. The normal wrapped-key
registration must already exist; this tool never opens or copies a key vault.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'python'))
from apollo_cv.model_crypto import parse_container


def require(value, message):
    if not value:
        raise ValueError(message)


def ordinary(path):
    for item in (path, *path.parents):
        require(not item.is_symlink() and not item.is_junction(), 'Redirected paths are not allowed.')


def safe(value):
    return isinstance(value, str) and len(value) <= 100 and re.fullmatch(r'[a-z0-9][a-z0-9._-]*', value) and '..' not in value


def prepare(manifest, output, product, target, version, identity, minimum='0.4.15', calibrations=None, timings=None, display_name=None):
    manifest, output = Path(manifest).absolute(), Path(output).absolute()
    ordinary(manifest); ordinary(output)
    require(product in ('auto-swing', 'aim-engine', 'auto-green'), 'Unknown script product.')
    require(all(safe(v) for v in (target, version, identity, manifest.name)), 'Invalid public model identity.')
    require(display_name is None or isinstance(display_name, str) and 0 < len(display_name.strip()) <= 80 and
            len(display_name) <= 80 and not any(ord(c) < 32 or 127 <= ord(c) <= 159 for c in display_name), 'Invalid game display name.')
    require(re.fullmatch(r'\d+\.\d+\.\d+', minimum), 'Use a numeric minimum client version.')
    require(not output.exists(), 'Hosted versions are immutable; use a new output directory.')
    data = manifest.read_bytes()
    require(len(data) <= 65536, 'Model metadata is too large.')
    metadata = json.loads(data)
    require(metadata.get('schema') == 'apollo.aim-model/1' and safe(metadata.get('model')) and metadata['model'].endswith('.onnx'), 'Use a public Apollo inference manifest.')
    # Public manifests cannot contain local training/provenance paths.
    allowed = {'schema', 'name', 'model', 'sha256', 'output', 'architecture', 'input_size', 'classes', 'target_classes', 'preprocessing', 'model_version'}
    require(set(metadata) <= allowed and not re.search(r'[A-Za-z]:[\\/]|file://|\\\\', data.decode('utf-8')), 'Remove private training paths/metadata first.')
    container = manifest.parent / Path(metadata['model']).with_suffix('.ennx')
    ordinary(container)
    require(0 < container.stat().st_size <= 256*1024**2, 'Encrypted model size is invalid.')
    cipher = container.read_bytes()
    header, _, _, _ = parse_container(cipher)
    require(header['product'] == product and header['kind'] == 'onnx' and header['sha256'] == metadata['sha256'], 'Ciphertext does not match this script and manifest.')
    files = {manifest.name: data, container.name: cipher}
    mapping = {}
    for context, path in (calibrations or {}).items():
        require(safe(context), 'Invalid calibration context.')
        path = Path(path).absolute(); ordinary(path)
        require(path.stat().st_size <= 65536, 'Calibration is too large.')
        calibration = json.loads(path.read_text(encoding='utf-8'))
        require(product == 'auto-swing' and calibration.get('schema') == 'apollo.swing-contact/1' and
                calibration.get('model_sha256') == hashlib.sha256(data).hexdigest(), 'Calibration must match the exact public inference manifest.')
        require(not re.search(r'[A-Za-z]:[\\/]|file://|\\\\', json.dumps(calibration)), 'Remove private calibration paths first.')
        timing = (timings or {}).get(context, 0)
        require(type(timing) is int and -350 <= timing <= 350, 'Invalid default timing adjustment.')
        calibration['default_timing_adjustment_ms'] = timing
        filename = 'calibration-' + context + '.json'
        require(safe(filename), 'Calibration context is too long.')
        files[filename] = (json.dumps(calibration, indent=2) + '\n').encode()
        mapping[context] = filename
    require(len(files) <= 16 and len(mapping) <= 12, 'Too many files in one model version.')
    bundle = dict(schema=1, id=identity, product=product, target=target, version=version, minimumClient=minimum,
                  keyId=header['keyId'], manifest=manifest.name, container=container.name,
                  files=[dict(name=n, sha256=hashlib.sha256(b).hexdigest(), bytes=len(b)) for n, b in files.items()], calibrations=mapping)
    if display_name is not None:
        bundle['displayName'] = display_name.strip()
    output.mkdir(parents=True)
    for name, contents in files.items():
        with (output / name).open('xb') as stream:
            stream.write(contents)
    with (output / 'bundle.json').open('x', encoding='utf-8') as stream:
        json.dump(bundle, stream, indent=2); stream.write('\n')
    return bundle


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('manifest', 'output', 'product', 'target', 'version', 'id'):
        parser.add_argument('--' + name, required=True)
    parser.add_argument('--minimum-client', default='0.4.15')
    parser.add_argument('--game-name', help='Customer-facing game name, for example Overwatch or Call of Duty: Black Ops 7')
    parser.add_argument('--calibration', action='append', default=[], help='camera-transport-button=public-calibration.json')
    parser.add_argument('--timing', action='append', default=[], help='camera-transport-button=default-adjustment-ms')
    args = parser.parse_args()
    result = prepare(args.manifest, args.output, args.product, args.target, args.version, args.id, args.minimum_client,
                     dict(v.split('=', 1) for v in args.calibration), {k: int(v) for k, v in (s.split('=', 1) for s in args.timing)}, args.game_name)
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
