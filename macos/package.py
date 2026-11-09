#!/usr/bin/env python3
"""Package the local Apple Silicon build with replaceable dynamic libraries.

Homebrew dependencies must already be installed. No downloads or release upload.
Only the selected generated destination bundle is replaced after validation.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

def run(*args):
    return subprocess.check_output([str(x) for x in args], text=True, stderr=subprocess.STDOUT)

def macho(path):
    if path.is_symlink() or not path.is_file():
        return False
    with path.open('rb') as file:
        return file.read(4) in (b'\xcf\xfa\xed\xfe', b'\xfe\xed\xfa\xcf', b'\xca\xfe\xba\xbe')

def deps(path):
    own=run('otool','-D',path).splitlines()[1:]
    return [line.strip().split(' (compatibility')[0] for line in run('otool', '-L', path).splitlines()[1:]
            if line.strip().split(' (compatibility')[0] not in own]

def main():
    root=Path(__file__).resolve().parent.parent
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build',type=Path,default=root/'build-mac')
    parser.add_argument('--output',type=Path,default=root/'dist'/'Apollo Remote Play.app')
    args=parser.parse_args();source=args.build.resolve()/'ApolloRemotePlay.app';output=args.output.resolve()
    if output.suffix!='.app' or output==source or not source.is_dir():
        parser.error('Use an existing build and a different .app output path.')
    brew=Path(run('brew','--prefix').strip());cellar=Path(run('brew','--cellar').strip()).resolve()
    receipts=set();queue=[source/'Contents/MacOS/ApolloRemotePlay'];seen=set()
    while queue:
        binary=queue.pop().resolve()
        if binary in seen:continue
        seen.add(binary)
        if binary.is_relative_to(cellar):
            parts=binary.relative_to(cellar).parts;receipts.add(cellar/parts[0]/parts[1])
        for dependency in deps(binary):
            if dependency.startswith(str(brew)) and Path(dependency).exists():queue.append(Path(dependency))
    output.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='apollo-package-',dir=output.parent) as temp:
        bundle=Path(temp)/output.name;shutil.copytree(source,bundle,symlinks=True)
        print(run(brew/'opt/qtbase/bin/macdeployqt',bundle,'-verbose=1'),end='')
        licenses=bundle/'Contents/Resources/licenses';licenses.mkdir(parents=True,exist_ok=True)
        # Homebrew's macdeployqt can omit this file. Paths are relative to
        # Contents on macOS: https://doc.qt.io/qt-6/qt-conf.html
        (bundle/'Contents/Resources/qt.conf').write_text('[Paths]\nPrefix = .\nPlugins = PlugIns\nLibraries = Frameworks\n')
        # Qt's deployment also adds plugin dependencies: collect their receipts.
        for binary in bundle.rglob('*'):
            if not macho(binary):continue
            framework_root=bundle/'Contents/Frameworks'
            if binary.is_relative_to(framework_root) and len(run('otool','-D',binary).splitlines())>1:
                run('install_name_tool','-id','@rpath/'+str(binary.relative_to(framework_root)),binary)
            for dependency in deps(binary):
                if dependency.startswith(str(brew)):
                    raise RuntimeError(f'Unbundled dependency in {binary.name}: {dependency}')
            name=binary.name
            # Deployed Qt plugins/other libraries retain their source basename.
            for candidate in cellar.glob('*/*/lib/'+name):
                receipts.add(candidate.parents[1])
        manifest=[]
        for receipt in sorted(receipts):
            destination=licenses/receipt.parent.name;destination.mkdir(exist_ok=True)
            manifest.append({'package':receipt.parent.name,'version':receipt.name})
            candidates=list(receipt.glob('LICENSE*'))+list(receipt.glob('COPYING*'))+list(receipt.glob('NOTICE*'))+list(receipt.glob('sbom*'))
            candidates+=list(receipt.glob('share/licenses/**/*'))+list(receipt.glob('share/qt/sbom/*'))
            for file in candidates:
                if file.is_file():shutil.copy2(file,destination/(str(file.relative_to(receipt)).replace('/','_')))
        (licenses/'dependency-versions.json').write_text(json.dumps(manifest,indent=2)+'\n')
        shutil.copy2(root/'THIRD_PARTY_NOTICES.md',licenses/'Apollo-Third-Party-Notices.md')
        shutil.copy2(root/'docs/apollo-macos-remote-play.md',bundle/'Contents/Resources/Read Me.md')
        minimum=(14,0)
        binaries=[p for p in bundle.rglob('*') if macho(p)]
        for binary in binaries:
            for version in re.findall(r'\bminos\s+(\d+(?:\.\d+)+)',run('vtool','-show-build',binary)):
                minimum=max(minimum,tuple(int(x) for x in version.split('.')))
        import plistlib
        plist=bundle/'Contents/Info.plist'
        info=plistlib.loads(plist.read_bytes());info['LSMinimumSystemVersion']='.'.join(map(str,minimum));plist.write_bytes(plistlib.dumps(info))
        for binary in binaries:
            run('codesign','--force','--sign','-',binary)
        run('codesign','--force','--deep','--sign','-',bundle)
        run('codesign','--verify','--deep','--strict',bundle)
        # Actual process launch exercises bundled Qt plugins, SDL and decoders.
        subprocess.run([str(bundle/'Contents/MacOS/ApolloRemotePlay'),'--smoke-test'],check=True,timeout=15)
        backup=Path(temp)/'previous.app'
        if output.exists():os.rename(output,backup)
        os.rename(bundle,output)
        print(f'Packaged {output} (macOS {info["LSMinimumSystemVersion"]}+, {len(binaries)} Mach-O files; no Homebrew load paths).')

if __name__=='__main__':main()
