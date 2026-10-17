"""Replace Apollo-owned Python sources in an isolated customer staging bundle."""
from pathlib import Path
import argparse
import importlib.util
import json
import shutil

ROOT=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('protected_build',ROOT/'tools/build-protected-python.py')
build=importlib.util.module_from_spec(spec);spec.loader.exec_module(build)

def checked(root,relative):
    path=root/relative
    if not path.resolve().is_relative_to(root):raise ValueError('Distribution path escapes its root')
    for part in [path,*path.parents]:
        if part==root.parent:break
        if part.is_symlink() or part.is_junction():raise ValueError('Distribution modules must not use filesystem links')
    return path

def verify(compiled):
    manifest=json.loads((compiled/'compiled-python.json').read_text(encoding='utf-8'))
    if (manifest.get('schema'),manifest.get('python'),manifest.get('platform'))!=(2,'3.12','win_amd64'):
        raise ValueError('Unsupported compiled module platform')
    expected={relative:(source,module) for source,relative,module in build.inputs()}
    records=manifest['modules']
    if len(records)!=len(expected) or {x['file'] for x in records}!=set(expected):raise ValueError('Compiled module allowlist mismatch')
    for record in records:
        source,module=expected[record['file']]
        if (record['source']!=source.relative_to(ROOT).as_posix() or record['sourceSha256']!=build.digest(source) or
            record['module']!=module):
            raise ValueError('Compiled module integrity or source revision mismatch')
    executable=manifest.get('executable',{})
    if executable.get('file')!=build.EXECUTABLE or executable.get('sha256')!=build.digest(checked(compiled,build.EXECUTABLE)):
        raise ValueError('Embedded executable integrity mismatch')
    if manifest.get('buildInputs')!={path:build.digest(ROOT/path) for path in build.BUILD_INPUTS}:
        raise ValueError('Embedded launcher build inputs mismatch')
    return manifest

def install(bundle,compiled):
    bundle=bundle.resolve(strict=True);compiled=compiled.resolve(strict=True)
    policy=json.loads((bundle/'distribution-policy.json').read_text(encoding='utf-8-sig'))
    if policy.get('ownerDevelopment') is not False or policy.get('internalTools') is not False:
        raise ValueError('Use an isolated customer bundle; owner development sources must remain intact')
    manifest=verify(compiled)
    target=checked(bundle,build.EXECUTABLE)
    checked(bundle,'compiled-python.json')
    # Validate every destination and removal before writing anything. Only known
    # Apollo modules are touched; third-party Python packages remain intact.
    removals=[]
    # These owner/offline helpers require development-only modules. They are not
    # customer runtime dependencies and must not linger from older staging copies.
    for source in (ROOT/'tools/cv').glob('*.py'):
        if source.name=='worker.py':continue
        for extension in ('.py','.pyd'):
            old=checked(bundle,'cv/'+source.stem+extension)
            if old.is_file():removals.append(old)
        cache=checked(bundle,'cv/__pycache__')
        if cache.is_dir():
            for old in cache.glob(source.stem+'.*.pyc'):removals.append(checked(bundle,old.relative_to(bundle)))
    for source,relative,module in build.inputs():
        destination=checked(bundle,relative)
        folder=destination.parent
        original=checked(bundle,str(Path(relative).parent/source.name))
        if original.is_file():removals.append(original)
        old=checked(bundle,str(Path(relative).with_suffix('.pyd')))
        if old.is_file():removals.append(old)
        cache=checked(bundle,str(Path(relative).parent/'__pycache__'))
        if cache.is_dir():
            for bytecode in cache.glob(source.stem+'.*.pyc'):removals.append(checked(bundle,bytecode.relative_to(bundle)))
    target.parent.mkdir(parents=True,exist_ok=True)
    shutil.copyfile(compiled/build.EXECUTABLE,target)
    if build.digest(target)!=manifest['executable']['sha256']:raise RuntimeError('Installed executable verification failed')
    for path in removals:path.unlink()
    shutil.copyfile(compiled/'compiled-python.json',bundle/'compiled-python.json')
    verify(bundle)
    print('Installed and verified '+str(len(manifest['modules']))+' embedded Apollo modules.')

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--bundle',type=Path,required=True)
    parser.add_argument('--compiled',type=Path);parser.add_argument('--verify',action='store_true');args=parser.parse_args()
    if args.verify:verify(args.bundle.resolve(strict=True));print('Compiled module integrity verified.')
    elif args.compiled:install(args.bundle,args.compiled)
    else:parser.error('--compiled is required when installing')

if __name__=='__main__':main()
