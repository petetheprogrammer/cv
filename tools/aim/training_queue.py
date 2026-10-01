"""Local download-wait, preparation, CUDA training and comparison queue.

Only explicitly configured Roboflow projects/versions are accepted. No network
downloads, application updates, Titan commands, or model activation occur here.
"""
import argparse
import contextlib
import ctypes
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import zipfile

import yaml

HERE = Path(__file__).resolve().parent


def write_json(path, value):
    path = Path(path)
    temporary = path.with_name(path.name + '.tmp')
    payload = json.dumps(value, indent=2)
    for attempt in range(10):
        try:
            temporary.write_text(payload, encoding='utf-8')
            temporary.replace(path)
            return
        except PermissionError:
            if attempt == 9:
                raise
            time.sleep(.1)


def read_json(path, default=None):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8-sig'))
    except (OSError, ValueError):
        return default


def archive_identity(path):
    """Read bounded metadata only; do not extract files or execute YAML hooks."""
    from batch_data import get_archive_identity
    identity = get_archive_identity(path)
    return (str(identity['workspace']), str(identity['project']), int(identity['version']))


def configured_sources(config):
    if config.get('schema') != 'apollo.overwatch-training-queue/1':
        raise ValueError('Unsupported queue configuration')
    sources = config.get('sources', [])
    if not isinstance(sources, list) or not 3 <= len(sources) <= 4:
        raise ValueError('Configure three or four distinct source datasets')
    expected, ids = {}, set()
    for source in sources:
        if not isinstance(source, dict) or not re.fullmatch(r'[A-Za-z0-9_-]{1,80}', str(source.get('id', ''))):
            raise ValueError('Source IDs must be unique safe names')
        if not re.fullmatch(r'[1-9][0-9]*', str(source.get('version', ''))):
            raise ValueError('Each source requires a positive export version')
        if any(not isinstance(source.get(key), str) or not source[key] for key in ('workspace', 'project')):
            raise ValueError('Each source requires a workspace and project')
        identity = (source['workspace'], source['project'], int(source['version']))
        if identity in expected or source['id'] in ids:
            raise ValueError('Source IDs and workspace/project/version identities must be distinct')
        expected[identity] = source['id']
        ids.add(source['id'])
    return expected


class DownloadScanner:
    def __init__(self, stable_seconds=20):
        self.stable_seconds = stable_seconds
        self.observed = {}
        self.identities = {}

    def scan(self, config, now=None):
        now = time.monotonic() if now is None else now
        expected = configured_sources(config)
        found, pending, errors = {}, [], []
        paths = sorted({p.resolve() for directory in config['watch_dirs']
                        if Path(directory).is_dir() for p in Path(directory).glob('*.zip')})
        for path in paths:
            try:
                stat = path.stat()
                signature = (stat.st_size, stat.st_mtime_ns)
                previous = self.observed.get(path)
                if previous is None or previous[0] != signature:
                    self.observed[path] = (signature, now)
                    continue
                if now - previous[1] < self.stable_seconds:
                    continue
                cache_key = (path, signature)
                if cache_key not in self.identities:
                    try:
                        self.identities[cache_key] = archive_identity(path)
                    except (ValueError, KeyError, TypeError, UnicodeError, zipfile.BadZipFile, yaml.YAMLError):
                        self.identities[cache_key] = None
                source_id = expected.get(self.identities[cache_key])
                if source_id:
                    found.setdefault(source_id, []).append(path)
            except OSError as error:
                errors.append({'file': path.name, 'message': str(error)})
        selected = {}
        for source in config['sources']:
            choices = found.get(source['id'], [])
            if choices:
                # Same project/version exports: prefer standard boxes; OBB is
                # supported by preparation. Never import both copies.
                choices.sort(key=lambda p: ('obb' in p.name.casefold(), -p.stat().st_mtime_ns, str(p)))
                selected[source['id']] = str(choices[0])
            else:
                pending.append({'id': source['id'], 'name': source.get('name', source['id']), 'url': source['url']})
        return {'archives': selected, 'missing': pending, 'read_errors': errors}


class QueueLock:
    def __init__(self, path):
        self.path = path
        self.stream = None

    def __enter__(self):
        try:
            self.stream = open(self.path, 'a+b')
            # Reading an already locked byte raises PermissionError on Windows.
            # Inspect length without reading it, and close on every failed entry.
            self.stream.seek(0, os.SEEK_END)
            if self.stream.tell() == 0:
                self.stream.write(b'0')
                self.stream.flush()
            self.stream.seek(0)
            if os.name == 'nt':
                import msvcrt
                msvcrt.locking(self.stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            if self.stream is not None:
                self.stream.close()
                self.stream = None
            raise RuntimeError('This queue is already running') from None
        return self

    def __exit__(self, *_):
        if self.stream is not None:
            self.stream.close()
            self.stream = None


def process_alive(pid):
    if not pid or os.name != 'nt':
        return False
    kernel = ctypes.windll.kernel32
    kernel.OpenProcess.restype = ctypes.c_void_p
    handle = kernel.OpenProcess(0x1000, False, int(pid))
    if not handle:
        return False
    try:
        code = ctypes.c_ulong()
        return bool(kernel.GetExitCodeProcess(ctypes.c_void_p(handle), ctypes.byref(code))) and code.value == 259
    finally:
        kernel.CloseHandle(ctypes.c_void_p(handle))


@contextlib.contextmanager
def keep_awake():
    if os.name == 'nt':
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)
    try:
        yield
    finally:
        if os.name == 'nt':
            ctypes.windll.kernel32.SetThreadExecutionState(0x80000000)


