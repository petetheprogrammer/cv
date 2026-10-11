"""Source-free customer ABI/import/worker/compiler smoke check; no controller IO."""
import argparse
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--bundle',type=Path,required=True);args=parser.parse_args()
    root=args.bundle.resolve(strict=True)
    manifest=json.loads((root/'compiled-python.json').read_text())
    sys.path[:0]=[str(root/'python'),str(root/'scripts/cv'),str(root/'cv'),str(root/'titan'),str(root/'support')]
    for record in manifest['modules']:
        name=record['module'];path=root/record['file']
        spec=importlib.util.spec_from_file_location(name,path);module=importlib.util.module_from_spec(spec)
        sys.modules[name]=module;spec.loader.exec_module(module)
        assert Path(module.__file__).suffix=='.pyd'
    import worker
    # Compiled scripts use their actual PyInit module name. Start/reconfigure a
    # non-output diagnostic twice to catch extension module reload behavior.
    for _ in range(2):
        script=worker.load_script(str(root/'scripts/cv/frame_diagnostic.pyd'),{})
        assert callable(script.process)
        if callable(getattr(script,'close',None)):script.close()
    from apollo_cv import model_crypto
    cipher=bytes.fromhex('cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919')
    assert model_crypto.decrypt_aes_gcm(bytes(32),bytes(12),cipher,b'')==bytes(16)
    import compiler,import_gpc
    with tempfile.TemporaryDirectory(prefix='apollo-compiled-smoke-') as folder:
        source=Path(folder)/'test.gpc';source.write_text('#pragma METAINFO("Compiled smoke", 1, 0, "Apollo")\nmain { set_val(BUTTON_16, 100.0); }',encoding='utf-8')
        bytecode,_,_=compiler.compile_file(source)
        assert len(bytecode)>0
        assert len(import_gpc.compiler_hash(root/'apollo_titan_program.exe'))==64
    # Fixed argv-based entry point, same contract as the C++ host. EOF must not
    # open capture or load a script. A successful profile reads software only.
    entry='import sys,pathlib,importlib.util; p=pathlib.Path(sys.argv.pop(1)); sys.path.insert(0,str(p.parent)); s=importlib.util.spec_from_file_location(p.stem,p); m=importlib.util.module_from_spec(s); sys.modules[s.name]=m; s.loader.exec_module(m); sys.exit(m.main())'
    for relative,arguments in [('cv/worker.pyd',['--api-path',str(root/'python')]),('support/runtime_profile.pyd',[])]:
        result=subprocess.run([sys.executable,'-I','-c',entry,str(root/relative),*arguments],input=b'',capture_output=True,timeout=30)
        if result.returncode:raise RuntimeError(relative+' failed: '+result.stderr.decode(errors='replace'))
        if relative.startswith('support'):assert json.loads(result.stdout)['python'].startswith('3.12.')
    for path in ('python/apollo_cv','scripts/cv','cv','titan','support'):
        assert not any((root/path).rglob('*.py'))
    print(json.dumps({'compiledImports':len(manifest['modules']),'diagnosticReloads':2,'cipherVector':True,'controllerCompiler':True,'workerEof':True,'profileEntry':True,'sourceFree':True}))

if __name__=='__main__':main()
