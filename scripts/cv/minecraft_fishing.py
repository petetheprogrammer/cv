"""Apollo Minecraft fishing: CUDA bobber detection and bounded Titan L2 pulses.

Enable only with a fishing rod equipped, facing water. Reel on a tracked box
drop; send one recovery L2 after each four seconds without a detected bobber.
See docs/apollo-fishing.md.
"""
from dataclasses import dataclass
from collections import deque
import math
import secrets
import statistics
import struct
import time
import cv2
from apollo_cv import Result
from aim_engine import Detector

BOBBER_CLASSES = frozenset(('bobber', 'on_water', 'under_water'))
MISSING_RECOVERY_MS = 4000
TRACK_HOLD_MS = 750
CAST_SETTLE_MS = 500


def supported_model(labels, allowed):
    return (set(labels) == {'bobber'} or set(labels) == {'on_water','under_water'}) and len(allowed) == len(labels)


@dataclass(frozen=True)
class Settings:
    confidence: float = .4
    enabled: bool = False
    revision: int = 1
    recast_ms: int = 1000
    drop_px: float = 12.0

    @classmethod
    def read(cls, value):
        confidence = float(value.get('fishing_confidence', .4))
        recast = int(value.get('fishing_recast_ms', 1000))
        revision = int(value.get('fishing_revision', 1))
        enabled = value.get('fishing_enabled', False)
        drop = float(value.get('fishing_drop_px', 12))
        if not math.isfinite(confidence) or not .01 <= confidence <= .95 or not 500 <= recast <= 4000:
            raise ValueError('Fishing confidence must be 1–95%; recast delay 500–4000 ms')
        if type(enabled) is not bool or not 1 <= revision <= 0xffffffff:
            raise ValueError('Invalid fishing enable/revision setting')
        if not math.isfinite(drop) or not 4 <= drop <= 60:
            raise ValueError('Bite drop must be 4-60 pixels at 1080p')
        return cls(confidence, enabled, revision, recast, drop)


def center(box):
    return ((box[0]+box[2])/2, (box[1]+box[3])/2)


def plausible_bobber(box, width, height):
    # A held rod can be mislabeled as bobber, especially at low confidence.
    # Reject those large boxes before they can anchor a guide or reset recovery.
    bw, bh = box[2]-box[0], box[3]-box[1]
    return (all(math.isfinite(v) for v in box) and 2 <= bw <= width*.06
            and 2 <= bh <= height*.10)


class BoxMotion:
    """Track model-box displacement; class changes and missing boxes cannot reel."""
    def __init__(self):
        self.reset()

    def reset(self):
        self.samples = deque(maxlen=60)
        self.baseline = self.last_box = self.last_ms = None
        self.drop = 0.0
        self.dip_since = None
        self.dip_frames = 0

    @property
    def ready(self):
        return self.baseline is not None

    def miss(self, now):
        self.dip_frames = 0
        self.dip_since = None
        if self.last_ms is not None and now-self.last_ms > TRACK_HOLD_MS:
            self.reset()

    def accepts(self, box, now, width, height, threshold):
        if self.last_box is None or now-self.last_ms > TRACK_HOLD_MS:
            return True
        x, y = center(box)
        px, py = center(self.last_box)
        bw, bh = box[2]-box[0], box[3]-box[1]
        pw, ph = self.last_box[2]-self.last_box[0], self.last_box[3]-self.last_box[1]
        drop = threshold*height/1080
        # Downward movement is the bite signal. A large upward jump must not
        # inherit the old reference and leave a persistent negative drop.
        anchor = self.baseline if self.ready else py
        return (abs(x-px) <= max(24*width/1920, 1.5*pw)
                and y-anchor >= -max(24*height/1080, drop)
                and y-py <= max(100*height/1080, 4*drop)
                and .4 <= bw/max(1,pw) <= 2.5
                and .4 <= bh/max(1,ph) <= 2.5)

    def observe(self, box, now, width, height, threshold):
        if self.last_ms is not None and (now-self.last_ms > TRACK_HOLD_MS or now <= self.last_ms):
            self.reset()
        if not self.accepts(box,now,width,height,threshold):
            self.miss(now)
            return False
        threshold *= height/1080
        x, y = center(box)
        previous_ms = self.last_ms
        if previous_ms is not None and now-previous_ms > 75:
            self.dip_frames = 0
            self.dip_since = None
        self.last_box, self.last_ms = box, now
        if not self.ready:
            self.samples.append((now,y))
            while self.samples and now-self.samples[0][0] > 450:
                self.samples.popleft()
            values = [v for _,v in self.samples]
            middle = statistics.median(values)
            stable = [(t,v) for t,v in self.samples if abs(v-middle) <= max(2*height/1080, threshold*.25)]
            if (len(stable) >= 5 and len(stable) >= .7*len(values)
                    and stable[-1][0]-stable[0][0] >= 200
                    and abs(statistics.median(v for _,v in stable[-3:])-
                            statistics.median(v for _,v in stable[:3])) <= max(3*height/1080,threshold*.2)):
                self.baseline = statistics.median(v for _,v in stable)
            return False
        self.drop = y-self.baseline
        if self.drop >= threshold:
            if not self.dip_frames:
                self.dip_since = now
            self.dip_frames += 1
            return self.dip_frames >= 2 and now-self.dip_since >= 15
        self.dip_frames = 0
        self.dip_since = None
        # Follow small, slow bobbing without chasing a downward bite.
        if abs(self.drop) < threshold*.5 and previous_ms is not None:
            self.baseline += self.drop * min(.1, max(0,now-previous_ms)/2000)
        return False



