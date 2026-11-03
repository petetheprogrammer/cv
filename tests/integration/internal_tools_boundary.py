"""Exercise the real customer executable; isolated settings and no hardware output."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
args = None


class InternalToolsBoundary(unittest.TestCase):
    def run_apollo(self, *arguments):
        return subprocess.run([args.apollo, *map(str, arguments)], capture_output=True,
                              text=True, timeout=20, env=dict(os.environ,
                              # Use the same native display as desktop_smoke:
                              # offscreen's 800x800 virtual screen clamps the
                              # existing 1400x850 layout round-trip assertion.
                              QT_QPA_PLATFORM='windows', APOLLO_TEST_NO_HARDWARE='1',
                              APOLLO_INTERNAL_TOOLS='1', APOLLO_DEVELOPMENT='1'))

    def test_customer_rejects_dataset_cli_route_before_settings_access(self):
        for option in ('--show-datasets',):
            with self.subTest(option=option), tempfile.TemporaryDirectory() as directory:
                settings = Path(directory) / 'must-not-be-created'
                result = self.run_apollo(option, '--settings-dir', settings)
                self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
                self.assertIn('Unknown option', result.stderr)
                self.assertFalse(settings.exists())

    def test_customer_can_open_netx_without_starting_monitoring_or_timing(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            settings = root / 'settings'
            settings.mkdir()
            # A stale or hand-edited preference cannot opt a customer in.
            (settings / 'netx.ini').write_text('[General]\nmonitoring=true\nfollow=true\n')
            result = self.run_apollo('--show-network-timing', '--smoke-test', root)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads((root / 'results.json').read_text())
            self.assertTrue(report['passed'])
            self.assertTrue(report['networkTimingPresent'])
            self.assertFalse(report['internalToolsPresent'])
            self.assertFalse(report['networkMonitoringStarted'])
            self.assertFalse(report['networkTimingFollowEnabled'])
            for name in ('annotation.ini', 'training.ini'):
                self.assertFalse((settings / name).exists())

    def test_no_hardware_verification_rejects_connection_and_hardware_report(self):
        for option in (['--connect'], ['--hardware-report', 'must-not-exist.json']):
            with self.subTest(option=option), tempfile.TemporaryDirectory() as directory:
                settings = Path(directory) / 'must-not-be-created'
                result = self.run_apollo('--smoke-test', settings, *option)
                self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
                self.assertIn('forbidden in no-hardware verification', result.stderr)
                self.assertFalse(settings.exists())

    def test_real_desktop_smoke_and_restart_preserve_internal_tool_data(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            settings = root / 'settings'
            settings.mkdir()
            originals = {}
            for name in ('annotation.ini', 'training.ini', 'netx.ini'):
                path = settings / name
                originals[path] = b'[General]\nretained_test_data=keep-this-value\n'
                path.write_bytes(originals[path])
            result = self.run_apollo('--smoke-test', root)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            report = json.loads((root / 'results.json').read_text())
            self.assertTrue(report['passed'])
            self.assertFalse(report['internalToolsPresent'])
            self.assertTrue(report['networkTimingPresent'])
            self.assertFalse(report['networkMonitoringStarted'])
            self.assertFalse(report['networkTimingFollowEnabled'])
            self.assertTrue(report['workspaceVisibleAndIdle'])
            result = self.run_apollo('--verify-layout', root)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            for path, value in originals.items():
                self.assertEqual(path.read_bytes(), value)

    def test_customer_start_does_not_create_internal_settings(self):
        with tempfile.TemporaryDirectory() as directory:
            result = self.run_apollo('--smoke-test', directory)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            for name in ('annotation.ini', 'training.ini', 'netx.ini'):
                self.assertFalse((Path(directory) / 'settings' / name).exists())

    def test_build_policy_rejects_internal_tools_in_every_non_debug_configuration(self):
        for config in ('Release', 'RelWithDebInfo', 'MinSizeRel', ''):
            with self.subTest(config=config):
                result = subprocess.run([args.cmake, '-DAPOLLO_INTERNAL_TOOLS=ON',
                                         '-DCMAKE_BUILD_TYPE=' + config, '-P',
                                         str(ROOT / 'cmake/InternalTools.cmake')],
                                        capture_output=True, text=True, timeout=10)
                self.assertNotEqual(result.returncode, 0)
                self.assertIn('forbidden outside Debug', result.stderr)

    def test_build_policy_allows_explicit_private_debug_tools(self):
        result = subprocess.run([args.cmake, '-DAPOLLO_INTERNAL_TOOLS=ON',
                                 '-DCMAKE_BUILD_TYPE=Debug', '-P',
                                 str(ROOT / 'cmake/InternalTools.cmake')],
                                capture_output=True, text=True, timeout=10)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--apollo', required=True)
    parser.add_argument('--cmake', required=True)
    args = parser.parse_args()
    unittest.main(argv=[__file__], verbosity=2)
