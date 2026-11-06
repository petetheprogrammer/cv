import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('customer_models', ROOT / 'tools/stage-customer-models.py')
models = importlib.util.module_from_spec(spec)
spec.loader.exec_module(models)


class CustomerModelsTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.source = self.root / 'external'
        self.source.mkdir()
        (self.root / 'distribution').mkdir()
        (self.root / 'assets/models').mkdir(parents=True)
        self.manifest = b'{"schema":"apollo.aim-model/1","sha256":"' + b'a'*64 + b'"}\n'
        header = json.dumps(dict(version=1, keyId='1'*32, product='auto-swing', kind='onnx', sha256='a'*64, size=4)).encode()
        # Structure-valid, deliberately non-decryptable fixture. Staging must
        # authenticate the reviewed ciphertext hash without needing owner keys.
        self.container = b'APENNX01' + struct.pack('<I',len(header)) + header + b'n'*12 + b'x'*4 + b't'*16
        (self.source / 'mlb-retro-v4.json').write_bytes(self.manifest)
        (self.source / 'mlb-retro-v4.ennx').write_bytes(self.container)
        (self.root / 'assets/models/mlb-retro-v4.json').write_bytes(self.manifest)
        self.item = dict(product='auto-swing', keyId='1'*32, manifest='mlb-retro-v4.json', file='mlb-retro-v4.ennx',
                         manifestSha256=hashlib.sha256(self.manifest).hexdigest(), containerSha256=hashlib.sha256(self.container).hexdigest(),
                         bytes=len(self.container), payloadSha256='a'*64)
        self.recipe()
        self.bundle = self.root / 'bundle'
        self.bundle.mkdir()
        (self.bundle / 'distribution-policy.json').write_text(json.dumps(dict(ownerDevelopment=False, commercialEngineAvailable=True, customerReleaseReady=False)))

    def recipe(self):
        (self.root / 'distribution/customer-models.json').write_text(json.dumps(dict(schema=1,models=[self.item])))

    def test_stages_only_reviewed_bytes_never_vaults_or_training_files(self):
        for name in ('private.dpapi','training.pt','raw.onnx','owner-settings.ini'):
            (self.source/name).write_text('owner only')
        receipt = models.stage(self.source,self.bundle,self.root)
        self.assertEqual(set(receipt), {'mlb-retro-v4.json','mlb-retro-v4.ennx'})
        self.assertEqual({p.name for p in (self.bundle/'models').iterdir()},set(receipt))
        self.assertEqual(models.verified_files(self.bundle/'models',self.root)['mlb-retro-v4.ennx'],self.container)
        with self.assertRaisesRegex(ValueError,'immutable'):
            models.stage(self.source,self.bundle,self.root)

    def test_corruption_or_owner_metadata_rejected_before_copy(self):
        for name in ('mlb-retro-v4.ennx','mlb-retro-v4.json'):
            with self.subTest(name=name):
                path=self.source/name
                original=path.read_bytes()
                path.write_bytes(original+b'changed')
                with self.assertRaisesRegex(ValueError,'reviewed inventory'):
                    models.stage(self.source,self.bundle,self.root)
                self.assertFalse((self.bundle/'models').exists())
                path.write_bytes(original)

    def test_wrong_product_or_key_id_is_rejected_even_with_matching_file_hash(self):
        self.item['keyId']='2'*32
        self.recipe()
        with self.assertRaisesRegex(ValueError,'header'):
            models.stage(self.source,self.bundle,self.root)
        self.item['product']='aim-engine'
        self.recipe()
        with self.assertRaisesRegex(ValueError,'identity'):
            models.stage(self.source,self.bundle,self.root)

    def test_owner_bundle_is_never_modified(self):
        (self.bundle/'distribution-policy.json').write_text(json.dumps(dict(ownerDevelopment=True)))
        with self.assertRaisesRegex(ValueError,'isolated licensed'):
            models.stage(self.source,self.bundle,self.root)
        self.assertFalse((self.bundle/'models').exists())

    def test_managed_customer_bundle_retains_input_checks_without_shipping_weights(self):
        path=self.bundle/'distribution-policy.json'
        policy=json.loads(path.read_text());policy['managedModels']=True;path.write_text(json.dumps(policy))
        self.assertEqual(models.stage(self.source,self.bundle,self.root),{})
        self.assertFalse((self.bundle/'models').exists())
        (self.source/'mlb-retro-v4.ennx').write_bytes(b'corrupt')
        with self.assertRaisesRegex(ValueError,'reviewed inventory'):
            models.stage(self.source,self.bundle,self.root)

    def test_public_calibration_changes_only_manifest_identity(self):
        old=json.loads((ROOT/'assets/calibrations/mlb-retro-v4.json').read_text())
        new=json.loads((ROOT/'assets/calibrations/mlb-retro-v4-customer.json').read_text())
        public=(ROOT/'assets/models/mlb-retro-v4.json').read_bytes()
        self.assertEqual(new['model_sha256'],hashlib.sha256(public).hexdigest())
        new['model_sha256']=old['model_sha256']
        self.assertEqual(new,old)
        self.assertNotIn(b'C:',public)
        self.assertNotIn('dataset_sources',json.loads(public))


if __name__ == '__main__':
    unittest.main()