class Fisher:
    """Frame-time state machine. Pulse IDs remain stable across retransmission."""
    def __init__(self):
        self.reset()

    def reset(self):
        self.state = 'off'
        self.message = 'Auto-fishing off'
        self.last_ms = self.since = self.last_seen = None
        self.attempts = 0
        self.motion = BoxMotion()
        self.box = None
        self.action = 0
        self.pulse_at = None
        self.missing_since = None
        self.neutral_until = None

    def enter(self, state, now, message):
        self.state, self.since, self.message = state, now, message

    def pause(self, now, message):
        self.pulse_at = None
        self.enter('paused', now, message + ' - toggle off/on to retry')

    def pulse(self, now, state, message):
        if self.action >= 65535:
            self.pause(now, 'Command limit reached')
            return
        self.action += 1
        self.pulse_at = now
        self.enter(state, now, message)

    def cast(self, now, message='No bobber detected - casting L2'):
        self.box = None
        self.last_seen = None
        self.missing_since = now
        self.motion.reset()
        self.pulse(now, 'casting', message)

    def step(self, detections, labels, width, height, now, settings, fresh=True):
        if not settings.enabled:
            self.reset()
            return 0, 0
        if self.state == 'paused':
            return 0, 0
        if not fresh or (self.last_ms is not None and (now <= self.last_ms or now-self.last_ms > 150)):
            # A delayed frame is not a missing bobber or a new bite. Cancel any
            # pending recast, keep action IDs, and reacquire on fresh pictures.
            self.pulse_at = self.missing_since = self.last_seen = None
            self.box = None
            self.motion.reset()
            self.neutral_until = None
            self.enter('recovering', now, 'Capture delayed - waiting for fresh frames')
            self.last_ms = now
            return 0, 0
        if self.state in ('off', 'recovering'):
            self.neutral_until = now+200
            self.enter('arming', now, 'Looking for bobber - recovery L2 after 4 seconds unseen')
        self.last_ms = now
        # Choose a bobber near the crosshair initially. Detections arrive in
        # full-frame coordinates from the top-two-thirds detection region.
        candidates = []
        for d in detections:
            x, y = center(d.box)
            if (labels[d.label] in BOBBER_CLASSES and 0 <= x < width and 0 <= y < height
                    and plausible_bobber(d.box,width,height)
                    and self.motion.accepts(d.box,now,width,height,settings.drop_px)):
                candidates.append(d)
        chosen = min(candidates, key=lambda d: math.dist(center(d.box),center(self.box) if self.box else (width/2,height/2))-.01*d.confidence, default=None)
        if chosen is not None and self.state == 'arming':
            self.enter('acquiring', now, 'Bobber seen - learning its resting height')
        bite = False
        if chosen:
            self.last_seen = now
            self.box = chosen.box
            self.missing_since = None
            if self.state != 'reeling' and not (self.state == 'casting' and now-self.since < CAST_SETTLE_MS):
                bite = self.motion.observe(chosen.box,now,width,height,settings.drop_px)
        else:
            if self.missing_since is None:
                self.missing_since = now
            self.motion.miss(now)

        missing_ms = now-self.missing_since if self.missing_since is not None else 0
        if self.neutral_until is not None and now < self.neutral_until:
            return 0, 0
        missing = missing_ms >= 500
        # One recovery press for each complete four-second interval of fresh
        # empty detections. Any bobber resets the interval. A scheduled recast
        # owns its own action and takes priority over recovery.
        if self.state != 'reeling' and missing_ms >= MISSING_RECOVERY_MS:
            self.cast(now, 'No bobber for 4 seconds - recovery L2')
        elif self.state == 'arming':
            return 0, 0  # Establish neutral handshake before the first action.
        elif self.state == 'acquiring':
            if self.motion.ready:
                self.enter('waiting', now, 'Bobber tracked - waiting for downward movement')
            elif missing:
                self.message = 'Bobber unseen - waiting for 4-second recovery'
            elif chosen:
                self.message = 'Bobber found - learning stable resting height'
        elif self.state == 'casting':
            if now-self.since >= CAST_SETTLE_MS and self.motion.ready:
                self.enter('waiting', now, 'Bobber tracked - waiting for downward movement')
            elif missing:
                self.message = 'L2 sent - waiting for bobber; recovery after 4 seconds'
            elif chosen:
                self.message = ('Cast sent - waiting for bobber to land' if now-self.since < CAST_SETTLE_MS
                                else 'Bobber found - learning stable resting height')
        elif self.state == 'waiting':
            if bite:
                self.attempts += 1
                self.pulse(now, 'reeling', 'Box moved down - reeling L2; recast scheduled')
                self.motion.reset()
            elif not chosen:
                if self.motion.ready:
                    self.message = 'Bobber briefly lost - holding guide; waiting for detection'
                else:
                    self.enter('acquiring',now,'Reacquiring bobber - guide returns after stable detection')
            elif chosen:
                if not self.motion.ready:
                    self.enter('acquiring', now, 'Reacquiring bobber resting height')
                else:
                    self.message = 'Bobber tracked - waiting for downward movement'
        elif self.state == 'reeling':
            # A reel always owns one follow-up cast. Stale/overlapping bobber
            # boxes from the retrieval animation cannot cancel that cast. The
            # receiver's 80 ms pulse finishes well before the minimum 500 ms
            # recast delay, so this is a separate L2 press with a new action ID.
            if now-self.since >= settings.recast_ms:
                self.cast(now, 'Recasting L2 - waiting for bobber')
        if self.state == 'paused' or self.action == 0:
            return 0, 0
        if self.pulse_at is not None and now-self.pulse_at < 100:
            return 3, self.action
        return 1, 0


