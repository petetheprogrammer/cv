"""Test the real packaging guard using disposable bundles, no personal data."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]


class InternalToolsDistributionTests(unittest.TestCase):
    def guard(self, directory):
        return subprocess.run(['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File',
                               str(ROOT / 'tools/Assert-InternalToolsDistribution.ps1'),
                               '-BundleRoot', directory], capture_output=True, text=True, timeout=20)

    @staticmethod
    def policy(directory, value):
        (Path(directory) / 'distribution-policy.json').write_text(json.dumps(value))

    def test_explicitly_disabled_clean_bundle_passes(self):
        with tempfile.TemporaryDirectory() as directory:
            self.policy(directory, {'internalTools': False, 'networkTiming': True})
            result = self.guard(directory)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_internal_or_missing_policy_fails(self):
        for policy in ({'internalTools': True}, {}, {'internalTools': 'false'},
                       {'internalTools': False}, {'internalTools': False, 'networkTiming': False},
                       {'internalTools': False, 'networkTiming': 'true'}):
            with self.subTest(policy=policy), tempfile.TemporaryDirectory() as directory:
                self.policy(directory, policy)
                self.assertNotEqual(self.guard(directory).returncode, 0)
        with tempfile.TemporaryDirectory() as directory:
            self.assertNotEqual(self.guard(directory).returncode, 0)

    def test_stale_tools_rejected_without_deleting_them(self):
        for entry in ('aim', 'annotation', 'network_probe.exe'):
            with self.subTest(entry=entry), tempfile.TemporaryDirectory() as directory:
                self.policy(directory, {'internalTools': False, 'networkTiming': True})
                path = Path(directory) / entry
                if path.suffix:
                    path.write_bytes(b'not executable')
                else:
                    path.mkdir()
                    (path / 'user-fixture.txt').write_text('keep')
                result = self.guard(directory)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('contains internal tools', result.stderr)
                self.assertTrue(path.exists())


if __name__ == '__main__':
    unittest.main()
