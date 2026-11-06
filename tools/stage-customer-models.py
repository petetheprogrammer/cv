"""Stage only the reviewed public manifests and encrypted customer models.

Weights and owner key vaults are external inputs, never source files. This tool
needs no model keys, account tokens, or network access.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'python'))
from apollo_cv.model_crypto import parse_container


def require(value, message):
    if not value:
        raise ValueError(message)


def ordinary(path):
    for item in (path, *path.parents):
        require(not item.is_symlink() and not item.is_junction(), 'Customer model paths must not contain links.')


def verified_files(source, root=ROOT):
    ordinary(source)
    recipe = json.loads((root / 'distribution/customer-models.json').read_text(encoding='utf-8'))
    require(recipe.get('schema') == 1 and len(recipe.get('models', [])) == 1, 'Expected the reviewed MLB model inventory.')
    item = recipe['models'][0]
    require(item['product'] == 'auto-swing' and item['manifest'] == 'mlb-retro-v4.json'
            and item['file'] == 'mlb-retro-v4.ennx' and 0 < item['bytes'] <= 64 * 1024**2,
            'Unexpected customer model identity or size.')
    expected = (root / 'assets/models' / item['manifest']).read_bytes()
    result = {}
    for name, size, checksum in ((item['manifest'], len(expected), item['manifestSha256']),
                                 (item['file'], item['bytes'], item['containerSha256'])):
        path = source / name
        ordinary(path)
        with path.open('rb') as stream:
            data = stream.read(size + 1)
        require(len(data) == size and hashlib.sha256(data).hexdigest() == checksum,
                'Customer model bytes do not match the reviewed inventory: ' + name)
        result[name] = data
    require(result[item['manifest']] == expected, 'Use the public customer manifest, without owner training metadata.')
    header, _, _, _ = parse_container(result[item['file']])
    require(header['product'] == item['product'] and header['kind'] == 'onnx'
            and header['keyId'] == item['keyId'] and header['sha256'] == item['payloadSha256']
            == json.loads(expected)['sha256'], 'Encrypted model header does not match the approved model.')
    return result


def copy_verified(source, destination, root=ROOT):
    files = verified_files(source, root)
    ordinary(destination)
    require(not destination.exists(), 'Customer model destinations are immutable; use a fresh bundle.')
    destination.mkdir(parents=True)
    for name, data in files.items():
        with (destination / name).open('xb') as stream:
            stream.write(data)
    verified_files(destination, root)
    return {name: {'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data)} for name, data in files.items()}


def stage(source, bundle, root=ROOT):
    ordinary(bundle)
    policy = json.loads((bundle / 'distribution-policy.json').read_text(encoding='utf-8'))
    require(policy.get('ownerDevelopment') is False and policy.get('commercialEngineAvailable') is True
            and policy.get('customerReleaseReady') is False, 'Use an isolated licensed customer bundle.')
    if policy.get('managedModels') is True:
        verified_files(source, root)  # Retain reviewed external input evidence.
        require(not any((bundle/'models').glob('*.ennx')), 'Managed models must not be bundled as a second copy.')
        return {}  # The signed server assignment selects/downloads weights.
    return copy_verified(source, bundle / 'models', root)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--bundle', type=Path)
    args = parser.parse_args()
    if args.bundle:
        print(json.dumps(stage(args.source.absolute(), args.bundle.absolute()), indent=2))
    else:
        verified_files(args.source.absolute())
        print('Reviewed encrypted MLB model and public manifest verified. No decryption key required.')


if __name__ == '__main__':
    main()
