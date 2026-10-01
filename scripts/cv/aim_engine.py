"""Apollo local ONNX target tracking. See docs/apollo-aim-engine.md.

Requires a trained model manifest; never substitutes fabricated detections.
This module has no USB access. Apollo validates the APAI message separately.
"""
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import secrets
import struct
import time

import cv2
import numpy as np
from apollo_cv import Result


@dataclass(frozen=True)
class Detection:
    box: tuple[float, float, float, float]
    confidence: float
    label: int


def number(settings, key, default, lower, upper):
    value = settings.get(key, default)
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value) or not lower <= value <= upper:
        raise ValueError(f"{key} must be between {lower} and {upper}")
    return float(value)


@dataclass(frozen=True)
class Settings:
    button: int = 16
    revision: int = 1
    aim_y: float = 0.5
    radius: float = 240
    strength: float = 20
    smoothing_ms: float = 35  # Legacy field/key; now a unitless 0..200 approach-easing amount.
    confidence: float = 0.5
    lead_ms: float = 0
    deadzone: float = 15
    settle_px: float = 3
    team_filter: str = "off"

    @classmethod
    def read(cls, settings):
        button = number(settings, "aim_button", 16, 0, 17)
        revision = number(settings, "aim_revision", 1, 1, 0xffffffff)
        if int(button) != button or int(revision) != revision:
            raise ValueError("Aim button and revision must be integers")
        team_filter = settings.get("aim_team_filter", "off")
        if team_filter not in ("off", "red_blue"):
            raise ValueError("aim_team_filter must be off or red_blue")
        return cls(int(button), int(revision),
                   number(settings, "aim_y", 0.5, 0, 1),
                   number(settings, "aim_radius", 240, 20, 960),
                   number(settings, "aim_strength", 20, 0, 100),
                   number(settings, "aim_smoothing_ms", 35, 0, 200),
                   number(settings, "aim_confidence", 0.5, 0.05, 1),
                   number(settings, "aim_lead_ms", 0, 0, 100),
                   number(settings, "aim_deadzone", 15, 0, 30),
                   number(settings, "aim_settle_px", 3, 0, 20), team_filter)


@dataclass(frozen=True)
class TeamEvidence:
    team: str
    red: int = 0
    blue: int = 0


