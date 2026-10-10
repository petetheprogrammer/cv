"""Shared ONNX target measurements and pixel classification.

Requires a trained model manifest; never substitutes fabricated detections.
No tracking decisions, controller packets or USB access belong in this module.
"""
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import time

import cv2
import numpy as np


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
