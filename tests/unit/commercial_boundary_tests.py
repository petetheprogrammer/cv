"""Customer artifacts cannot supply the editable owner prototype to custom Python.

Historical source copies cannot be made secret retroactively. These tests cover
the new distribution/execution contract, not DRM of arbitrary Python code.
"""
import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from types import SimpleNamespace
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('commercial_boundary_worker', ROOT / 'tools/cv/worker.py')
worker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(worker)


class CommercialBoundaryTests(unittest.TestCase):
    def test_renamed_customer_adapter_only_produces_raw_measurements(self):
        source = (ROOT / 'distribution/customer-scripts/mlb_auto_swing.py').read_text(encoding='utf-8')
        with tempfile.TemporaryDirectory() as directory:
            copied = Path(directory) / 'my_custom_strategy.py'
            copied.write_text(source + '\n# renamed and edited\n',encoding='utf-8')
            sys.path[:0]=[str(ROOT/'python'),str(ROOT/'scripts/cv')]
            loaded=worker.load_script(copied, {'swing_enabled':True,'swing_pci_enabled':True})
            try:
                result=loaded.process(np.zeros((240,320,3),np.uint8),SimpleNamespace(captured_ns=1,sequence=1,preview_requested=False))
                self.assertEqual(result.feedback[:4],b'APBD')
                self.assertEqual(len(result.feedback),60)
                self.assertNotIn(result.feedback[:4],(b'APSW',b'APAI',b'APMG'))
                self.assertFalse(hasattr(loaded,'SwingEngine'))
                self.assertFalse(hasattr(loaded,'swing_deadline'))
            finally:loaded.close()

    def test_protected_start_commands_are_not_accepted_by_python_runner(self):
        command = dict(version=1, command='start', deviceIndex=0, scriptPath='', settings={}, width=32, height=24, fps=60)
        for field in ('product', 'package', 'executionKind'):
            with self.subTest(field=field), self.assertRaisesRegex(ValueError, 'Unexpected start command fields'):
                worker.validate_start(dict(command, **{field: 'auto-swing'}))

    def test_custom_python_remains_supported(self):
        with tempfile.TemporaryDirectory() as directory:
            script = Path(directory) / 'custom.py'
            script.write_text('def process(frame, context):\n    return frame\n')
            loaded = worker.load_script(script, {})
            self.assertEqual(loaded.process('fixture', None), 'fixture')

    def test_release_configuration_rejects_development_bypass(self):
        cmake = ROOT / '.tools/bootstrap/Scripts/cmake.exe'
        self.assertTrue(cmake.is_file(), 'Pinned CMake is required; missing verification is not a pass')
        with tempfile.TemporaryDirectory(prefix='apollo-release-guard-') as directory:
            env = dict(os.environ)
            env['PATH'] = str(cmake.parent) + os.pathsep + env.get('PATH', '')
            result = subprocess.run([str(cmake), '--preset', 'windows-local', '-B', directory, '-DAPOLLO_DEVELOPMENT=ON'],
                                    cwd=ROOT, env=env, capture_output=True, text=True, timeout=90)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('APOLLO_DEVELOPMENT is forbidden outside Debug builds', result.stderr + result.stdout)


if __name__ == '__main__':
    unittest.main()
