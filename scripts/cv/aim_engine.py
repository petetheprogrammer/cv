"""Owner reference implementation; customer decisions run in native code."""
import math
import secrets
import struct
import time
import cv2
from apollo_cv import Result
from apollo_cv.aim_detection import Detection, Detector, Settings, TeamEvidence, team_evidence, iou, image_tensor, resize_image, letterbox, stretch, decode_yolov8, decode_yolo_end2end, number

class Tracker:
    def __init__(self):
        self.reset()

    def reset(self):
        self.target = None
        self._lock = None
        self.position = None
        self.velocity = (0.0, 0.0)
        self.correction = (0.0, 0.0)
        self.time_ns = 0
        self.frame_ns = 0

    def step(self, detections, width, height, captured_ns, settings):
        if not captured_ns or (self.frame_ns and (captured_ns <= self.frame_ns or captured_ns-self.frame_ns > 100_000_000)):
            self.reset()
        self.frame_ns = captured_ns
        center = (width/2, height/2)
        def point(d):
            x1, y1, x2, y2 = d.box
            return ((x1+x2)/2, y1+(y2-y1)*settings.aim_y)
        candidates = [(math.dist(point(d), center), d) for d in detections]
        candidates = [(distance, d) for distance, d in candidates if distance <= settings.radius]
        candidates.sort(key=lambda pair: (pair[0], -pair[1].confidence))
        selected = None
        same = False
        if self._lock is not None:
            # Keep the visible identity even when a neighbor is closer to the
            # crosshair. A short, bounded motion estimate helps associate moving
            # boxes without treating arbitrary nearby detections as the target.
            previous = self._lock.box
            box_width, box_height = previous[2]-previous[0], previous[3]-previous[1]
            horizon = min(max(0, captured_ns-self.time_ns)/1e9, 0.05)
            shift = tuple(max(-size*0.4, min(size*0.4, self.velocity[i]*horizon))
                          for i, size in enumerate((box_width, box_height)))
            predicted = tuple(previous[i]+shift[i % 2] for i in range(4))
            matches = []
            for _, detection in candidates:
                if detection.label != self._lock.label:
                    continue
                width_ratio = (detection.box[2]-detection.box[0])/box_width
                height_ratio = (detection.box[3]-detection.box[1])/box_height
                if not (0.4 <= width_ratio <= 2.5 and 0.4 <= height_ratio <= 2.5):
                    continue
                overlap, predicted_overlap = iou(detection.box, previous), iou(detection.box, predicted)
                if max(overlap, predicted_overlap) >= 0.2:
                    matches.append((0.35*overlap+0.65*predicted_overlap, detection))
            matches.sort(key=lambda item: (-item[0], -item[1].confidence))
            ambiguous = bool(len(matches) > 1 and matches[0][0]-matches[1][0] < 0.05
                             and math.dist(point(matches[0][1]), point(matches[1][1])) > box_width*0.15)
            if matches and not ambiguous:
                selected, same = matches[0][1], True
            elif ambiguous or captured_ns-self.time_ns < 80_000_000:
                # Detection/color rejection can last a frame or two. Remember
                # identity briefly but never emit motion for a missing target.
                self.target = None
                self.correction = (0.0, 0.0)
                return None, None, self.correction
        if selected is None:
            if not candidates:
                self.reset()
                return None, None, (0.0, 0.0)
            selected = candidates[0][1]
        if same:
            # After an ambiguous overlap, old velocity is no longer evidence of
            # where the recovered target is moving.
            if captured_ns-self.time_ns >= 80_000_000:
                self.velocity = (0.0, 0.0)
                self.position = None
        else:
            self.velocity = self.correction = (0.0, 0.0)
            self.position = None
        position = point(selected)
        dt = (captured_ns-self.time_ns)/1e9 if self.time_ns else 0
        if same and self.position and dt > 0:
            raw = tuple(max(-2000.0, min(2000.0, (position[i]-self.position[i])/dt)) for i in range(2))
            self.velocity = tuple(0.5*raw[i]+0.5*self.velocity[i] for i in range(2))
        # Screen-space motion also contains camera movement and box jitter.
        # Bound lead to a quarter of the box so it cannot aim far off the body.
        dimensions = (selected.box[2]-selected.box[0], selected.box[3]-selected.box[1])
        lead = tuple(max(-size*0.25, min(size*0.25, self.velocity[i]*settings.lead_ms/1000))
                     for i, size in enumerate(dimensions))
        aim = tuple(position[i]+lead[i] for i in range(2))
        error = tuple(aim[i]-center[i] for i in range(2))
        # Keep familiar low-strength tuning. Above 50%, progressively increase
        # gain so full stick is available well inside the selection radius.
        # Strength controls pull; smoothing independently brakes the approach.
        snap = max(0.0, (settings.strength-50.0)/50.0)
        gain = settings.strength*(1.0+7.0*snap*snap)
        drive = tuple(error[i]/settings.radius*gain
                      if abs(error[i]) > settings.settle_px and settings.strength > 0 else 0.0
                      for i in range(2))
        magnitude = math.hypot(*drive)
        output = min(100.0, settings.deadzone+magnitude)
        # Distance to the per-axis stopping box, not the detected box edge.
        # Higher smoothing starts easing farther out. Apply after saturation so
        # even 100% strength slows near the target; leave far acquisition alone.
        # No historical output is blended in: braking, crossing and target loss
        # take effect on this frame instead of retaining an old strong push.
        brake_radius = settings.radius*0.65*(settings.smoothing_ms/200.0)
        if brake_radius > 0 and magnitude:
            remaining = math.hypot(*(max(0.0, abs(v)-settings.settle_px) for v in error))
            progress = min(1.0, remaining/brake_radius)
            easing = progress*(2.0-progress)
            # Preserve the deadzone floor so gentle assistance can still move
            # the game camera. Inside the stopping box, both axes are zero.
            output = settings.deadzone+(output-settings.deadzone)*easing
        self.correction = tuple(v/magnitude*output for v in drive) if magnitude else (0.0, 0.0)
        self.target, self._lock, self.position, self.time_ns = selected, selected, position, captured_ns
        return selected, aim, self.correction