def team_evidence(frame, detection):
    """Conservative red/blue screen-color gate, not a semantic team classifier.

    Examine only a detected player's crop and the small nameplate region above
    it. Require spread-out outline evidence or a centered horizontal nameplate;
    a few red pixels or a red patch in the middle of a skin are insufficient.
    Centered nameplates take priority over body/background colors. A blue plate
    always blocks aim; conflicting plates or conflicting body colors are ambiguous.
    Unknown/occluded colors never authorize aim.
    """
    height, width = frame.shape[:2]
    x1, y1, x2, y2 = detection.box
    box_w, box_h = x2-x1, y2-y1
    if box_w < 6 or box_h < 12:
        return TeamEvidence("unknown")
    left, right = max(0, math.floor(x1)), min(width, math.ceil(x2))
    top, bottom = max(0, math.floor(y1-box_h*.24)), min(height, math.ceil(y2))
    if right <= left or bottom <= top:
        return TeamEvidence("unknown")
    crop = frame[top:bottom, left:right]
    scale = min(1.0, 192/crop.shape[1], 384/crop.shape[0])
    if scale < 1:
        crop = cv2.resize(crop, (max(1, round(crop.shape[1]*scale)), max(1, round(crop.shape[0]*scale))),
                          interpolation=cv2.INTER_AREA)
    hsv = cv2.cvtColor(crop, cv2.COLOR_BGR2HSV)
    red = cv2.inRange(hsv, (0, 110, 110), (10, 255, 255)) | cv2.inRange(hsv, (168, 110, 110), (179, 255, 255))
    # Blue/cyan text is often less saturated after video compression and scaling.
    blue = cv2.inRange(hsv, (85, 85, 105), (135, 255, 255))
    body_start = max(0, min(crop.shape[0], round((y1-top)*scale)))

    def evidence(mask, reject_solid=False):
        body = mask[body_start:]
        h, w = body.shape
        if h < 4 or w < 3:
            return False, False, 0
        if reject_solid:
            # Broad solid costume/background patches are not outline evidence.
            _, labels, stats, _ = cv2.connectedComponentsWithStats(body, connectivity=8)
            keep = np.ones(len(stats), dtype=np.uint8)
            keep[0] = 0
            for index, (_, _, cw, ch, area) in enumerate(stats[1:], 1):
                if cw > max(3, w*.12) and ch > max(3, h*.06) and area/(cw*ch) > .55:
                    keep[index] = 0
            body = keep[labels]*255
        # Outer thirds favor silhouettes over colored costume patches.
        edges = body.copy()
        edges[:, max(1, w//3):max(2, 2*w//3)] = 0
        ys, xs = np.nonzero(edges)
        count = len(xs)
        enough = count >= max(8, round((h+w)*.08))
        outline = enough and np.ptp(ys) >= h*.22 and np.ptp(xs) >= w*.2
        # A nameplate must be horizontal and centered on this player's box.
        plate = mask[:min(mask.shape[0], body_start+max(1, round(h*.1)))]
        nameplate = False
        if plate.size:
            merged = cv2.morphologyEx(plate, cv2.MORPH_CLOSE, np.ones((1, 5), np.uint8))
            components, _, stats, _ = cv2.connectedComponentsWithStats(merged, connectivity=8)
            for x, y, cw, ch, area in stats[1:components]:
                if (cw >= max(8, w*.18) and cw >= ch*2.0 and area >= 8
                        and y > 0 and ch <= max(8, h*.15)
                        and abs(x+cw/2-w/2) <= w*.30):
                    nameplate = True
                    break
        return bool(outline), nameplate, count

    red_outline, red_plate, red_count = evidence(red, reject_solid=True)
    blue_outline, blue_plate, blue_count = evidence(blue)
    # Nameplates are more useful than costume/floor colors. Conflicting plates
    # are ambiguous; a blue plate always blocks aiming even over a red costume.
    if blue_plate:
        team = "unknown" if red_plate else "ally"
    elif red_plate:
        team = "enemy"
    elif blue_outline:
        team = "unknown" if red_outline else "ally"
    else:
        team = "enemy" if red_outline else "unknown"
    return TeamEvidence(team, red_count, blue_count)


def iou(a, b):
    intersection = max(0, min(a[2], b[2])-max(a[0], b[0])) * max(0, min(a[3], b[3])-max(a[1], b[1]))
    union = (a[2]-a[0])*(a[3]-a[1])+(b[2]-b[0])*(b[3]-b[1])-intersection
    return intersection/union if union > 0 else 0


def image_tensor(image, tensor=None):
    """Write RGB/NCHW without allocating two full float images per frame.

    Detector owns this buffer and runs synchronously on one worker thread.
    Division (rather than reciprocal multiplication) preserves the previous
    float32 preprocessing exactly, including small-ball confidence scores.
    """
    if tensor is None:
        tensor = np.empty((1, 3, *image.shape[:2]), dtype=np.float32)
    for channel in range(3):
        np.copyto(tensor[0, channel], image[:, :, 2-channel])
    np.divide(tensor, np.float32(255), out=tensor)
    return tensor


def resize_image(frame, size, *, padded=True, canvas=None):
    height, width = frame.shape[:2]
    if not padded:
        return cv2.resize(frame, (size, size), dst=canvas, interpolation=cv2.INTER_LINEAR), (size/width, size/height, 0, 0)
    scale = min(size/width, size/height)
    resized_width, resized_height = round(width*scale), round(height*scale)
    left, top = (size-resized_width)//2, (size-resized_height)//2
    if canvas is None:
        canvas = np.empty((size, size, 3), dtype=np.uint8)
    canvas.fill(114)
    cv2.resize(frame, (resized_width, resized_height),
               dst=canvas[top:top+resized_height, left:left+resized_width], interpolation=cv2.INTER_LINEAR)
    return canvas, (scale, scale, left, top)


def letterbox(frame, size, *, tensor=None, canvas=None):
    image, transform = resize_image(frame, size, canvas=canvas)
    return image_tensor(image, tensor), transform


def stretch(frame, size, *, tensor=None, canvas=None):
    image, transform = resize_image(frame, size, padded=False, canvas=canvas)
    return image_tensor(image, tensor), transform


def decode_yolov8(output, classes, allowed, confidence, transform, frame_shape):
    """Raw [1,4+C,N] contract shared by v5u/v8/v9/11/12; legacy ID retained."""
    if not isinstance(output, np.ndarray) or output.ndim != 3 or output.shape[0] != 1 or output.shape[1] != 4+classes:
        raise ValueError("Model must export raw YOLOv8 [1,4+classes,N] output without NMS")
    if output.shape[2] > 100000 or not np.isfinite(output).all():
        raise ValueError("Invalid or unbounded model output")
    rows = output[0].T
    # Class selection happens after argmax: an ally must not be relabeled as an enemy.
    labels = rows[:, 4:].argmax(axis=1)
    scores = rows[np.arange(len(rows)), labels+4]
    keep = (scores >= confidence) & np.isin(labels, tuple(allowed)) & (rows[:, 2] > 0) & (rows[:, 3] > 0)
    indices = np.flatnonzero(keep)
    indices = indices[np.argsort(-scores[indices], kind="stable")[:1000]]
    scale_x, scale_y, left, top = transform
    height, width = frame_shape[:2]
    detections = []
    for index in indices:
        x, y, w, h = rows[index, :4]
        box = (float(np.clip((x-w/2-left)/scale_x, 0, width)),
               float(np.clip((y-h/2-top)/scale_y, 0, height)),
               float(np.clip((x+w/2-left)/scale_x, 0, width)),
               float(np.clip((y+h/2-top)/scale_y, 0, height)))
        if box[2]-box[0] < 2 or box[3]-box[1] < 2:
            continue
        candidate = Detection(box, float(scores[index]), int(labels[index]))
        if any(d.label == candidate.label and iou(d.box, box) > 0.45 for d in detections):
            continue
        detections.append(candidate)
        if len(detections) >= 64:
            break
    return detections


def decode_yolo_end2end(output, classes, allowed, confidence, transform, frame_shape):
    """NMS-free [1,N,6]: x1,y1,x2,y2,score,class. Never guess from shape."""
    if not isinstance(output, np.ndarray) or output.ndim != 3 or output.shape[0] != 1 or output.shape[2] != 6 or not 0 < output.shape[1] <= 1000 or not np.isfinite(output).all():
        raise ValueError('Expected a finite end-to-end YOLO [1,N,6] output with at most 1000 detections')
    rows = output[0]
    labels, scores = rows[:, 5], rows[:, 4]
    if np.any((labels != np.floor(labels)) | (labels < 0) | (labels >= classes)) or np.any((scores < 0) | (scores > 1)):
        raise ValueError('Invalid end-to-end class IDs or confidence values')
    keep = (scores >= confidence) & np.isin(labels, tuple(allowed)) & (rows[:, 2] > rows[:, 0]) & (rows[:, 3] > rows[:, 1])
    indices = np.flatnonzero(keep)
    indices = indices[np.argsort(-scores[indices], kind='stable')]
    scale_x, scale_y, left, top = transform
    height, width = frame_shape[:2]
    detections = []
    for index in indices:
        x1, y1, x2, y2 = rows[index, :4]
        box = (float(np.clip((x1-left)/scale_x, 0, width)), float(np.clip((y1-top)/scale_y, 0, height)),
               float(np.clip((x2-left)/scale_x, 0, width)), float(np.clip((y2-top)/scale_y, 0, height)))
        if box[2]-box[0] >= 2 and box[3]-box[1] >= 2:
            detections.append(Detection(box, float(scores[index]), int(labels[index])))
        if len(detections) >= 64:
            break
    return detections


class Detector:
    def __init__(self, manifest_path):
        if not isinstance(manifest_path, str) or not manifest_path:
            raise ValueError("Choose a trained aim model manifest (.json) before starting vision")
        path = Path(manifest_path).resolve(strict=True)
        if path.stat().st_size > 65536:
            raise ValueError("Aim model manifest is too large")
        manifest = json.loads(path.read_text(encoding="utf-8-sig"))
        self.preprocessing = manifest.get("preprocessing", "letterbox")
        if self.preprocessing not in ("letterbox", "stretch"):
            raise ValueError("Model preprocessing must be letterbox or stretch")
        decoders = {'yolov8': decode_yolov8, 'yolo-end2end': decode_yolo_end2end}
        if manifest.get("schema") != "apollo.aim-model/1" or manifest.get("output") not in decoders:
            raise ValueError("Unsupported aim model manifest schema or output")
        self.decode = decoders[manifest['output']]
        self.labels = manifest.get("classes")
        if not isinstance(self.labels, list) or not 1 <= len(self.labels) <= 256 or any(not isinstance(x, str) or not x or len(x)>100 for x in self.labels) or len(set(self.labels)) != len(self.labels):
            raise ValueError("Model manifest requires unique class names")
        targets = manifest.get("target_classes")
        if not isinstance(targets, list) or not targets or any(x not in self.labels for x in targets):
            raise ValueError("Specify the enemy classes explicitly in target_classes")
        self.allowed = frozenset(self.labels.index(x) for x in targets)
        self.size = manifest.get("input_size")
        if type(self.size) is not int or self.size < 160 or self.size > 1280 or self.size % 32:
            raise ValueError("Model input_size must be a multiple of 32 between 160 and 1280")
        model = (path.parent / manifest["model"]).resolve(strict=True)
        if model.suffix.lower() != ".onnx" or model.stat().st_size > 512*1024*1024:
            raise ValueError("Expected a local ONNX model of at most 512 MiB")
        with model.open("rb") as stream:
            digest = hashlib.file_digest(stream, "sha256").hexdigest()
        if digest != manifest.get("sha256"):
            raise ValueError("Aim model hash does not match its manifest")
        from apollo_cv.cuda import prepare_cuda
        ort = prepare_cuda()
        if "CUDAExecutionProvider" not in ort.get_available_providers():
            raise RuntimeError("CUDA is unavailable. Run tools/setup-aim.ps1 with this Python interpreter")
        self._gpu_input = None
        # CuPy is optional (installed by setup-meter-cuda.ps1). Without it,
        # input preparation uses reusable CPU buffers; inference stays CUDA.
        try:
            from apollo_cv.onnx_input import CudaImageInput
            self._gpu_input = CudaImageInput(self.size)
        except Exception as error:
            print(f"CUDA image preparation unavailable; using reusable CPU input buffers: {error}")
        options = ort.SessionOptions()
        options.intra_op_num_threads = 2
        # CUDA does the model work; CPU helper threads need not busy-wait.
        options.add_session_config_entry("session.intra_op.allow_spinning", "0")
        options.log_severity_level = 3
        self.session = ort.InferenceSession(str(model), sess_options=options,
                                           providers=[("CUDAExecutionProvider", self._gpu_input.provider_options if self._gpu_input else {"device_id": 0}), "CPUExecutionProvider"])
        if self.session.get_providers()[0] != "CUDAExecutionProvider":
            raise RuntimeError("The model failed to initialize CUDA; CPU fallback is disabled for this profile")
        self.session.disable_fallback()
        inputs, outputs = self.session.get_inputs(), self.session.get_outputs()
        if len(inputs) != 1 or inputs[0].type != "tensor(float)" or inputs[0].shape != [1, 3, self.size, self.size] or len(outputs) != 1:
            raise ValueError("Export a static float32 batch-1 YOLO ONNX model with one output")
        self.input_name = inputs[0].name
        self._tensor = np.empty((1, 3, self.size, self.size), np.float32)
        self._canvas = self._gpu_input.canvas if self._gpu_input else np.empty((self.size, self.size, 3), np.uint8)
        # Warm up before opening capture; never draw or transmit this output.
        if self._gpu_input:
            self._gpu_input.bind(self.session)
            self._canvas.fill(0)
            warm = self._gpu_input.run(self.session)
        else:
            warm = self.session.run(None, {self.input_name: np.zeros((1, 3, self.size, self.size), np.float32)})[0]
        self.decode(warm, len(self.labels), self.allowed, 1.0, (1, 1, 0, 0), (self.size, self.size))
        print(f"Aim model: {model.name}; CUDA provider; {self.size}px; targets: {', '.join(targets)}; "
              f"{'CUDA image preparation' if self._gpu_input else 'reusable CPU image preparation'}")

    def detect(self, frame, settings):
        image, transform = resize_image(frame, self.size, padded=self.preprocessing == 'letterbox', canvas=self._canvas)
        if self._gpu_input:
            output = self._gpu_input.run(self.session)
        else:
            tensor = image_tensor(image, self._tensor)
            output = self.session.run(None, {self.input_name: tensor})[0]
        return self.decode(output, len(self.labels), self.allowed, settings.confidence, transform, frame.shape)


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
