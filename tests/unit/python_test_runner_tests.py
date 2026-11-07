import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('python_runner', ROOT / 'tools/run-python-tests.py')
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


class PythonRunnerTests(unittest.TestCase):
    def test_nested_scheduler_fixtures_run_after_parallel_workers_finish(self):
        with tempfile.TemporaryDirectory() as folder:
            seen = []
            def run_file(root, output, test):
                seen.append(test.name)
                return dict(file=test.name, exit=0, tests=1, failures=0, errors=0, skipped=0)
            with patch.object(runner, 'run_file', run_file):
                self.assertEqual(runner.run_suite(Path(folder), Path(folder)/'results',
                    [Path('cpp_ci_tests.py'), Path('normal_tests.py')], 2), 0)
            self.assertEqual(seen, ['normal_tests.py', 'cpp_ci_tests.py'])

    def test_workers_overlap_with_a_hard_concurrency_bound_and_keep_failure(self):
        for jobs in (2, 8, 16):
            with self.subTest(jobs=jobs), tempfile.TemporaryDirectory() as folder:
                root = Path(folder)
                lock = threading.Lock()
                barrier = threading.Barrier(jobs)
                active = 0
                maximum = 0
                def run_file(root, output, test):
                    nonlocal active, maximum
                    with lock:
                        active += 1
                        maximum = max(maximum, active)
                    barrier.wait(timeout=10)
                    time.sleep(.01)
                    with lock: active -= 1
                    return dict(file=test.name, exit=int(test.name=='bad_tests.py'), tests=1,
                                failures=int(test.name=='bad_tests.py'), errors=0, skipped=0)
                with patch.object(runner, 'run_file', run_file):
                    tests = [Path(f'ok_{i}_tests.py') for i in range(jobs * 2 - 1)] + [Path('bad_tests.py')]
                    self.assertEqual(runner.run_suite(root, root/'results', tests, jobs), 1)
                self.assertEqual(maximum, jobs)
                summary = json.loads((root/'results/summary.json').read_text())
                self.assertEqual(summary['totals']['passed'], jobs * 2 - 1)
                self.assertEqual(summary['totals']['failures'], 1)
                self.assertEqual(summary['jobs'], jobs)
                with self.assertRaisesRegex(ValueError, 'fresh'):
                    runner.run_suite(root, root/'results', [], 1)
                for invalid in (0, 17):
                    with self.assertRaises(ValueError): runner.run_suite(root, root/'unused', [], invalid)

    def test_real_subprocess_reports_missing_assertion_failure_and_isolated_settings(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            tests = root / 'tests/unit'
            tests.mkdir(parents=True)
            source = '''import os, pathlib
def test_settings():
    path = pathlib.Path(os.environ['YOLO_CONFIG_DIR'])
    path.mkdir(parents=True)
    (path/'sentinel').write_text(__file__)
    assert path.parent.name.startswith('apyt-')
'''
            (tests/'one_tests.py').write_text(source)
            (tests/'two_tests.py').write_text(source + '\ndef test_failure(): assert False\n')
            selected = runner.select_tests(root, ['one_tests.py','two_tests.py'])
            self.assertEqual(runner.run_suite(root, root/'results', selected, 2), 1)
            summary = json.loads((root/'results/summary.json').read_text())
            self.assertEqual(summary['totals']['passed'], 2)
            self.assertEqual(summary['totals']['failures'], 1)
            self.assertEqual(summary['totals']['errors'], 0)
            self.assertNotEqual(summary['files'][0]['temporaryDirectory'], summary['files'][1]['temporaryDirectory'])
            for bad in (['../one_tests.py'], ['absent_tests.py'], ['one_tests.py']*2):
                with self.assertRaises(ValueError): runner.select_tests(root, bad)

    def test_success_without_valid_junit_cannot_pass(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            fake = type('Process', (), dict(stdout='', stderr='', returncode=0))()
            with patch.object(runner.subprocess, 'run', return_value=fake):
                result = runner.run_file(root, root, Path('missing_tests.py'))
            self.assertNotEqual(result['exit'], 0)


if __name__ == '__main__': unittest.main()