def encode(session, sequence, settings, correction, visible):
    if not 1 <= session <= 0xffffffff or not 1 <= sequence <= 0xffffffff:
        raise ValueError("Aim sequence exhausted; restart vision")
    x, y = (round(v*100) for v in correction) if visible else (0, 0)
    if abs(x) > 10000 or abs(y) > 10000:
        raise ValueError("Aim correction exceeds the 100 percent limit")
    body = struct.pack(">4sBBHIIhhBBHIH", b"APAI", 1, int(visible), 32, session, sequence,
                       x, y, settings.button, 0, 50, settings.revision, 0)
    return body + struct.pack(">H", sum(body))


_detector = None
_tracker = Tracker()
_settings = Settings()
_session = 0
_sequence = 0
_manifest_path = ""
_previous_opencv_threads = None
_last_diagnostic_ns = 0


def configure(settings):
    global _detector, _settings, _session, _sequence, _manifest_path, _previous_opencv_threads, _last_diagnostic_ns
    close()
    _settings = Settings.read(settings)
    _manifest_path = settings.get("aim_model", "")
    _previous_opencv_threads = cv2.getNumThreads()
    try:
        cv2.setNumThreads(2)
        _detector = Detector(_manifest_path)
    except Exception:
        close()
        raise
    _tracker.reset()
    _session, _sequence = secrets.randbelow(0xffffffff)+1, 0
    _last_diagnostic_ns = 0
    print(f"Aim: team filter {_settings.team_filter}; OpenCV CPU threads {cv2.getNumThreads()}")


def update_settings(settings):
    global _settings
    if settings.get("aim_model", "") != _manifest_path:
        raise ValueError("Stop vision before changing the aim model")
    updated = Settings.read(settings)
    if updated != _settings:
        _tracker.reset()
    _settings = updated


def process(frame, context):
    global _sequence, _last_diagnostic_ns
    if _detector is None:
        raise RuntimeError("Aim model is not configured")
    _sequence += 1
    started_ns = time.perf_counter_ns()
    detections = _detector.detect(frame, _settings)
    detected_ns = time.perf_counter_ns()
    evidence = [team_evidence(frame, d) if _settings.team_filter == "red_blue" else TeamEvidence("model")
                for d in detections]
    eligible = [d for d, team in zip(detections, evidence) if team.team in ("model", "enemy")]
    height, width = frame.shape[:2]
    selected, aim, correction = _tracker.step(eligible, width, height, context.captured_ns, _settings)
    preview = None
    if getattr(context, "preview_requested", True):
        preview = frame.copy()
        cv2.circle(preview, (width//2, height//2), round(_settings.radius), (100, 100, 100), 1)
        for d, team in zip(detections, evidence):
            color = (70, 220, 120) if d is selected else (255, 160, 70) if team.team == "ally" else (70, 70, 230) if team.team == "enemy" else (150, 150, 150)
            status = "LOCK" if d is selected else "skip blue" if team.team == "ally" else "skip uncertain" if team.team == "unknown" else "enemy" if team.team == "enemy" else "candidate"
            x1, y1, x2, y2 = (round(v) for v in d.box)
            cv2.rectangle(preview, (x1, y1), (x2, y2), color, 2)
            cv2.putText(preview, f"{status} {_detector.labels[d.label]} {d.confidence:.2f}", (x1, max(16, y1-5)), cv2.FONT_HERSHEY_SIMPLEX, 0.5, color, 1)
        if aim:
            cv2.drawMarker(preview, tuple(round(v) for v in aim), (70, 220, 120), cv2.MARKER_CROSS, 14, 2)
    # Include filtering/drawing time in the freshness check. The native router
    # checks the capture timestamp again before forwarding anything to Titan.
    now = time.perf_counter_ns()
    fresh = context.captured_ns > 0 and 0 <= now-context.captured_ns < 50_000_000
    if now-_last_diagnostic_ns >= 1_000_000_000:
        _last_diagnostic_ns = now
        print(f"Aim: detect {(detected_ns-started_ns)/1e6:.1f} ms, total {(now-started_ns)/1e6:.1f} ms; "
              f"eligible {len(eligible)}/{len(detections)}; filter {_settings.team_filter}; "
              f"{'tracking' if selected and fresh else 'no fresh target'}")
    return Result(preview=preview, feedback=encode(_session, _sequence, _settings, correction,
                  selected is not None and fresh and _settings.strength > 0))


def close():
    global _detector, _previous_opencv_threads
    _detector = None
    _tracker.reset()
    previous, _previous_opencv_threads = _previous_opencv_threads, None
    if previous is not None:
        cv2.setNumThreads(previous)
