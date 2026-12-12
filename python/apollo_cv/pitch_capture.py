"""Bounded, raw-frame pitch recorder. Never participates in controller output."""
from collections import deque
import hashlib
import json
import math
from pathlib import Path
import shutil
import threading
import time
import uuid

import cv2
import numpy as np


def atomic(path, value):
    path = Path(path)
    temporary = path.with_suffix('.tmp')
    temporary.write_text(json.dumps(value, allow_nan=False), encoding='utf-8')
    for attempt in range(7):
        try:
            temporary.replace(path)
            return
        except PermissionError:
            if attempt == 6: raise
            time.sleep(.002 * 2**attempt)


def region(value):
    if (not isinstance(value, (list, tuple)) or len(value) != 4 or
        any(type(x) not in (int, float) or not math.isfinite(x) for x in value)):
        raise ValueError('Choose a valid normalized rectangle')
    x1, y1, x2, y2 = value
    if not 0 <= x1 < x2 <= 1 or not 0 <= y1 < y2 <= 1:
        raise ValueError('Rectangle must stay inside the image')
    return list(value)


class AwaitZone(ValueError):
    """The configured rectangle is valid, but the actual HUD is not visible yet."""


class ZoneSignal:
    """Match stable HUD edges, with separate present/absent thresholds."""
    def __init__(self, frame, bounds):
        self.bounds = region(bounds)
        self.shape = frame.shape
        self.template = self.crop(frame)
        self.edges = cv2.Canny(self.template, 65, 160) > 0
        # The calibrated rectangle is tight to the game HUD. Ignore its center.
        self.mask = np.zeros_like(self.edges)
        h, w = self.mask.shape
        border = max(3, round(min(h, w)*.14))
        self.mask[:border] = self.mask[-border:] = True
        self.mask[:, :border] = self.mask[:, -border:] = True
        self.edges &= self.mask
        outline = (cv2.Canny(self.template, 35, 90) > 0) & self.mask
        vertical = outline[h//8:-h//8].mean(axis=0)
        horizontal = outline[:,w//8:-w//8].mean(axis=1)
        support = [vertical[:border].max(),vertical[-border:].max(),horizontal[:border].max(),horizontal[-border:].max()]
        if np.count_nonzero(self.edges) < 35 or min(support) < .35:
            raise AwaitZone('Waiting for all four sides of the game strike zone. Fit the box tightly if calibration does not finish.')

    def crop(self, frame):
        h, w = frame.shape[:2]
        x1, y1, x2, y2 = self.bounds
        image = frame[int(y1*h):max(int(y1*h)+2, int(y2*h)), int(x1*w):max(int(x1*w)+2, int(x2*w))]
        return cv2.resize(cv2.cvtColor(image, cv2.COLOR_BGR2GRAY), (128, 160))

    def score(self, frame):
        if frame.shape != self.shape:
            raise ValueError('Capture resolution changed. Calibrate the strike zone again.')
        current = self.crop(frame)
        nearby = cv2.dilate(cv2.Canny(current, 65, 160), np.ones((3, 3), np.uint8)) > 0
        edge_score = float(np.mean(nearby[self.edges]))
        # Brightness agreement suppresses unrelated court/player edges.
        similarity = np.clip(1-np.abs(current.astype(float)-self.template)/100, 0, 1)
        return edge_score * (.5+.5*float(np.mean(similarity[self.edges])))


class PitchGate:
    def __init__(self):
        self.phase = 'waiting'
        self.present_since = self.absent_since = self.started = None

    def step(self, t, score):
        present, absent = score >= .65, score <= .38
        self.present_since = (t if self.present_since is None else self.present_since) if present else None
        self.absent_since = (t if self.absent_since is None else self.absent_since) if absent else None
        if self.phase == 'waiting' and self.present_since is not None and t-self.present_since >= .3:
            self.phase = 'armed'
        if self.phase == 'armed' and self.absent_since is not None and t-self.absent_since >= .12:
            self.phase, self.started = 'pitch', t
            return 'start'
        if self.phase == 'pitch':
            if t-self.started > 10:
                self.phase = 'waiting'
                return 'timeout'
            if t-self.started > .25 and self.present_since is not None and t-self.present_since >= .3:
                self.phase = 'waiting'
                return 'finish'
        return None


class PitchRecorder:
    def __init__(self, config, first_frame):
        self.root = Path(config['project']).resolve(strict=True)
        metadata = json.loads((self.root/'pitch-project.json').read_text(encoding='utf-8-sig'))
        if metadata.get('schema') != 'apollo.pitch-project/1':
            raise ValueError('Choose a Pitch batches project')
        self.session = str(config['session']).strip()
        self.split = config.get('split', 'train')
        if not self.session or len(self.session) > 100 or self.split not in ('train', 'valid', 'test'):
            raise ValueError('Choose a recording session and split')
        self.flight = region(config['flight'])
        self.zone = ZoneSignal(first_frame, config['zone'])
        for path in (self.root/'pitches').glob('*/pitch.json'):
            previous = json.loads(path.read_text())
            if previous['session'].casefold() == self.session.casefold() and previous['split'] != self.split:
                raise ValueError('All pitches from this recording session must use the same split')
        self.gate = PitchGate()
        self.pre = deque()
        self.pre_bytes = 0
        self.clip = None
        self.journal = None
        self.previous_t = None
        self.last_status = 0
        self.total_bytes = sum(p.stat().st_size for p in (self.root/'pitches').glob('*/frames/*.jpg'))
        self.limit = max(1, min(200, float(config.get('storage_gb', 20))))*1024**3
        self.saved = 0
        cv2.imwrite(str(self.root/'zone-calibration.jpg'), first_frame)
        atomic(self.root/'capture-config.json', config)

    def status(self, **extra):
        try:
            atomic(self.root/'capture-status.json', dict(state='collecting', phase=self.gate.phase,
                   saved=self.saved, updated=time.time(), **extra))
        except PermissionError:
            pass  # A reader can briefly deny replacement on Windows; retry next heartbeat.

    def append(self, entry, jpeg):
        name = f"{entry['sequence']:012d}.jpg"
        path = self.clip_dir/'frames'/name
        path.write_bytes(jpeg)
        record = dict(entry, image=f'frames/{name}', sha256=hashlib.sha256(jpeg).hexdigest())
        self.clip['frames'].append(record)
        self.journal.write(json.dumps(record)+'\n'); self.journal.flush()
        self.total_bytes += len(jpeg)

    def finish(self, reason):
        if self.clip is None:
            return
        self.journal.close(); self.journal = None
        self.clip.update(state='ready' if reason == 'zone_returned' else 'interrupted', end_reason=reason)
        atomic(self.clip_dir/'pitch.json', self.clip)
        self.saved += 1
        self.clip = None

    def feed(self, sequence, captured_ns, frame, dropped=0):
        t = captured_ns/1e9
        if self.previous_t is not None and (t <= self.previous_t or t-self.previous_t > .3):
            self.finish('capture_gap'); self.gate = PitchGate(); self.pre.clear(); self.pre_bytes = 0
        self.previous_t = t
        if self.total_bytes > self.limit or (sequence % 120 == 0 and shutil.disk_usage(self.root).free < 1024**3):
            raise RuntimeError('Pitch storage limit reached or less than 1 GB free. Choose another project or free disk space.')
        score = self.zone.score(frame)
        action = self.gate.step(t, score)
        ok, encoded = cv2.imencode('.jpg', frame, [cv2.IMWRITE_JPEG_QUALITY, 94])
        if not ok:
            raise RuntimeError('Could not encode a capture frame')
        # imencode returns a new owned array. Keep it through pre-roll and
        # pass the same bytes to the file and digest operations.
        jpeg = memoryview(encoded).cast('B').toreadonly()
        entry = dict(sequence=sequence, captured_ns=captured_ns, width=frame.shape[1], height=frame.shape[0], zone_score=round(score, 4))
        if action == 'start':
            ident = uuid.uuid4().hex
            self.clip_dir = self.root/'pitches'/ident
            (self.clip_dir/'frames').mkdir(parents=True)
            self.clip = dict(schema='apollo.pitch/1', id=ident, session=self.session, split=self.split,
                state='recording', review='pending', created=time.time(), flight=self.flight, zone=self.zone.bounds,
                frames=[], dropped_at_start=dropped)
            atomic(self.clip_dir/'pitch.json', self.clip)
            self.journal = (self.clip_dir/'frames.jsonl').open('w', encoding='utf-8')
            for old, data in self.pre:
                self.append(old, data)
        if self.clip is not None:
            self.append(entry, jpeg)
            self.clip['dropped_frames'] = dropped-self.clip['dropped_at_start']
            if action:
                if action == 'finish': self.finish('zone_returned')
                elif action == 'timeout': self.finish('zone_timeout')
        self.pre.append((entry, jpeg)); self.pre_bytes += len(jpeg)
        while self.pre and (t-self.pre[0][0]['captured_ns']/1e9 > .65 or self.pre_bytes > 32*1024**2):
            self.pre_bytes -= len(self.pre.popleft()[1])
        if t-self.last_status > .5:
            self.status(zone_score=round(score, 3), dropped=dropped)
            self.last_status = t

    def close(self, reason='stopped'):
        self.finish(reason)
        atomic(self.root/'capture-status.json', dict(state='stopped', saved=self.saved, updated=time.time(), message=reason))


class RecorderService:
    """A bounded side queue references owned immutable capture frames, no second camera."""
    def __init__(self):
        self.samples = deque(maxlen=12)
        self.commands = deque(maxlen=4)
        self.available = threading.Condition()
        self.done = False
        self.requested = False
        self.dropped = 0
        self.thread = None

    def command(self, value):
        if value.get('operation') not in ('start', 'stop'):
            raise ValueError('Unknown pitch recording operation')
        start = value['operation'] == 'start'
        with self.available:
            if self.done or (self.thread is None and not start):
                return
            if len(self.commands) == self.commands.maxlen:
                raise ValueError('Pitch recorder is busy; try the command again')
            if self.thread is None:
                self.thread = threading.Thread(target=self.run, daemon=True, name='ApolloPitchRecorder')
                self.thread.start()
            # Draw the session boundary here so a slow disk cannot cause
            # samples from an earlier session to enter a new recording.
            self.samples.clear()
            self.commands.append(value)
            self.requested = start
            self.available.notify()

    def offer(self, sample):
        with self.available:
            if not self.requested:
                return
            if len(self.samples) == self.samples.maxlen:
                self.dropped += 1
                return
            self.samples.append(sample)
            self.available.notify()

    def _discard_failed_session(self):
        with self.available:
            if not self.commands:
                self.requested = False
                self.samples.clear()

    def run(self):
        recorder, config = None, None
        calibration_attempt = calibration_status = 0
        while True:
            # Wait on one signal for commands, samples and shutdown. Never
            # hold the capture lock during calibration, encoding or disk I/O.
            with self.available:
                self.available.wait_for(lambda: self.done or self.commands or self.samples)
                if self.done:
                    break
                command = self.commands.popleft() if self.commands else None
                if command is None:
                    sequence, captured_ns, frame = self.samples.popleft()
            if command is not None:
                try:
                    if recorder: recorder.close()
                    elif config:
                        atomic(Path(config['project'])/'capture-status.json', dict(state='stopped', updated=time.time()))
                    recorder = None
                    config = command if command['operation'] == 'start' else None
                    calibration_attempt = calibration_status = 0
                except Exception:
                    recorder, config = None, None
                    self._discard_failed_session()
                continue
            try:
                if recorder is None:
                    if captured_ns-calibration_attempt < 100_000_000: continue
                    calibration_attempt = captured_ns
                    recorder = PitchRecorder(config, frame)
                recorder.feed(sequence, captured_ns, frame, self.dropped)
            except AwaitZone as exc:
                if captured_ns-calibration_status > 500_000_000:
                    atomic(Path(config['project'])/'capture-status.json',dict(state='collecting',phase='calibrating',updated=time.time(),message=str(exc),dropped=self.dropped,saved=0))
                    calibration_status = captured_ns
            except Exception as exc:
                if recorder:
                    try: recorder.close(str(exc))
                    except OSError: pass
                try: atomic(Path(config['project'])/'capture-status.json', dict(state='error', message=str(exc), updated=time.time()))
                except OSError: pass
                self._discard_failed_session()
                recorder, config = None, None
            finally:
                del frame
        if recorder: recorder.close('capture_stopped')

    def close(self):
        with self.available:
            self.requested = False
            self.done = True
            self.commands.clear()
            self.samples.clear()
            self.available.notify()
        if self.thread is not None:
            self.thread.join(timeout=1.5)
