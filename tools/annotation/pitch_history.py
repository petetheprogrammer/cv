"""Durable pitch batch submissions. Training data and source reviews stay intact."""
import hashlib
import json
import os
from pathlib import Path
import time
import uuid

from project import atomic_json, contained, project_lock, read_json

SCHEMA = 'apollo.pitch-training-batch/1'


def process_ended(pid, started):
    """Unknown process state stays reserved; match Windows process generations."""
    if not isinstance(pid, int) or not 0 < pid <= 0xffffffff or not started > 0:
        return False
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
        kernel.OpenProcess.restype = wintypes.HANDLE
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        kernel.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
        kernel.GetProcessTimes.argtypes = [wintypes.HANDLE, *([ctypes.POINTER(wintypes.FILETIME)] * 4)]
        handle = kernel.OpenProcess(0x1000, False, pid)
        if not handle:
            return ctypes.get_last_error() == 87
        try:
            code = wintypes.DWORD()
            if not kernel.GetExitCodeProcess(handle, ctypes.byref(code)):
                return False
            if code.value != 259:
                return True
            created, exited, system, user = (wintypes.FILETIME() for _ in range(4))
            if kernel.GetProcessTimes(handle, *[ctypes.byref(x) for x in (created, exited, system, user)]):
                seconds = ((created.dwHighDateTime << 32) | created.dwLowDateTime) / 10000000 - 11644473600
                return seconds > started + 2
            return False
        finally:
            kernel.CloseHandle(handle)
    try:
        os.kill(pid, 0)
        return False
    except ProcessLookupError:
        return True
    except PermissionError:
        return False


def effective_state(record):
    if record['state'] != 'training':
        return record['state']
    run = Path(record['run'])
    for name in ('final-status.json', 'status.json'):
        try:
            state = read_json(run / name).get('state')
        except (OSError, ValueError):
            continue
        if state == 'complete':
            return 'trained'
        if state in ('error', 'cancelled'):
            return 'failed' if state == 'error' else state
    return 'interrupted' if process_ended(record.get('pid'), record.get('started_unix', 0)) else 'training'


def batch_records(root):
    records = []
    for path in sorted((Path(root) / 'training-batches').glob('*.json')):
        record = read_json(path)
        if record.get('schema') != SCHEMA or not isinstance(record.get('pitches'), list):
            raise ValueError('Pitch training history is invalid; restore it before submitting another batch')
        if record.get('state') not in ('training', 'trained', 'failed', 'cancelled', 'interrupted'):
            raise ValueError('Unknown pitch batch state; cannot safely resubmit it')
        records.append((path, record, effective_state(record)))
    return records


def submitted_pitches(root):
    return {pitch['id'] for _, record, state in batch_records(root)
            if state in ('training', 'trained') for pitch in record['pitches']}


def register_batch(data, run, combination, started):
    """Reserve only the exact approved reviews copied into this training recipe."""
    data, run = Path(data).resolve(strict=True), Path(run).resolve(strict=True)
    receipt = read_json(data.parent / 'pitch-export.json')
    if receipt.get('schema') != 'apollo.pitch-export/1' or not receipt.get('project') or not receipt.get('pitches'):
        raise ValueError('This pitch export predates batch tracking. Export the approved pitches again with Train batch.')
    root = Path(receipt['project']).resolve(strict=True)
    if read_json(root / 'pitch-project.json').get('schema') != 'apollo.pitch-project/1' or not data.is_relative_to(root):
        raise ValueError('The pitch export must belong to its recorded project')
    recipe = read_json(combination) if combination else {}
    included = [Path(source['data']).resolve() for source in recipe.get('sources', [])
                if source.get('role') == 'added']
    if data not in included:
        raise ValueError('The pitch batch is not included as new data in the reviewed training recipe')
    with project_lock(root):
        used = submitted_pitches(root)
        ids = set()
        for pitch in receipt['pitches']:
            ident = pitch['id']
            if not isinstance(ident, str) or '/' in ident or '\\' in ident or ident in ids:
                raise ValueError('Invalid pitch identity in batch export')
            ids.add(ident)
            folder = contained(root / 'pitches', ident)
            if ident in used:
                raise ValueError('These pitches were already submitted. Collect a new batch or wait for the current run.')
            for name, field in (('pitch.json', 'pitch_sha256'), ('labels.json', 'labels_sha256')):
                if hashlib.sha256((folder / name).read_bytes()).hexdigest() != pitch[field]:
                    raise ValueError('A pitch changed after export. Export its current approved review again.')
            if read_json(folder / 'labels.json').get('review') != 'approved':
                raise ValueError('Only approved pitches can leave the review queue')
        record = dict(schema=SCHEMA, id=uuid.uuid4().hex, project=str(root), export=str(data.parent), run=str(run),
                      state='training', submitted_unix=time.time(), started_unix=started, pid=os.getpid(), pitches=receipt['pitches'])
        folder = root / 'training-batches';folder.mkdir(exist_ok=True)
        path = folder / (record['id'] + '.json')
        atomic_json(path, record)
    return path


def finish_batch(path, state, **details):
    if state not in ('complete', 'error', 'cancelled'):
        return
    path = Path(path)
    with project_lock(path.parent.parent):
        record = read_json(path)
        record.update(state={'complete': 'trained', 'error': 'failed', 'cancelled': 'cancelled'}[state],
                      finished_unix=time.time(), **details)
        atomic_json(path, record)
