import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import subprocess
import os

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('prepare_delivery', ROOT/'tools/prepare-model-delivery.py')
delivery = importlib.util.module_from_spec(spec)
spec.loader.exec_module(delivery)


class PreparationTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(); self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.manifest = self.root/'ball.json'
        self.manifest.write_text(json.dumps(dict(schema='apollo.aim-model/1', name='Ball', model='ball.onnx', sha256='a'*64)))
        self.header = dict(version=1, keyId='1'*32, product='auto-swing', kind='onnx', sha256='a'*64, size=4)
        self.cipher()

    def cipher(self):
        header = json.dumps(self.header).encode()
        (self.root/'ball.ennx').write_bytes(b'APENNX01'+struct.pack('<I', len(header))+header+b'n'*12+b'x'*4+b't'*16)

    def prepare(self, **kwargs):
        return delivery.prepare(self.manifest, self.root/'out', 'auto-swing', 'default', 'v1', 'mlb-v1', **kwargs)

    def test_only_public_ciphertext_and_matching_calibrations_are_staged(self):
        (self.root/'private.dpapi').write_text('not included')
        (self.root/'ball.onnx').write_text('not included')
        path = self.root/'calibration.json'
        path.write_text(json.dumps(dict(schema='apollo.swing-contact/1', model_sha256=hashlib.sha256(self.manifest.read_bytes()).hexdigest())))
        b = self.prepare(calibrations={'retro-titan-1': path}, timings={'retro-titan-1': -12})
        self.assertEqual({p.name for p in (self.root/'out').iterdir()}, {'bundle.json', 'ball.json', 'ball.ennx', 'calibration-retro-titan-1.json'})
        for f in b['files']:
            data = (self.root/'out'/f['name']).read_bytes()
            self.assertEqual(f['bytes'], len(data)); self.assertEqual(f['sha256'], hashlib.sha256(data).hexdigest())
        calibration = json.loads((self.root/'out'/'calibration-retro-titan-1.json').read_text())
        self.assertEqual(calibration['default_timing_adjustment_ms'], -12)
        with self.assertRaisesRegex(ValueError, 'immutable'):
            self.prepare()

    def test_private_paths_and_wrong_script_are_rejected_before_writes(self):
        original = self.manifest.read_text()
        self.manifest.write_text(original[:-1]+', "dataset_sources": ["C:/secret"]}')
        with self.assertRaises(ValueError): self.prepare()
        self.assertFalse((self.root/'out').exists())
        self.manifest.write_text(original)
        self.header['product'] = 'aim-engine'; self.cipher()
        with self.assertRaisesRegex(ValueError, 'script'): self.prepare()

    def test_calibration_cannot_cross_model_identity(self):
        path = self.root/'cal.json'; path.write_text(json.dumps(dict(schema='apollo.swing-contact/1', model_sha256='b'*64)))
        with self.assertRaisesRegex(ValueError, 'exact public'): self.prepare(calibrations={'retro-titan-1': path})
        self.assertFalse((self.root/'out').exists())

    def test_path_traversal_and_plaintext_are_rejected(self):
        self.assertFalse(delivery.safe('../x')); self.assertFalse(delivery.safe('C:/x')); self.assertFalse(delivery.safe('x/y'))
        m = json.loads(self.manifest.read_text()); m['model'] = '../ball.onnx'; self.manifest.write_text(json.dumps(m))
        with self.assertRaises(ValueError): self.prepare()

    def test_game_name_is_public_metadata_and_invalid_labels_do_not_stage(self):
        for name in ('', '  ', 'a'*81, 'bad\nlabel'):
            with self.assertRaisesRegex(ValueError, 'display name'):
                self.prepare(display_name=name)
            self.assertFalse((self.root/'out').exists())
        self.header['product']='aim-engine';self.cipher()
        b=delivery.prepare(self.manifest,self.root/'out','aim-engine','overwatch','v1','ow-v1',display_name='Overwatch')
        self.assertEqual(b['target'],'overwatch');self.assertEqual(b['displayName'],'Overwatch')
        self.assertEqual(json.loads((self.root/'out'/'bundle.json').read_text())['displayName'],'Overwatch')

    @unittest.skipUnless(os.name == 'nt', 'Windows host staging script')
    def test_host_installer_copies_only_inventory_and_never_assigns_or_overwrites(self):
        bundle=self.prepare()
        (self.root/'out'/'private.dpapi').write_text('excluded')
        artifacts=self.root/'artifacts';artifacts.mkdir()
        command=['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(ROOT/'server/scripts/Install-ModelVersion.ps1'),
                 '-PreparedVersion',str(self.root/'out'),'-ArtifactRoot',str(artifacts)]
        result=subprocess.run(command,capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertEqual(result.returncode,0,result.stderr)
        receipt=json.loads(result.stdout);self.assertEqual(receipt['result'],'staged-not-assigned')
        target=artifacts/'model-delivery'/'versions'/bundle['id']
        self.assertEqual({f.name for f in target.iterdir()},{'bundle.json','ball.json','ball.ennx'})
        self.assertFalse((artifacts/'model-delivery'/'assignments.json').exists())
        repeated=subprocess.run(command,capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertNotEqual(repeated.returncode,0)
        self.assertIn('Model versions are immutable',repeated.stderr)

    @unittest.skipUnless(os.name == 'nt', 'Windows host staging script')
    def test_host_installer_uses_its_own_inbox_modules_with_foreign_module_path(self):
        self.prepare()
        artifacts=self.root/'artifacts';artifacts.mkdir()
        foreign=self.root/'foreign-modules';foreign.mkdir()
        environment=dict(os.environ,PSModulePath=str(foreign))
        result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(ROOT/'server/scripts/Install-ModelVersion.ps1'),
                               '-PreparedVersion',str(self.root/'out'),'-ArtifactRoot',str(artifacts)],env=environment,
                              capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertEqual(result.returncode,0,result.stderr)
        self.assertEqual(json.loads(result.stdout)['result'],'staged-not-assigned')
        self.assertFalse((artifacts/'model-delivery'/'assignments.json').exists())

    @unittest.skipUnless(os.name == 'nt', 'Windows host staging script')
    def test_host_installer_refuses_corrupt_bytes_before_creating_version(self):
        self.prepare();(self.root/'out'/'ball.ennx').write_bytes(b'corrupt')
        artifacts=self.root/'artifacts';artifacts.mkdir()
        result=subprocess.run(['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(ROOT/'server/scripts/Install-ModelVersion.ps1'),
                               '-PreparedVersion',str(self.root/'out'),'-ArtifactRoot',str(artifacts)],capture_output=True,text=True,creationflags=subprocess.CREATE_NO_WINDOW)
        self.assertNotEqual(result.returncode,0)
        self.assertIn('Prepared model bytes do not match the approved inventory',result.stderr)
        self.assertFalse((artifacts/'model-delivery').exists())


if __name__ == '__main__': unittest.main()
