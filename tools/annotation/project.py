"""Local annotation projects and reviewed-only YOLO exports; no model dependency."""
from contextlib import contextmanager
from datetime import datetime, timezone
import hashlib
import json
import math
import os
import re
from pathlib import Path
import shutil
import uuid

SCHEMA = 'apollo.annotation-project/1'
SPLITS = ('train', 'valid', 'test')


def now():
    return datetime.now(timezone.utc).isoformat()


def read_json(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))


def atomic_json(path, value):
    path = Path(path)
    temporary = path.with_name(path.name + '.' + uuid.uuid4().hex + '.tmp')
    try:
        temporary.write_text(json.dumps(value, indent=2, allow_nan=False), encoding='utf-8')
        os.replace(temporary, path)
    finally:
        temporary.unlink(missing_ok=True)


def contained(root, relative):
    root = Path(root).resolve()
    path = (root / relative).resolve()
    if path == root or not path.is_relative_to(root):
        raise ValueError('Project path must stay inside its directory')
    return path


@contextmanager
def project_lock(root):
    # Kernel lock releases automatically on crashes; a stale file cannot block recovery.
    with (Path(root) / '.worker.lock').open('a+b') as stream:
        stream.seek(0)
        if os.name == 'nt':
            import msvcrt
            try:
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as exc:
                raise RuntimeError('This project is already open in an annotation job') from exc
        else:
            import fcntl
            fcntl.flock(stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        try:
            yield
        finally:
            stream.seek(0)
            if os.name == 'nt':
                msvcrt.locking(stream.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(stream, fcntl.LOCK_UN)


def load(root):
    data = read_json(Path(root) / 'project.json')
    if data.get('schema') != SCHEMA or data.get('classes') != ['enemy']:
        raise ValueError('Expected an Apollo enemy annotation project')
    if not isinstance(data.get('videos'), list) or not isinstance(data.get('frames'), list):
        raise ValueError('Invalid project index')
    ids = set()
    groups = {}
    for video in data['videos']:
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,100}', video['id']) or video['id'] in ids or video['split'] not in SPLITS or not video['match'].strip():
            raise ValueError('Invalid video ID, split or match group')
        ids.add(video['id'])
        group = video['match'].strip().casefold()
        if group in groups and groups[group] != video['split']:
            raise ValueError('All clips from a match must use the same split')
        groups[group] = video['split']
    frames = set()
    for frame in data['frames']:
        if not re.fullmatch(r'[A-Za-z0-9_-]{1,100}', frame['id']) or frame['id'] in frames or frame['video_id'] not in ids:
            raise ValueError('Invalid frame ID or video reference')
        frames.add(frame['id'])
        if any(not isinstance(frame[x], int) or not 1 <= frame[x] <= 16384 for x in ('width', 'height')):
            raise ValueError('Invalid frame dimensions')
        contained(root, frame['image'])
        contained(root, frame['annotation'])
    return data


class ImportIndex:
    """Append each saved frame; compact to project.json every 512 frames.

    A process interruption leaves a short journal. Recovery is idempotent if
    interruption happens after the snapshot replace but before journal clear.
    Only the import worker holding project_lock may construct this writer.
    """
    def __init__(self, root, data):
        self.root = Path(root)
        self.data = data
        self.path = self.root / '.import-frames.jsonl'
        indexed = {f['id']: f for f in data['frames']}
        videos = {v['id'] for v in data['videos']}
        recovered = []
        if self.path.exists():
            with self.path.open('rb') as source:
                for line in source:
                    # A partially written last record was never committed.
                    if not line.endswith(b'\n'):
                        break
                    frame = json.loads(line)
                    ident = frame.get('id', '')
                    if ident in indexed:
                        if frame != indexed[ident]:
                            raise ValueError('Import recovery conflicts with an existing frame; journal retained')
                        continue
                    if (not re.fullmatch(r'[A-Za-z0-9_-]{1,100}', ident)
                            or frame.get('video_id') not in videos
                            or any(not isinstance(frame.get(key), int) or not 1 <= frame[key] <= 16384 for key in ('width', 'height'))
                            or not isinstance(frame.get('source_frame'), int) or frame['source_frame'] < 0):
                        raise ValueError('Invalid frame in import recovery journal; journal retained')
                    image = contained(self.root, frame['image'])
                    annotation = read_json(contained(self.root, frame['annotation']))
                    if hashlib.sha256(image.read_bytes()).hexdigest() != frame['image_sha256']:
                        raise ValueError('Saved image changed during import recovery; journal retained')
                    checked_boxes(annotation['boxes'], frame['width'], frame['height'])
                    if annotation.get('review') not in ('pending', 'approved', 'skipped'):
                        raise ValueError('Invalid annotation in import recovery; journal retained')
                    recovered.append(frame)
                    indexed[ident] = frame
            # Validate the entire journal before mutating the project snapshot.
            data['frames'].extend(recovered)
            atomic_json(self.root / 'project.json', data)
        self.stream = self.path.open('w', encoding='utf-8', newline='\n')
        self.pending = 0

    def append(self, frame):
        self.stream.write(json.dumps(frame, separators=(',', ':'), allow_nan=False) + '\n')
        self.stream.flush()
        self.data['frames'].append(frame)
        self.pending += 1
        if self.pending >= 512:
            self.checkpoint()

    def checkpoint(self):
        if not self.pending:
            return
        atomic_json(self.root / 'project.json', self.data)
        self.stream.seek(0)
        self.stream.truncate()
        self.stream.flush()
        self.pending = 0

    def close(self):
        try:
            self.checkpoint()
        finally:
            self.stream.close()


def create(root):
    root = Path(root).resolve()
    root.mkdir(parents=True, exist_ok=False)
    (root / 'frames').mkdir()
    (root / 'annotations').mkdir()
    data = dict(schema=SCHEMA, classes=['enemy'], created=now(), videos=[], frames=[])
    atomic_json(root / 'project.json', data)
    return data


def checked_boxes(boxes, width, height):
    if not isinstance(boxes, list) or len(boxes) > 1000:
        raise ValueError('Invalid annotation boxes')
    result = []
    for box in boxes:
        if len(box) != 4 or any(isinstance(v, bool) or not isinstance(v, (float, int)) or not math.isfinite(v) for v in box):
            raise ValueError('Boxes require four finite coordinates')
        x1, y1, x2, y2 = box
        if not 0 <= x1 < x2 <= width or not 0 <= y1 < y2 <= height:
            raise ValueError('Box is empty or outside the original frame')
        result.append(list(map(float, box)))
    return result


def review(root, frame_id, boxes, status):
    if status not in ('pending', 'approved', 'skipped'):
        raise ValueError('Invalid review state')
    data = load(root)
    frame = next((f for f in data['frames'] if f['id'] == frame_id), None)
    if frame is None:
        raise ValueError('Unknown frame')
    annotation = read_json(contained(root, frame['annotation']))
    annotation.update(boxes=checked_boxes(boxes, frame['width'], frame['height']),
                      review=status, reviewed_at=now(), edited=True)
    annotation.pop('auto_skip', None)
    atomic_json(contained(root, frame['annotation']), annotation)


def assign_split(root, match, split):
    if split not in SPLITS:
        raise ValueError('Unknown split')
    data = load(root)
    found = False
    for video in data['videos']:
        if video['match'].strip().casefold() == match.strip().casefold():
            video['split'] = split
            found = True
    if not found:
        raise ValueError('Unknown match')
    atomic_json(Path(root) / 'project.json', data)


def export(root, destination, emit=lambda **_: None, cancelled=lambda: False):
    """Validate everything before creating a new export. Never randomly split frames."""
    import cv2
    import numpy as np
    import yaml
    root, destination = Path(root).resolve(), Path(destination).resolve()
    if destination.exists():
        raise ValueError('Choose a new export folder; existing datasets are never overwritten')
    if destination == root or root.is_relative_to(destination) or destination.is_relative_to(root / 'frames') or destination.is_relative_to(root / 'annotations'):
        raise ValueError('Export must use a separate dataset folder')
    data = load(root)
    videos = {v['id']: v for v in data['videos']}
    counts = dict.fromkeys(SPLITS, 0)
    plan, pixels, duplicates = [], {}, 0
    for index, frame in enumerate(data['frames']):
        if cancelled():
            raise InterruptedError('Export cancelled')
        annotation = read_json(contained(root, frame['annotation']))
        if annotation.get('review') != 'approved':
            continue
        video = videos[frame['video_id']]
        encoded = contained(root, frame['image']).read_bytes()
        if hashlib.sha256(encoded).hexdigest() != frame['image_sha256']:
            raise ValueError('A reviewed frame image changed; reimport and review it again')
        image = cv2.imdecode(np.frombuffer(encoded, np.uint8), cv2.IMREAD_COLOR)
        if image is None or list(image.shape[:2]) != [frame['height'], frame['width']]:
            raise ValueError('Reviewed image dimensions no longer match')
        boxes = checked_boxes(annotation['boxes'], frame['width'], frame['height'])
        digest = hashlib.sha256(str(image.shape).encode() + image.tobytes()).hexdigest()
        identity = (video['split'], boxes)
        if digest in pixels:
            if pixels[digest] != identity:
                raise ValueError('Identical frames have different splits or labels; resolve them before export')
            duplicates += 1
            continue
        pixels[digest] = identity
        counts[video['split']] += 1
        plan.append((frame, video, annotation, digest))
        emit(state='exporting', message=f'Checked {index+1}/{len(data["frames"])} frames')
    if not plan:
        raise ValueError('Approve at least one frame before exporting; pending and skipped frames are excluded')
    # Train-only is useful for adding this export to an existing dataset. Do not
    # invent a validation split from neighboring frames of the same match.
    if not counts['train']:
        raise ValueError('Assign at least one approved match to Train')
    staging = destination.with_name(destination.name + '.partial-' + uuid.uuid4().hex[:8])
    staging.mkdir(parents=True)
    for split in SPLITS:
        (staging / split / 'images').mkdir(parents=True)
        (staging / split / 'labels').mkdir()
    receipts = []
    for frame, video, annotation, digest in plan:
        if cancelled():
            raise InterruptedError(f'Export cancelled; incomplete files remain at {staging}')
        split = video['split']
        stem = frame['id']
        shutil.copyfile(contained(root, frame['image']), staging / split / 'images' / (stem + '.jpg'))
        width, height = frame['width'], frame['height']
        lines = [f'0 {(x1+x2)/2/width:.8f} {(y1+y2)/2/height:.8f} {(x2-x1)/width:.8f} {(y2-y1)/height:.8f}'
                 for x1, y1, x2, y2 in annotation['boxes']]
        (staging / split / 'labels' / (stem + '.txt')).write_text('\n'.join(lines) + ('\n' if lines else ''), encoding='utf-8')
        receipts.append(dict(frame_id=stem, split=split, match=video['match'], video_sha256=video['sha256'],
                             source_frame=frame['source_frame'], time_seconds=frame['time_seconds'],
                             pixels_sha256=digest, review=annotation))
    config = dict(path=str(destination), train='train/images', names=['enemy'], nc=1,
                  apollo_sources=[dict(type='reviewed_local_gameplay', project=str(root), classes=['enemy'],
                                       videos=data['videos'], preprocessing='letterbox')])
    if counts['valid']:
        config['val'] = 'valid/images'
    if counts['test']:
        config['test'] = 'test/images'
    (staging / 'data.yaml').write_text(yaml.safe_dump(config, sort_keys=False), encoding='utf-8')
    receipt = dict(schema='apollo.annotation-export/1', created=now(), counts=counts,
                   duplicate_frames_removed=duplicates, standalone_training_ready=bool(counts['valid']),
                   classes=['enemy'], excluded_unreviewed=len(data['frames'])-len(plan)-duplicates,
                   preprocessing='letterbox', frames=receipts)
    atomic_json(staging / 'export-receipt.json', receipt)
    staging.rename(destination)
    return receipt
