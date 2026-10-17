"""Source-free customer ABI/import/worker/compiler smoke check; no controller IO."""
import argparse
import importlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--bundle',type=Path,required=True);args=parser.parse_args()
    root=args.bundle.resolve(strict=True)
    executable=root/'python-runtime/apollo_python.exe'
    if Path(sys.executable).resolve()!=executable:
        raise SystemExit(subprocess.call([str(executable),'-I','-B',__file__,'--bundle',str(root)]))
    manifest=json.loads((root/'compiled-python.json').read_text())
    assert manifest['schema']==2
    assert Path(sys._apollo_bundle)==root
    for record in manifest['modules']:
        name=record['module'];path=root/record['file']
        assert name in sys.builtin_module_names
        module=importlib.import_module(name)
        assert module.__loader__ is importlib.machinery.BuiltinImporter
        assert Path(module.__file__)==path and not path.exists()
    import worker
    # Compiled scripts use their actual PyInit module name. Start/reconfigure a
    # non-output diagnostic twice to catch extension module reload behavior.
    for _ in range(2):
        script=worker.load_script(str(root/'scripts/cv/frame_diagnostic.py'),{})
        assert callable(script.process)
        if callable(getattr(script,'close',None)):script.close()
    command=dict(version=1,command='start',deviceIndex=0,scriptPath=str(root/'scripts/cv/frame_diagnostic.pyd'),settings={},width=32,height=24,fps=60)
    worker.validate_start(command)
    from _apollo_embed import module_for_path
    assert module_for_path(root/'scripts/cv/frame_diagnostic.py')=='frame_diagnostic'
    assert module_for_path(root.parent/'other/scripts/cv/frame_diagnostic.py') is None
    assert module_for_path('scripts/cv/frame_diagnostic.py') is None
    assert module_for_path(root/'scripts/cv/unknown.py') is None
    for field in ('product','package','executionKind'):
        try:worker.validate_start(dict(command,**{field:'auto-swing'}))
        except ValueError:pass
        else:raise AssertionError('Embedded worker accepted commercial authority')
    # The commercial adapter still emits measurements, not controller output.
    import numpy as np
    from types import SimpleNamespace
    script=worker.load_script(root/'scripts/cv/mlb_auto_swing.py',{})
    try:
        result=script.process(np.zeros((240,320,3),np.uint8),SimpleNamespace(captured_ns=1,sequence=1,preview_requested=False))
        assert result.feedback[:4]==b'APBD' and len(result.feedback)==60
    finally:script.close()
    from apollo_cv import model_crypto
    cipher=bytes.fromhex('cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919')
    assert model_crypto.decrypt_aes_gcm(bytes(32),bytes(12),cipher,b'')==bytes(16)
    import compiler,import_gpc
    with tempfile.TemporaryDirectory(prefix='apollo-compiled-smoke-') as folder:
        source=Path(folder)/'test.gpc';source.write_text('#pragma METAINFO("Compiled smoke", 1, 0, "Apollo")\nmain { set_val(BUTTON_16, 100.0); }',encoding='utf-8')
        bytecode,_,_=compiler.compile_file(source)
        assert len(bytecode)>0
        assert len(import_gpc.compiler_hash(root/'apollo_titan_program.exe'))==64
        # Imported modules must beat a writable cwd/PYTHONPATH lookalike.
        (Path(folder)/'worker.py').write_text('raise RuntimeError("shadow module loaded")')
        result=subprocess.run([str(executable),'-I','-c','import worker,sys; assert worker.__name__ in sys.builtin_module_names'],
            cwd=folder,env=dict(os.environ,PYTHONPATH=folder),capture_output=True,timeout=30)
        assert result.returncode==0,result.stderr
    # Fixed argv-based entry point, same contract as the C++ host. EOF must not
    # open capture or load a script. A successful profile reads software only.
    for relative,arguments in [('cv/worker.py',['--api-path',str(root/'python')]),('support/runtime_profile.py',[])]:
        result=subprocess.run([str(executable),'-I','--apollo-module',relative,*arguments],input=b'',capture_output=True,timeout=30)
        if result.returncode:raise RuntimeError(relative+' failed: '+result.stderr.decode(errors='replace'))
        if relative.startswith('support'):assert json.loads(result.stdout)['python'].startswith('3.12.')
    for entry in ('../cv/worker.py','cv/unknown.py','scripts/cv/mlb_auto_swing.py'):
        result=subprocess.run([str(executable),'--apollo-module',entry],input=b'',capture_output=True,timeout=30)
        assert result.returncode!=0 and b'Unknown embedded Apollo entry' in result.stderr
    for path in ('python/apollo_cv','scripts/cv','cv','titan','support'):
        for suffix in ('*.py','*.pyc','*.pyd'):
            assert not any((root/path).rglob(suffix))
    print(json.dumps({'embeddedImports':len(manifest['modules']),'diagnosticReloads':2,'cipherVector':True,'controllerCompiler':True,'workerEof':True,'profileEntry':True,'sourceFree':True,'noLooseApolloPyds':True,'shadowImportsRejected':True,'commercialBoundaryPreserved':True}))

if __name__=='__main__':main()
