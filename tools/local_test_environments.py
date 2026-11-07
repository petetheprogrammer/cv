"""Stable, verified installed environments for standalone local checks only.

Never relocate a venv: console entry points contain absolute paths. Each key
gets its permanent path before installation. Fresh run worktrees get junctions
to that path, never application outputs or evidence from another run.
"""
import argparse
from contextlib import contextmanager
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

from local_ci_cache import ordinary, inventory, key, require, digest

KINDS = {
    'bootstrap': ('.tools/bootstrap', ['tools/bootstrap-requirements.txt']),
    'tests': ('.deps/ApolloPython', ['tools/setup-cv.ps1', 'tools/test-requirements.txt']),
    'protected': ('.tools/protected-build', ['tools/requirements-protected-build.txt']),
}


def identity():
    base = Path(sys._base_executable).resolve()
    dll = Path(sys.base_prefix) / f'python{sys.version_info.major}{sys.version_info.minor}.dll'
    return {'python': str(base), 'sha256': digest(base), 'dll': digest(dll),
            'version': sys.version, 'platform': sys.platform}


def cache_key(root, kind, runtime):
    # Installation inputs define the environment. Verifier performance changes
    # must not reinstall identical tools. Bump the schema for policy changes.
    pins = ['tools/Prepare-TestEnvironment.ps1', *KINDS[kind][1]]
    return hashlib.sha256(('installed-v2:' + key(root, pins)
                          + json.dumps(runtime, sort_keys=True) + kind).encode()).hexdigest()


def legacy_key(root, kind, runtime):
    # Explicit compatibility with 6f00f6e's installer/cache format. Keep the
    # stable venv in place (entry points contain that path), verify all bytes,
    # and recompute every installation pin and Python identity before reuse.
    reviewed = {'tools/local_test_environments.py': 'c846d4829c6225569eb71ff39bf77ce7818592dc9e45f39b0d08cb8870ec777e',
                'tools/local_ci_cache.py': '7a4c2e37ebc24f9048259c721949733a9f2ba2f6e1969c289c75389cf1124ca8'}
    hashed = hashlib.sha256(b'apollo-local-cache-v1\0')
    for pin in ['tools/Prepare-TestEnvironment.ps1', *reviewed, *KINDS[kind][1]]:
        value = reviewed[pin] if pin in reviewed else digest(root / pin)
        hashed.update(pin.encode() + b'\0' + bytes.fromhex(value))
    return hashlib.sha256((hashed.hexdigest() + json.dumps(runtime, sort_keys=True) + kind).encode()).hexdigest()


@contextmanager
def lock(cache):
    import msvcrt
    with (cache / 'environments.lock').open('a+b') as handle:
        handle.seek(0, 2)
        if not handle.tell():
            handle.write(b'0')
            handle.flush()
        handle.seek(0)
        try:
            msvcrt.locking(handle.fileno(), msvcrt.LK_NBLCK, 1)
        except OSError:
            raise ValueError('Another local environment preparation is running.') from None
        try:
            yield
        finally:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)


def verify(saved):
    ordinary(saved)
    ordinary(saved / 'ready.json')
    require((saved / 'ready.json').is_file(), 'Incomplete environment; inspect the retained directory: ' + str(saved))
    recorded = json.loads((saved / 'ready.json').read_text(encoding='utf-8'))
    require(recorded.get('schema') == 1 and recorded.get('files')
            and inventory(saved / 'venv') == recorded['files'],
            'Installed environment checksum mismatch; inspect: ' + str(saved))


def prepare(root, cache, kinds, runtime, build):
    ordinary(root)
    ordinary(cache)
    cache.mkdir(parents=True, exist_ok=True)
    environments = {}
    with lock(cache):
        for kind in kinds:
            started = time.monotonic()
            saved = cache / cache_key(root, kind, runtime)
            legacy = cache / legacy_key(root, kind, runtime)
            ordinary(legacy)
            if not saved.exists() and legacy.exists():
                saved = legacy
            ordinary(saved)
            if saved.exists():
                verify(saved)
                print('Reusing verified installed environment: ' + kind, flush=True)
            else:
                saved.mkdir()
                build(kind, saved / 'venv')
                records = inventory(saved / 'venv')
                require(records, 'Environment installer produced no files.')
                temporary = saved / 'ready.pending'
                temporary.write_text(json.dumps({'schema': 1, 'kind': kind, 'runtime': runtime,
                                                  'files': records}), encoding='utf-8')
                temporary.replace(saved / 'ready.json')
                print('Prepared installed environment: ' + kind, flush=True)
            environments[kind] = saved / 'venv'
            print(f'Environment {kind}: {time.monotonic() - started:.1f}s (installation or full integrity check)', flush=True)
    return environments


def attach(root, environments):
    for kind, target in environments.items():
        paths = [KINDS[kind][0]]
        if kind == 'tests':
            paths += ['.deps/ApolloTraining', '.deps/ApolloAnnotation']
        for relative in paths:
            link = root / relative
            ordinary(link)
            require(not link.exists(), 'Environment attachment requires a fresh checkout: ' + str(link))
            link.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(['powershell.exe', '-NoProfile', '-Command',
                            "$ErrorActionPreference='Stop'; New-Item -ItemType Junction -Path $env:APOLLO_ENV_LINK -Target $env:APOLLO_ENV_TARGET | Out-Null"],
                           env=dict(os.environ, APOLLO_ENV_LINK=str(link), APOLLO_ENV_TARGET=str(target)), check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', type=Path, required=True)
    parser.add_argument('--kind', choices=KINDS, action='append', required=True)
    args = parser.parse_args()
    require(os.name == 'nt', 'Installed test environments require Windows.')
    root = Path(__file__).resolve().parents[1]
    def build(kind, target):
        subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                        str(root / 'tools/Prepare-TestEnvironment.ps1'), '-Kind', kind,
                        '-Destination', str(target)], cwd=root, check=True)
    attach(root, prepare(root, args.cache.absolute(), list(dict.fromkeys(args.kind)), identity(), build))


if __name__ == '__main__':
    main()
