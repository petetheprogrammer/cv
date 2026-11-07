"""Run every existing Python test file in an isolated interpreter; emit JUnit totals."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import xml.etree.ElementTree as ET

# Scheduling fixtures launch their own workers; the dashboard uses a loopback
# server. Keep these outside the independent-file pool.
SERIAL_FILES = {'cpp_ci_tests.py', 'python_test_runner_tests.py', 'control_room_tests.py',
                'local_stage_scheduler_tests.py'}
MAX_JOBS = 16

def select_tests(root, names):
    available = {p.name: p for p in sorted((root / 'tests/unit').glob('*_tests.py'))}
    if names and (len(set(names)) != len(names) or any(n not in available for n in names)):
        raise ValueError('Select existing, unique test filenames from tests/unit (no paths or patterns).')
    tests = [available[n] for n in names] if names else list(available.values())
    if not tests:
        raise ValueError('No Python test files selected.')
    return tests


def run_file(root, output, test):
    started = time.monotonic()
    # Some .NET Framework / PowerShell fixtures still have MAX_PATH limits.
    # Keep each sandbox under the ordinary short Windows temp root, not under
    # the deeply nested JUnit folder. Record it alongside the retained evidence.
    scratch = Path(tempfile.mkdtemp(prefix='apyt-'))
    report = output / (test.stem + '.xml')
    env = dict(os.environ, CUDA_VISIBLE_DEVICES='', APOLLO_TEST_NO_HARDWARE='1',
               YOLO_OFFLINE='true', YOLO_AUTOINSTALL='false',
               PYTHONDONTWRITEBYTECODE='1',
               TEMP=str(scratch), TMP=str(scratch),
               YOLO_CONFIG_DIR=str(scratch / 'yolo-settings'))
    command = [sys.executable, '-m', 'pytest', str(test), '-q', '-p', 'no:cacheprovider',
               '--basetemp=' + str(scratch / 'pytest'), '--junitxml=' + str(report)]
    try:
        result = subprocess.run(command, cwd=root, env=env, capture_output=True,
                                text=True, timeout=600)
        text, code = result.stdout + result.stderr, result.returncode
    except subprocess.TimeoutExpired:
        text, code = 'TEST FILE TIMED OUT after 600 seconds', 124
    counts = dict(tests=0, failures=0, errors=0, skipped=0)
    try:
        for suite in ET.parse(report).getroot().iter('testsuite'):
            for key in counts:
                counts[key] += int(suite.get(key, '0'))
        if not counts['tests'] or counts['failures'] or counts['errors']:
            code = code or 1
    except (OSError, ET.ParseError, ValueError):
        text += '\nMissing or malformed JUnit evidence.'
        counts['errors'], code = 1, code or 1
    (output / (test.stem + '.txt')).write_text(text, encoding='utf-8')
    return dict(file=test.name, exit=code, seconds=round(time.monotonic() - started, 2),
                temporaryDirectory=str(scratch), **counts)


def run_suite(root, output, tests, jobs):
    if jobs not in range(1, MAX_JOBS + 1):
        raise ValueError(f'Python test concurrency must be between one and {MAX_JOBS}.')
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError('Use a fresh Python results directory; old evidence cannot be reused.')
    totals = dict(tests=0, failures=0, errors=0, skipped=0)
    files = []
    def record(item):
        for key in totals:
            totals[key] += item[key]
        files.append(item)
        print(item['file'], json.dumps(item), flush=True)
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(run_file, root, output, test) for test in tests if test.name not in SERIAL_FILES]
        for future in as_completed(futures):
            record(future.result())
    for test in tests:
        if test.name in SERIAL_FILES:
            record(run_file(root, output, test))
    files.sort(key=lambda item: item['file'])
    totals['passed'] = totals['tests'] - totals['failures'] - totals['errors'] - totals['skipped']
    (output / 'summary.json').write_text(json.dumps(dict(totals=totals, files=files, jobs=jobs), indent=2), encoding='utf-8')
    print(json.dumps(totals), flush=True)
    return int(any(item['exit'] for item in files))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', required=True)
    parser.add_argument('--jobs', type=int, choices=range(1, MAX_JOBS + 1), default=1)
    parser.add_argument('--test', action='append', help='Exact tests/unit filename; repeat to select files.')
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    return run_suite(root, Path(args.output).resolve(), select_tests(root, args.test), args.jobs)


if __name__ == '__main__':
    raise SystemExit(main())