def training_command(config, prepared, output, cancel):
    return [sys.executable, '-u', str(HERE / 'train.py'), '--data', prepared['data'],
            '--output', str(output), '--weights', prepared['parent_checkpoint'],
            '--combination', prepared['report'], '--target-class', 'enemy',
            '--model-name', 'overwatch-red-blue', '--epochs', str(config.get('epochs', 100)),
            '--patience', str(config.get('patience', 20)), '--batch', '16', '--workers', '2',
            '--size', '640', '--optimizer', 'AdamW', '--learning-rate', '0.0005',
            '--mosaic', '0', '--preprocessing', 'stretch', '--preserve-team-colors',
            '--cancel', str(cancel)]


def run_queue(config, directory, wait=True):
    directory.mkdir(parents=True, exist_ok=True)
    cancel = directory / 'cancel.request'
    config_hash = hashlib.sha256(json.dumps(config, sort_keys=True).encode()).hexdigest()
    status_path = directory / 'queue-status.json'
    old = read_json(status_path, {})
    frozen_path = directory / 'resolved-config.json'
    frozen = read_json(frozen_path)
    if frozen_path.exists() and frozen != config:
        raise ValueError('Queue configuration changed; use a new queue directory')
    if old.get('config_sha256') and old['config_sha256'] != config_hash:
        raise ValueError('Queue configuration changed; use a new queue directory')
    configured_sources(config)
    if process_alive(old.get('child_pid')):
        raise RuntimeError('A previous queue child is still running; do not launch another training job')
    if old.get('state') == 'complete':
        if frozen is None:
            raise ValueError('Completed queue is missing its frozen configuration')
        return old
    write_json(frozen_path, config)
    status = dict(schema='apollo.training-queue/1', pid=os.getpid(), started_utc=datetime.datetime.now(datetime.timezone.utc).isoformat(),
                  config_sha256=config_hash, output=old.get('output'), child_pid=None)

    def update(state, **values):
        status.update(state=state, updated_utc=datetime.datetime.now(datetime.timezone.utc).isoformat(), **values)
        write_json(status_path, status)

    def check_cancel():
        if cancel.exists():
            raise InterruptedError('Queue stopped; existing models and completed artifacts are preserved')

    def child(command, log, state, progress_path=None):
        check_cancel()
        environment = os.environ.copy()
        environment.update(OMP_NUM_THREADS='2', MKL_NUM_THREADS='2', OPENBLAS_NUM_THREADS='2',
                           YOLO_AUTOINSTALL='false', YOLO_CONFIG_DIR=str(directory / 'ultralytics-settings'))
        with Path(log).open('ab') as stream:
            process = subprocess.Popen(command, cwd=HERE.parents[1], env=environment, stdout=stream,
                                       stderr=subprocess.STDOUT,
                                       creationflags=subprocess.CREATE_NO_WINDOW if os.name == 'nt' else 0)
            status.update(child_pid=process.pid, log=str(log), command=command)
            cancel_deadline = None
            while True:
                try:
                    if process.poll() is not None:
                        break
                    # Ctrl+C and the stop file request the same cooperative stop.
                    # Never erase a live PID or force-kill a checkpoint write.
                    if cancel.exists():
                        if cancel_deadline is None:
                            cancel_deadline = time.monotonic() + 30
                        if time.monotonic() >= cancel_deadline:
                            raise InterruptedError(f'Cancellation requested; child PID {process.pid} is still finishing. Its PID is preserved to prevent a duplicate job.')
                    progress = read_json(progress_path, {}) if progress_path else {}
                    update('cancelling' if cancel_deadline is not None else state, progress=progress)
                    time.sleep(1)
                except KeyboardInterrupt:
                    cancel.touch(exist_ok=True)
                    if cancel_deadline is None:
                        cancel_deadline = time.monotonic() + 30
            update(state, child_pid=None, exit_code=process.returncode)
            check_cancel()
            if process.returncode:
                raise RuntimeError(f'{state} failed with exit code {process.returncode}; see {log}')

    try:
        check_cancel()
        prepared_path = directory / 'prepared.json'
        prepared = read_json(prepared_path)
        if prepared_path.exists() and not isinstance(prepared, dict):
            raise ValueError('Saved preparation record is unreadable; existing data is preserved')
        if prepared is None:
            scanner = DownloadScanner(config.get('stable_seconds', 20))
            while True:
                check_cancel()
                scan = scanner.scan(config)
                update('waiting_downloads', **scan, message='Waiting for all configured ZIP downloads to finish')
                if not scan['missing']:
                    break
                if not wait:
                    return status
                time.sleep(5)
        check_cancel()
        from batch_data import prepare_additions
        from lineage import inspect_model
        parent = inspect_model(config['parent_manifest'])
        if parent['sha256'] != config['parent_sha256'] or parent['classes'] != ['ally', 'enemy']:
            raise ValueError('Starting model changed or has incompatible classes')
        update('preparing', message='Checking images, labels, team colors and overlap')
        if prepared is None:
            attempt = directory / ('data-' + datetime.datetime.now().strftime('%Y%m%d-%H%M%S'))
            prepared = prepare_additions(config, scan['archives'], attempt,
                                         progress=lambda message: update('preparing', message=message),
                                         cancelled=cancel.exists)
            write_json(prepared_path, prepared)
        if (prepared.get('parent_sha256') != parent['sha256'] or
                Path(prepared.get('parent_checkpoint', '')).resolve() != Path(parent['checkpoint']).resolve()):
            raise ValueError('Saved preparation belongs to a different starting model')
        if any(not Path(prepared.get(key, '')).is_file() for key in ('data', 'report')):
            raise ValueError('Prepared dataset or combination report is missing; existing artifacts are preserved')
        check_cancel()
        # This stops live Python inference, leaving capture and saved settings.
        # It does not activate a model or alter any Titan memory slot.
        if os.name == 'nt' and config.get('pause_apollo_vision', True):
            result = subprocess.run(['powershell.exe', '-NoProfile', '-ExecutionPolicy', 'Bypass',
                                     '-File', str(HERE / 'pause_vision.ps1')], capture_output=True, text=True, timeout=30,
                                    creationflags=subprocess.CREATE_NO_WINDOW)
            (directory / 'pause-vision.log').write_text(result.stdout + result.stderr, encoding='utf-8')
            if result.returncode:
                raise RuntimeError('Could not pause Apollo vision; see pause-vision.log')
        output = Path(status['output']) if status['output'] else Path(config['output_root']) / ('run-' + datetime.datetime.now().strftime('%Y%m%d-%H%M%S'))
        output.parent.mkdir(parents=True, exist_ok=True)
        update('ready', output=str(output), prepared=prepared, message='Starting combined CUDA fine-tune')
        final = read_json(output / 'final-status.json', {})
        if output.exists() and final.get('state') != 'complete':
            raise RuntimeError('A prior training attempt already exists. Its checkpoints are preserved; use a new queue to retry')
        if final.get('state') != 'complete':
            child(training_command(config, prepared, output, cancel), directory / 'training.log', 'training', output / 'status.json')
        comparisons = {}
        for label, data in [('combined', prepared['data']), ('previous_baseline', parent['original']['data'])]:
            check_cancel()
            destination = output / f'{label}-comparison.json'
            # An incomplete queue always reruns both comparisons. A stale report
            # alone cannot prove that this run and baseline were fully evaluated.
            command = [sys.executable, '-u', str(HERE / 'compare_team_models.py'), '--run', str(output),
                       '--parent', parent['checkpoint'], '--data', data, '--output', str(destination),
                       '--confidence', '.29', '--cancel', str(cancel)]
            child(command, directory / f'{label}-comparison.log', 'comparing',
                  destination.with_name(destination.stem + '-status.json'))
            comparisons[label] = str(destination)
        manifest = output / 'overwatch-red-blue.json'
        if not manifest.is_file() or not (output / 'training/weights/best.pt').is_file():
            raise RuntimeError('Training did not publish the expected model files')
        update('complete', progress={}, manifest=str(manifest), checkpoint=str(output / 'training/weights/best.pt'),
               comparisons=comparisons, message='Model exported and compared. Existing Apollo model remains selected.')
        return status
    except (InterruptedError, KeyboardInterrupt) as error:
        cancel.touch(exist_ok=True)
        update('cancelling' if status.get('child_pid') else 'cancelled',
               message=str(error) or 'Queue stopped; existing models and completed artifacts are preserved')
        return status
    except Exception as error:
        update('error', message=str(error))
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--queue-dir', type=Path, required=True)
    parser.add_argument('--check', action='store_true', help='Report current downloads without preparing or training')
    args = parser.parse_args()
    config = json.loads(args.config.read_text(encoding='utf-8-sig'))
    if args.check:
        scanner = DownloadScanner(0)
        scanner.scan(config)
        print(json.dumps(scanner.scan(config), indent=2))
        return 0
    args.queue_dir.mkdir(parents=True, exist_ok=True)
    with QueueLock(args.queue_dir / 'queue.lock'), keep_awake():
        result = run_queue(config, args.queue_dir)
    return 0 if result['state'] == 'complete' else 2


if __name__ == '__main__':
    raise SystemExit(main())
