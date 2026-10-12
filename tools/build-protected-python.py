"""Build Apollo-owned customer modules; never rewrite development sources."""
from __future__ import annotations
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import sysconfig

ROOT = Path(__file__).resolve().parents[1]

def inputs():
    result = []
    for folder, installed in [('python/apollo_cv', 'python/apollo_cv'), ('tools/titan', 'titan'),
                              ('tools/cv', 'cv'), ('tools/support', 'support')]:
        for source in sorted((ROOT / folder).glob('*.py')):
            if installed == 'cv' and source.name != 'worker.py': continue
            name = source.stem.replace('-', '_')
            module = ('apollo_cv' if name == '__init__' else 'apollo_cv.' + name) if installed == 'python/apollo_cv' else name
            result.append((source, installed + '/' + name + '.pyd', module))
    for name in ['minecraft_fishing', 'frame_diagnostic', 'rectangle_detection', 'detection_recording',
                 'mlb_auto_swing', 'aim_engine', 'green_meter']:
        folder = 'distribution/customer-scripts' if name in ('mlb_auto_swing','aim_engine','green_meter') else 'scripts/cv'
        result.append((ROOT / folder / (name + '.py'), 'scripts/cv/' + name + '.pyd', name))
    return result

def digest(path):
    with path.open('rb') as stream: return hashlib.file_digest(stream, 'sha256').hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--jobs', type=int, choices=range(1,9), default=2)
    args = parser.parse_args()
    if sys.platform != 'win32' or sys.version_info[:2] != (3,12) or sys.maxsize <= 2**32:
        raise SystemExit('Customer extensions require 64-bit CPython 3.12.')
    import Cython
    if Cython.__version__ != '3.3.0': raise SystemExit('Install the pinned protected-build requirements.')
    output = args.output.resolve()
    # A new, isolated destination prevents stale source or partial older binaries.
    if output.exists(): raise SystemExit('Use a new protected-module output directory.')
    compiler = args.compiler.resolve(strict=True)
    environment = dict(os.environ, PATH=str(compiler.parent)+os.pathsep+os.environ.get('PATH',''))
    generated = output / '_private-build'
    generated.mkdir(parents=True)
    include = Path(sys.base_prefix) / 'include'
    library = Path(sys.base_prefix) / 'python312.dll'
    if not (include / 'Python.h').is_file() or not library.is_file(): raise SystemExit('Python development headers/runtime are missing.')
    def build(item):
        source, relative, module = item
        private = generated / relative.replace('/', '_')
        private.mkdir()
        copied = private / source.name.replace('-', '_')
        shutil.copyfile(source, copied)
        c = private / 'module.c'
        destination = output / relative
        destination.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run([sys.executable, '-m', 'cython', '-3', '--no-docstrings', '--module-name', module,
            '-X', 'annotation_typing=False', '-X', 'binding=True', '-X', 'embedsignature=False',
            '-o', str(c), copied.name], check=True, cwd=private)
        subprocess.run([str(compiler), '-shared', '-O2', '-fwrapv', '-fno-strict-aliasing', '-s',
            '-I'+str(include), str(c), str(library), '-o', str(destination)], check=True, cwd=private, env=environment)
        print('Compiled ' + relative, flush=True)
        return {'source':source.relative_to(ROOT).as_posix(), 'sourceSha256':digest(source),
                'file':relative, 'sha256':digest(destination), 'module':module}
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        records = list(pool.map(build, inputs()))
    (output / 'compiled-python.json').write_text(json.dumps({'schema':1,'python':'3.12','platform':'win_amd64',
        'compiler':'Cython 3.3.0','modules':records}, indent=2)+'\n', encoding='utf-8')
    print('Compiled customer modules: ' + str(len(records)))

if __name__ == '__main__': main()
