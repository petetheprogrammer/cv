"""Run every existing Python test file in an isolated interpreter; emit JUnit totals."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    output = Path(args.output).resolve()
    output.mkdir(parents=True, exist_ok=True)
    (output / 'temporary-yolo-settings').mkdir(exist_ok=True)
    env = dict(os.environ, CUDA_VISIBLE_DEVICES='', APOLLO_TEST_NO_HARDWARE='1',
               YOLO_OFFLINE='true', YOLO_AUTOINSTALL='false',
               YOLO_CONFIG_DIR=str(output / 'temporary-yolo-settings'))
    totals = dict(tests=0, failures=0, errors=0, skipped=0)
    files = []
    for test in sorted((root / 'tests/unit').glob('*_tests.py')):
        report = output / (test.stem + '.xml')
        command = [sys.executable, '-m', 'pytest', str(test), '-q', '-p', 'no:cacheprovider',
                   '--junitxml=' + str(report)]
        try:
            result = subprocess.run(command, cwd=root, env=env, capture_output=True,
                                    text=True, timeout=600)
            text = result.stdout + result.stderr
            code = result.returncode
        except subprocess.TimeoutExpired:
            text, code = 'TEST FILE TIMED OUT after 600 seconds', 124
        (output / (test.stem + '.txt')).write_text(text, encoding='utf-8')
        counts = dict(tests=0, failures=0, errors=0, skipped=0)
        if report.exists():
            for suite in ET.parse(report).getroot().iter('testsuite'):
                for key in counts:
                    counts[key] += int(suite.get(key, '0'))
        elif code:
            counts['errors'] = 1
        for key in totals:
            totals[key] += counts[key]
        files.append(dict(file=test.name, exit=code, **counts))
        print(test.name, json.dumps(counts), 'exit=' + str(code), flush=True)
    totals['passed'] = totals['tests'] - totals['failures'] - totals['errors'] - totals['skipped']
    (output / 'summary.json').write_text(json.dumps(dict(totals=totals, files=files), indent=2), encoding='utf-8')
    print(json.dumps(totals), flush=True)
    return int(any(item['exit'] for item in files))


if __name__ == '__main__':
    raise SystemExit(main())
