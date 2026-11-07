"""Local dependency copies and compiler cache; never cache test or release outputs."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import csv
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import uuid

ITEMS = {
    'qt': ('.deps/Qt', ['tools/bootstrap.ps1', 'tools/install-qt.py', 'tools/bootstrap-requirements.txt']),
    'browser': ('.tools/playwright', ['server/Apollo.Server.Tests/packages.lock.json']),
    'runtime': ('.deps/customer-runtime-cache', ['tools/requirements-customer-runtime.lock',
               'tools/aim/requirements-win64.lock', 'tools/cv/requirements-meter-cuda-win64.lock',
               'tools/Prepare-CustomerRuntime.ps1', 'tools/assemble-customer-runtime.py']),
}
COMPILER_PINS = ['tools/Get-CompilerCache.ps1', 'tools/ccache.conf', 'tools/bootstrap.ps1',
                 'tools/install-qt.py', 'tools/bootstrap-requirements.txt', 'tools/prepare-ci-windows.ps1', 'CMakePresets.json']


def require(condition, message):
    if not condition:
        raise ValueError(message)


def ordinary(path):
    for candidate in (path, *path.parents):
        require(not candidate.is_symlink() and not candidate.is_junction(), 'Cache paths may not use links.')


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def key(root, pins):
    hashed = hashlib.sha256(b'apollo-local-cache-v1\0')
    for pin in pins:
        hashed.update(pin.encode() + b'\0' + bytes.fromhex(digest(root / pin)))
    return hashed.hexdigest()


def inventory(root, workers=None):
    if workers is None:
        workers = int(os.environ.get('APOLLO_CACHE_HASH_WORKERS', '8'))
    require(isinstance(workers, int) and 1 <= workers <= 16, 'Invalid inventory worker count.')
    ordinary(root)
    files = []
    pending = [root]
    while pending:
        with os.scandir(pending.pop()) as entries:
            for entry in entries:
                info = entry.stat(follow_symlinks=False)
                # The root ancestors and each directory on the way down are
                # already checked. Do not stat every ancestor again per file.
                require(not stat.S_ISLNK(info.st_mode)
                        and not (getattr(info, 'st_file_attributes', 0) & 0x400),
                        'Cache paths may not use links or reparse points.')
                path = Path(entry.path)
                if stat.S_ISDIR(info.st_mode):
                    pending.append(path)
                else:
                    require(stat.S_ISREG(info.st_mode), 'Unexpected cache file type.')
                    files.append(path)
    # Enumerate and reject links before reading content. Hash every file, even
    # on a warm hit; timestamps alone cannot establish cache integrity.
    with ThreadPoolExecutor(max_workers=workers) as pool:
        return {path.relative_to(root).as_posix(): value
                for path, value in zip(files, pool.map(digest, files))}


def transfer(action, root, cache, names=None):
    ordinary(root)
    ordinary(cache)
    for name, (relative, pins) in ITEMS.items():
        if names is not None and name not in names:
            continue
        target = root / relative
        saved = cache / name / key(root, pins)
        ordinary(target)
        ordinary(saved)
        if action == 'restore':
            if not saved.exists():
                print('Local dependency cache miss: ' + name)
                continue
            require(not target.exists(), 'Cache restore requires a clean checkout: ' + name)
            require(inventory(saved / 'files') == json.loads((saved / 'inventory.json').read_text()),
                    'Local cache checksum mismatch: ' + name)
            shutil.copytree(saved / 'files', target)
            print('Restored verified local dependency cache: ' + name)
        elif not saved.exists() and target.is_dir():
            records = inventory(target)
            if not records:
                continue
            staging = saved.parent / ('pending-' + uuid.uuid4().hex)
            staging.mkdir(parents=True)
            shutil.copytree(target, staging / 'files')
            require(inventory(staging / 'files') == records, 'Local dependency copy changed.')
            (staging / 'inventory.json').write_text(json.dumps(records), encoding='utf-8')
            staging.rename(saved)
            print('Saved local dependency cache: ' + name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['restore', 'save'])
    args = parser.parse_args()
    root = Path.cwd()
    expected = Path(r'C:\ApolloCI\runner\_work\cv\cv')
    require(os.name == 'nt' and os.environ.get('RUNNER_ENVIRONMENT') == 'self-hosted'
            and root == expected and Path(os.environ.get('GITHUB_WORKSPACE', '')) == expected,
            'Local caches are restricted to the separate ApolloCI checkout.')
    settings = json.loads(Path(r'C:\ApolloCI\bootstrap\runner-settings.json').read_text(encoding='utf-8-sig'))
    identity = subprocess.check_output([str(Path(os.environ['SystemRoot']) / 'System32/whoami.exe'),
                                        '/user', '/fo', 'csv', '/nh'], text=True)
    sid = next(csv.reader(identity.splitlines()))[1]
    require(settings.get('schema') == 1 and sid == settings.get('ownerSid'),
            'Local caches require the Windows identity selected during setup.')
    cache = Path(r'C:\ApolloCI\cache')
    transfer(args.action, root, cache)
    if args.action == 'restore':
        compiler = cache / 'compiler' / key(root, COMPILER_PINS)
        ordinary(compiler)
        compiler.mkdir(parents=True, exist_ok=True)
        with open(os.environ['GITHUB_ENV'], 'a', encoding='utf-8') as stream:
            stream.write(f'CCACHE_DIR={compiler}\nCCACHE_MAXSIZE=4G\n')


if __name__ == '__main__':
    main()
