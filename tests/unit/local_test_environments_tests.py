import importlib.util
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import local_test_environments as envs


@unittest.skipUnless(os.name == 'nt', 'Windows installed environment locking')
class EnvironmentTests(unittest.TestCase):
    def test_cold_warm_changed_pins_corruption_and_incomplete_install(self):
        with tempfile.TemporaryDirectory() as folder:
            base = Path(folder)
            root = base / 'source'
            root.mkdir()
            for pin in ['tools/Prepare-TestEnvironment.ps1', 'tools/local_test_environments.py',
                        'tools/local_ci_cache.py', 'tools/setup-cv.ps1', 'tools/test-requirements.txt']:
                path = root / pin
                path.parent.mkdir(exist_ok=True)
                path.write_text(pin)
            cache = base / 'cache'
            builds = []
            def build(kind, path):
                builds.append(path)
                path.mkdir()
                (path / 'python.exe').write_bytes(b'verified interpreter')
            runtime = {'version': 'fixture'}
            first = envs.prepare(root, cache, ['tests'], runtime, build)
            self.assertEqual(first, envs.prepare(root, cache, ['tests'], runtime, build))
            self.assertEqual(len(builds), 1)
            self.assertNotEqual(envs.cache_key(root, 'tests', runtime),
                                envs.cache_key(root, 'tests', {'version':'changed'}))
            (root / 'tools/test-requirements.txt').write_text('new pins')
            second = envs.prepare(root, cache, ['tests'], runtime, build)
            self.assertNotEqual(first, second)
            self.assertEqual(len(builds), 2)
            (second['tests'] / 'python.exe').write_bytes(b'changed')
            with self.assertRaisesRegex(ValueError, 'checksum mismatch'):
                envs.prepare(root, cache, ['tests'], runtime, build)
            (root / 'tools/test-requirements.txt').write_text('third pins')
            with self.assertRaisesRegex(RuntimeError, 'interrupted'):
                envs.prepare(root, cache, ['tests'], runtime, lambda *a: (_ for _ in ()).throw(RuntimeError('interrupted')))
            with self.assertRaisesRegex(ValueError, 'Incomplete environment'):
                envs.prepare(root, cache, ['tests'], runtime, build)

    def test_attachment_uses_exact_stable_path_and_never_replaces_existing_paths(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            target = root / 'stable'
            target.mkdir()
            (target / 'sentinel').write_text('keep')
            checkout = root / 'checkout'
            checkout.mkdir()
            try:
                envs.attach(checkout, {'tests': target})
                for name in ('ApolloPython', 'ApolloTraining', 'ApolloAnnotation'):
                    link = checkout / '.deps' / name
                    self.assertTrue(link.is_junction())
                    self.assertEqual(link.resolve(), target.resolve())
                with self.assertRaises(ValueError): envs.attach(checkout, {'tests': target})
            finally:
                for name in ('ApolloPython', 'ApolloTraining', 'ApolloAnnotation'):
                    link = checkout / '.deps' / name
                    if link.is_junction(): link.rmdir()
            self.assertEqual((target / 'sentinel').read_text(), 'keep')


if __name__ == '__main__': unittest.main()
