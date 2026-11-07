"""Assemble verified CPython and locked Windows wheels without a machine-bound venv."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import zipfile

ROOT=Path(__file__).resolve().parents[1]
PYTHON_SHA='4acbed6dd1c744b0376e3b1cf57ce906f9dc9e95e68824584c8099a63025a3c3'

def digest(path):
    with path.open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

def locks(path):
    result={}
    for line in path.read_text().splitlines():
        if not line or line.startswith('#'):continue
        if line.startswith('-r '):result.update(locks(path.parent/line[3:]));continue
        name,version=line.split()[0].split('==')
        result[name.replace('-','_')]=(version,set(re.findall(r'--hash=sha256:([a-f0-9]{64})',line)))
    return result

def extract(archive, destination, wheel=False):
    with zipfile.ZipFile(archive) as z:
        total=0;seen=set()
        for item in z.infolist():
            name=item.filename;parts=name.rstrip('/').split('/')
            if (not parts or item.orig_filename!=name or name.startswith('/') or '\\' in name or ':' in name or any(ord(c)<32 for c in name)
                or any(p in ('','..','.') or p.endswith((' ','.')) or re.match(r'(?i)^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)',p) for p in parts)
                or name.lower() in seen or ((item.external_attr>>16)&0xf000)==0xa000):raise ValueError('Unsafe runtime archive entry')
            seen.add(name.lower());total+=item.file_size
            if total>8*1024**3:raise ValueError('Runtime archive too large')
            if item.is_dir():continue
            # Upstream test/model fixtures and development pkg-config are not runtime assets.
            # Keep testing APIs, headers used by CuPy JIT, and all upstream licenses.
            if wheel and (any(p in ('test','tests','__pycache__') for p in parts)
                          or parts[:2]==['onnxruntime','datasets']
                          or parts[:4]==['numpy','_core','lib','npy-pkg-config']
                          or name=='pyreadline3/configuration/pyreadlineconfig.ini'):continue
            if wheel and any(p.endswith('.data') for p in parts):
                # These locked wheels use purelib/platlib data, if any. Do not install scripts/headers.
                if len(parts)<3 or parts[1] not in ('purelib','platlib'):continue
                name='/'.join(parts[2:])
            target=destination/name
            if target.exists():raise ValueError('Overlapping runtime files: '+name)
            target.parent.mkdir(parents=True,exist_ok=True)
            with z.open(item) as source,target.open('xb') as output:
                while block:=source.read(1024*1024):output.write(block)

def verified_inputs(archive,wheels):
    if digest(archive)!=PYTHON_SHA:raise ValueError('Invalid CPython archive')
    expected=locks(ROOT/'tools/requirements-customer-runtime.lock');selected=[]
    for name,(version,hashes) in expected.items():
        matches=[p for p in wheels.glob('*.whl') if p.name.split('-')[:2]==[name,version] and digest(p) in hashes]
        if len(matches)!=1:raise ValueError('Missing/ambiguous pinned wheel: '+name)
        selected.append(matches[0])
    return selected

def assemble(archive,wheels,destination):
    if destination.exists():raise ValueError('Existing destination')
    selected=verified_inputs(archive,wheels)
    destination.mkdir(parents=True);extract(archive,destination)
    library=destination/'Lib/site-packages';library.mkdir(parents=True)
    for wheel in selected:extract(wheel,library,True)
    # Only explicit bundled paths; no user site, registry or PYTHONPATH lookup.
    (destination/'python312._pth').write_text('python312.zip\n.\nLib/site-packages\n',encoding='ascii')
    # Site is deliberately not imported; worker adds Apollo's own compiled paths.
    receipt={'schema':1,'python':'3.12.10','archiveSha256':PYTHON_SHA,
             'wheels':[{'file':p.name,'sha256':digest(p)} for p in selected],
             'files':{p.relative_to(destination).as_posix():digest(p) for p in sorted(destination.rglob('*')) if p.is_file()}}
    (destination/'runtime-receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('archive','wheels'):p.add_argument('--'+name,type=Path,required=True)
    p.add_argument('--destination',type=Path)
    p.add_argument('--check',action='store_true')
    a=p.parse_args()
    if a.check:
        try:
            selected=verified_inputs(a.archive,a.wheels)
            print(f'All {len(selected)} pinned runtime wheels verified locally; no package-index request needed.')
        except (ValueError,OSError) as error:
            p.exit(1, str(error)+'\n')
    elif a.destination:assemble(a.archive,a.wheels,a.destination)
    else:p.error('--destination is required unless --check is selected')