def encode(session, sequence, revision, flags, action=0):
    if not 1 <= sequence <= 0xffffffff:
        raise ValueError('Fishing sequence exhausted; restart vision')
    body = struct.pack('>4sBBHIIHHHI', b'APFI', 1, flags, 28, session, sequence,
                       action, 80 if flags == 3 else 0, 150, revision)
    return body + struct.pack('>H', sum(body))


_detector = None
_settings = Settings()
_fisher = Fisher()
_session = _sequence = 0
_model = ''
_old_threads = None
_last_message = ''


def configure(settings):
    global _detector, _settings, _session, _sequence, _model, _old_threads
    close()
    _settings = Settings.read(settings)
    _model = settings.get('fishing_model', '')
    _old_threads = cv2.getNumThreads()
    cv2.setNumThreads(2)
    try:
        _detector = Detector(_model)
        if not supported_model(_detector.labels, _detector.allowed):
            raise ValueError('Choose a Minecraft model with bobber, or on_water and under_water classes')
    except Exception:
        close()
        raise
    _session, _sequence = secrets.randbelow(0xffffffff)+1, 0
    _fisher.reset()
    print('Fishing: CUDA detector ready; L2 cast/reel; automation starts OFF')


def update_settings(settings):
    global _settings, _session, _sequence
    if settings.get('fishing_model', '') != _model:
        raise ValueError('Stop vision before changing the fishing model')
    updated = Settings.read(settings)
    if updated.revision != _settings.revision or updated.enabled != _settings.enabled:
        _fisher.reset()
        _session, _sequence = secrets.randbelow(0xffffffff)+1, 0
    elif updated.drop_px != _settings.drop_px:
        # Moving the trigger line does not change the bobber's resting height.
        # Require new bite confirmations under the new threshold, retaining
        # the established guide instead of forcing another acquisition.
        _fisher.motion.dip_frames = 0
        _fisher.motion.dip_since = None
    _settings = updated


