"""Customer embedding keeps exact source provenance and development files safe."""
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('embedded_installer', ROOT/'tools/install-protected-python.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)
build = installer.build


class EmbeddedDistributionTests(unittest.TestCase):
    def test_only_object_compilation_uses_cache_and_keeps_stable_relative_paths(self):
        with patch.object(build.subprocess, 'run') as run:
            build.compile_object(Path('gcc.exe'), Path('headers'), Path('unique-build'),
                                 {'CMAKE_CXX_COMPILER_LAUNCHER':'verified-cache.exe'})
            args,kwargs=run.call_args
            self.assertEqual(args[0][:2], ['verified-cache.exe','gcc.exe'])
            self.assertEqual(args[0][-4:], ['-Iheaders','module.c','-o','module.o'])
            self.assertEqual(kwargs['cwd'],Path('unique-build'))
            self.assertTrue(kwargs['check'])
        with patch.object(build.subprocess,'run') as run:
            build.compile_object(Path('gcc.exe'), Path('headers'), Path('fresh'), {})
            self.assertEqual(run.call_args.args[0][0],'gcc.exe')

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        self.compiled = self.root/'compiled'
        self.bundle = self.root/'bundle'
        self.compiled.mkdir(); self.bundle.mkdir()
        executable = self.compiled/build.EXECUTABLE
        executable.parent.mkdir(); executable.write_bytes(b'inert-embedded-fixture')
        self.manifest = dict(schema=2, python='3.12', platform='win_amd64',
            executable=dict(file=build.EXECUTABLE, sha256=build.digest(executable)),
            buildInputs={path:build.digest(ROOT/path) for path in build.BUILD_INPUTS},
            modules=[dict(source=source.relative_to(ROOT).as_posix(), sourceSha256=build.digest(source),
                          file=relative, module=name) for source,relative,name in build.inputs()])
        self.save()
        (self.bundle/'distribution-policy.json').write_text(json.dumps(dict(ownerDevelopment=False,internalTools=False)))

    def save(self):
        (self.compiled/'compiled-python.json').write_text(json.dumps(self.manifest))

    def test_installs_one_executable_removes_own_sources_and_extensions_preserves_dependencies(self):
        for source,relative,_ in build.inputs():
            target=self.bundle/relative
            target.parent.mkdir(parents=True,exist_ok=True)
            (target.parent/source.name).write_bytes(b'private-source-fixture')
            target.with_suffix('.pyd').write_bytes(b'old-extension-fixture')
        upstream=self.bundle/'python-runtime/Lib/site-packages/upstream.pyd'
        upstream.parent.mkdir(parents=True); upstream.write_bytes(b'unchanged-dependency')
        installer.install(self.bundle,self.compiled)
        self.assertEqual(installer.verify(self.bundle),self.manifest)
        self.assertEqual(upstream.read_bytes(),b'unchanged-dependency')
        for folder in ('python/apollo_cv','scripts/cv','titan','cv','support'):
            for suffix in ('*.py','*.pyd'):
                self.assertFalse(list((self.bundle/folder).rglob(suffix)))
        self.assertEqual((self.bundle/build.EXECUTABLE).read_bytes(),b'inert-embedded-fixture')

    def test_owner_bundle_refused_before_changes(self):
        (self.bundle/'distribution-policy.json').write_text(json.dumps(dict(ownerDevelopment=True,internalTools=True)))
        with self.assertRaisesRegex(ValueError,'owner development'):
            installer.install(self.bundle,self.compiled)
        self.assertFalse((self.bundle/build.EXECUTABLE).exists())

    def test_stale_source_refused_before_changes(self):
        self.manifest['modules'][0]['sourceSha256']='0'*64; self.save()
        with self.assertRaisesRegex(ValueError,'source revision'):
            installer.install(self.bundle,self.compiled)
        self.assertFalse((self.bundle/build.EXECUTABLE).exists())

    def test_changed_executable_rejected(self):
        (self.compiled/build.EXECUTABLE).write_bytes(b'changed')
        with self.assertRaisesRegex(ValueError,'executable integrity'):
            installer.verify(self.compiled)

    def test_changed_bootstrap_or_module_identity_rejected(self):
        self.manifest['buildInputs']['tools/embedded-python/bootstrap.py']='0'*64; self.save()
        with self.assertRaisesRegex(ValueError,'build inputs'):
            installer.verify(self.compiled)
        self.manifest['buildInputs']['tools/embedded-python/bootstrap.py']=build.digest(ROOT/'tools/embedded-python/bootstrap.py')
        self.manifest['modules'][0]['module']='unreviewed_module'; self.save()
        with self.assertRaisesRegex(ValueError,'source revision'):
            installer.verify(self.compiled)

    def test_duplicate_and_traversing_module_entries_rejected(self):
        for file in (self.manifest['modules'][1]['file'],'../outside.py'):
            self.manifest['modules'][0]['file']=file; self.save()
            with self.assertRaisesRegex(ValueError,'allowlist'):
                installer.verify(self.compiled)

    def test_executable_path_cannot_be_redirected_by_manifest(self):
        self.manifest['executable']['file']='../outside.exe'; self.save()
        with self.assertRaisesRegex(ValueError,'executable integrity'):
            installer.verify(self.compiled)
        with self.assertRaisesRegex(ValueError,'escapes'):
            installer.checked(self.bundle,'../outside.exe')


if __name__ == '__main__':
    unittest.main()
