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

ROOT = Path(__file__).resolve().parents[1]
EXECUTABLE = 'python-runtime/apollo_python.exe'
BUILD_INPUTS = ['tools/build-protected-python.py', 'tools/embedded-python/launcher.c',
                'tools/embedded-python/bootstrap.py']

def inputs():
    result = []
    for folder, installed in [('python/apollo_cv', 'python/apollo_cv'), ('tools/titan', 'titan'),
                              ('tools/cv', 'cv'), ('tools/support', 'support')]:
        for source in sorted((ROOT / folder).glob('*.py')):
            if installed == 'cv' and source.name != 'worker.py': continue
            name = source.stem.replace('-', '_')
            module = ('apollo_cv' if name == '__init__' else 'apollo_cv.' + name) if installed == 'python/apollo_cv' else name
            result.append((source, installed + '/' + name + '.py', module))
    for name in ['minecraft_fishing', 'frame_diagnostic', 'rectangle_detection', 'detection_recording',
                 'mlb_auto_swing', 'aim_engine', 'green_meter']:
        folder = 'distribution/customer-scripts' if name in ('mlb_auto_swing','aim_engine','green_meter') else 'scripts/cv'
        result.append((ROOT / folder / (name + '.py'), 'scripts/cv/' + name + '.py', name))
    return result

def digest(path):
    with path.open('rb') as stream: return hashlib.file_digest(stream, 'sha256').hexdigest()

def compile_object(compiler, include, private, environment):
    launcher = environment.get('CMAKE_CXX_COMPILER_LAUNCHER')
    prefix = [launcher] if launcher else []
    # Stable relative source/output names let the verified compiler cache reuse
    # unchanged Cython output across isolated run directories. No sloppiness,
    # linked executable reuse or cached test evidence is enabled.
    subprocess.run([*prefix, str(compiler), '-c', '-O2', '-fwrapv', '-fno-strict-aliasing',
        '-DCYTHON_NO_PYINIT_EXPORT', '-I'+str(include), 'module.c', '-o', 'module.o'],
        check=True, cwd=private, env=environment)

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--compiler', type=Path, required=True)
    parser.add_argument('--jobs', type=int, choices=range(1,17), default=2)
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
    print('Embedded compilation: ' + ('verified compiler cache enabled' if environment.get('CMAKE_CXX_COMPILER_LAUNCHER')
                                     else 'direct compiler') + f', up to {args.jobs} workers', flush=True)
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
        subprocess.run([sys.executable, '-m', 'cython', '-3', '--no-docstrings', '--module-name', module,
            '-X', 'annotation_typing=False', '-X', 'binding=True', '-X', 'embedsignature=False',
            '-o', str(c), copied.name], check=True, cwd=private)
        compile_object(compiler, include, private, environment)
        print('Compiled ' + relative, flush=True)
        return {'source':source.relative_to(ROOT).as_posix(), 'sourceSha256':digest(source),
                'file':relative, 'module':module}
    entries = inputs()
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        records = list(pool.map(build, entries))
    bootstrap = (ROOT/'tools/embedded-python/bootstrap.py', '_apollo_embed.py', '_apollo_embed')
    build(bootstrap)
    all_entries = entries + [bootstrap]
    header = ['#pragma once']
    for _, _, name in all_entries:
        header.append('PyMODINIT_FUNC PyInit_' + name.rsplit('.', 1)[-1] + '(void);')
    header.append('static int apollo_register_modules(void) {')
    for _, _, name in all_entries:
        header.append('if (PyImport_AppendInittab(' + json.dumps(name) + ', PyInit_' + name.rsplit('.', 1)[-1] + ') < 0) return -1;')
    header += ['return 0; }', 'static PyObject *apollo_module_index(void) {', 'PyObject *index = PyDict_New();', 'if (!index) return NULL;']
    for _, relative, name in entries:
        header += ['{ PyObject *name = PyUnicode_FromString(' + json.dumps(name) + ');',
                   'if (!name || PyDict_SetItemString(index, ' + json.dumps(relative) + ', name) < 0) { Py_XDECREF(name); Py_DECREF(index); return NULL; } Py_DECREF(name); }']
    header += ['return index; }']
    (generated/'embedded_modules.h').write_text('\n'.join(header)+'\n', encoding='utf-8')
    executable = output / EXECUTABLE
    executable.parent.mkdir(parents=True)
    objects = [str(generated / relative.replace('/', '_') / 'module.o') for _, relative, _ in all_entries]
    subprocess.run([str(compiler), '-O2', '-s', '-municode', '-I'+str(include), '-I'+str(generated),
        str(ROOT/'tools/embedded-python/launcher.c'), *objects, str(library), '-o', str(executable)], check=True, env=environment)
    manifest = {'schema':2, 'python':'3.12', 'platform':'win_amd64', 'compiler':'Cython 3.3.0',
                'executable':{'file':EXECUTABLE, 'sha256':digest(executable)}, 'modules':records,
                'buildInputs':{path:digest(ROOT/path) for path in BUILD_INPUTS}}
    (output / 'compiled-python.json').write_text(json.dumps(manifest, indent=2)+'\n', encoding='utf-8')
    print('Embedded customer modules: ' + str(len(records)))

if __name__ == '__main__': main()