def process(frame, context):
    global _sequence, _last_message
    if _detector is None:
        raise RuntimeError('Fishing detector is not configured')
    h, w = frame.shape[:2]
    detection_height = max(1, h*2//3)
    # Crop before inference so HUD/held-item pixels never reach the detector.
    # Origin remains (0, 0): decoded boxes need no offset. Keep full-frame
    # dimensions for motion thresholds and crosshair/preview coordinates.
    detections = [d for d in _detector.detect(frame[:detection_height], _settings)
                  if plausible_bobber(d.box,w,h)]
    now = time.perf_counter_ns()
    fresh = context.captured_ns > 0 and 0 <= now-context.captured_ns < 75_000_000
    flags, action = _fisher.step(detections, _detector.labels, w, h, context.captured_ns/1e6, _settings, fresh)
    preview = None
    if getattr(context, "preview_requested", True):
        preview = frame.copy()
        cv2.line(preview,(0,detection_height),(w-1,detection_height),(135,135,135),1)
        cv2.putText(preview,'Detection area ends here',(20,detection_height-8),0,.45,(190,190,190),1)
        for d in detections:
            x1,y1,x2,y2 = map(round, d.box)
            color = (40,180,255) if _detector.labels[d.label] == 'under_water' else (255,220,40)
            cv2.rectangle(preview,(x1,y1),(x2,y2),color,2)
            cv2.putText(preview,f'{_detector.labels[d.label]} {d.confidence:.2f}',(x1,max(18,y1-6)),0,.55,color,1)
        if _fisher.motion.ready and _fisher.box is not None:
            x1,_,x2,_ = map(round,_fisher.box)
            baseline = round(_fisher.motion.baseline)
            trigger = round(baseline+_settings.drop_px*h/1080)
            observed = _fisher.motion.last_ms == context.captured_ns/1e6
            cv2.line(preview,(x1-12,baseline),(x2+12,baseline),(255,200,40) if observed else (150,150,150),2)
            cv2.line(preview,(x1-12,trigger),(x2+12,trigger),(40,200,255) if observed else (150,150,150),2)
            readout = f'Drop {_fisher.motion.drop:.1f} / {_settings.drop_px*h/1080:.0f} px' if observed else 'Reacquiring bobber'
            cv2.putText(preview,readout,
                        (x2+18,max(20,baseline)),0,.5,(255,255,255),1)
        cv2.putText(preview,_fisher.message,(20,36),0,.65,(255,255,255),2)
        cv2.putText(preview,f'Reel attempts: {_fisher.attempts}',(20,64),0,.55,(220,220,220),1)
    status = (_fisher.message, _fisher.action)
    if status != _last_message:
        print(f'Fishing: {_fisher.message}; action {_fisher.action}')
        _last_message = status
    _sequence += 1
    return Result(preview=preview, feedback=encode(_session,_sequence,_settings.revision,flags,action))


def close():
    global _detector, _old_threads, _last_message
    _detector = None
    _fisher.reset()
    if _old_threads is not None:
        cv2.setNumThreads(_old_threads)
        _old_threads = None
    _last_message = ''
