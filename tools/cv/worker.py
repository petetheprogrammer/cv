"""Apollo's independent Python CV worker. Never imports Gtuner or opens Titan.

Wire protocol and the trusted-local-script boundary: docs/apollo-cv-api.md.
Heavy dependencies, script code and capture are loaded only after start arrives.
"""
from __future__ import annotations

import argparse
import base64
import ctypes
import importlib.util
import json
import math
import os
from pathlib import Path
import queue
import struct
import sys
import threading
import time
import traceback
from types import MappingProxyType

COMMAND_LIMIT = 65536
EVENT_LIMIT = 4 * 1024 * 1024 + 65536
FRAME_METADATA_LIMIT = 65536
PREVIEW_TRANSPORT = "APJ1"
MAX_WIDTH = 3840
MAX_HEIGHT = 2160
PREVIEW_FPS = 60
PREVIEW_WIDTH = 1920
PREVIEW_HEIGHT = 1080
PREVIEW_JPEG_QUALITY = 92
PREVIEW_BYTE_LIMIT = 3 * 1024 * 1024
MAX_FRAME_AGE_MS = 250
MAX_CONTROLLER_AGE_NS = 75_000_000
MAX_COUNTER = 9007199254740991


def clock_ms():
    if sys.platform == "win32":
        tick = ctypes.windll.kernel32.GetTickCount64
        tick.restype = ctypes.c_ulonglong
        return int(tick())
    # Used by portable unit tests. The Windows host contract uses GetTickCount64.
    return time.monotonic_ns() // 1_000_000


def strict_json(raw):
    def reject_constant(value):
        raise ValueError("Non-finite JSON numbers are not accepted")

    def reject_duplicates(pairs):
        result = {}
        for key, value in pairs:
            if key in result:
                raise ValueError("Duplicate JSON field")
            result[key] = value
        return result

    value = json.loads(raw, parse_constant=reject_constant,
                       object_pairs_hook=reject_duplicates)
    if not isinstance(value, dict):
        raise ValueError("Command must be a JSON object")
    count = 0

    def visit(item, depth):
        nonlocal count
        count += 1
        if count > 4096 or depth > 12:
            raise ValueError("Command structure exceeds limits")
        if isinstance(item, dict):
            for key, child in item.items():
                if len(key) > 512:
                    raise ValueError("Command key exceeds limit")
                visit(child, depth + 1)
        elif isinstance(item, list):
            for child in item:
                visit(child, depth + 1)
        elif isinstance(item, str) and len(item) > 8192:
            raise ValueError("Command string exceeds limit")
        elif isinstance(item, float) and not math.isfinite(item):
            raise ValueError("Non-finite JSON number")

    visit(value, 0)
    return value


def read_command(stream):
    raw = stream.readline(COMMAND_LIMIT + 1)
    if not raw:
        return None
    if len(raw) > COMMAND_LIMIT or not raw.endswith(b"\n"):
        raise ValueError("Command exceeds 64 KiB or lacks a newline")
    return strict_json(raw.decode("utf-8"))


def embedded_module(path):
    if not hasattr(sys, '_apollo_embedded_modules'):
        return None
    from _apollo_embed import module_for_path
    return module_for_path(path)


def validate_start(command):
    required = {"version", "command", "deviceIndex", "scriptPath", "settings",
                "width", "height", "fps"}
    if set(command) != required or type(command["version"]) is not int:
        raise ValueError("Unexpected start command fields")
    if command["version"] != 1 or command["command"] != "start":
        raise ValueError("Expected Apollo CV version 1 start command")
    for key, low, high in (("deviceIndex", 0, 31), ("width", 16, MAX_WIDTH),
                           ("height", 16, MAX_HEIGHT), ("fps", 1, 240)):
        if type(command[key]) is not int or not low <= command[key] <= high:
            raise ValueError("Invalid " + key)
    path = command["scriptPath"]
    if not isinstance(path, str) or len(path) > 8192:
        raise ValueError("Invalid script path")
    script = Path(path)
    embedded = embedded_module(path) if path else None
    if path and not embedded and (not script.is_absolute() or script.suffix.lower() not in (".py", ".pyd") or not script.is_file()):
        raise ValueError("Select an existing absolute .py or .pyd script path")
    limit = 16*1024*1024 if script.suffix.lower() == '.pyd' else 1024*1024
    if path and not embedded and script.stat().st_size > limit:
        raise ValueError("Script exceeds its size limit")
    if not isinstance(command["settings"], dict):
        raise ValueError("Settings must be a JSON object")
    # Revalidate direct callers, including finite numbers and nesting bounds.
    strict_json(json.dumps(command, allow_nan=False))
    return command


def validate_settings(command):
    if (set(command) != {"version", "command", "revision", "settings"}
            or type(command["version"]) is not int or command["version"] != 1
            or command["command"] != "settings"):
        raise ValueError("Unexpected settings command fields or version")
    if type(command["revision"]) is not int or not 1 <= command["revision"] <= 2147483647:
        raise ValueError("Settings revision must be an integer in 1..2147483647")
    if not isinstance(command["settings"], dict):
        raise ValueError("Settings must be a JSON object")
    # Match startup's structure and finite-number checks for direct callers.
    strict_json(json.dumps(command, allow_nan=False))
    return command


def validate_controller(command):
    required = {"version", "command", "sequence", "receivedNs", "pressNs",
                "pressGeneration", "connected", "squareHeld"}
    if (set(command) != required or type(command["version"]) is not int
            or command["version"] != 1 or command["command"] != "controller"):
        raise ValueError("Unexpected controller command fields or version")
    for key, minimum, maximum in (("sequence", 1, MAX_COUNTER),
                                  ("pressGeneration", 0, MAX_COUNTER),
                                  ("receivedNs", 0, 9223372036854775807),
                                  ("pressNs", 0, 9223372036854775807)):
        if type(command[key]) is not int or not minimum <= command[key] <= maximum:
            raise ValueError("Invalid controller " + key)
    if type(command["connected"]) is not bool or type(command["squareHeld"]) is not bool:
        raise ValueError("Controller connected and squareHeld must be booleans")
    if not command["connected"]:
        if command["receivedNs"] or command["pressNs"] or command["squareHeld"]:
            raise ValueError("Disconnected controller must have zero timestamps and released Square")
    elif not command["receivedNs"]:
        raise ValueError("Connected controller requires a source timestamp")
    if command["pressNs"] > command["receivedNs"]:
        raise ValueError("Controller press cannot follow its input sample")
    if command["pressNs"] and not command["pressGeneration"]:
        raise ValueError("Controller press timestamp requires a generation")
    if command["squareHeld"] and (not command["pressGeneration"] or not command["pressNs"]):
        raise ValueError("Held Square requires a physical press timestamp and generation")
    if command["receivedNs"] > time.perf_counter_ns() + 1_000_000:
        raise ValueError("Controller input timestamp is in the future")
    return command


def controller_snapshot(command, controller_type, now_ns):
    if command is None:
        return controller_type()
    received_ns = command["receivedNs"]
    fresh = (command["connected"] and received_ns > 0
             and received_ns <= now_ns + 1_000_000
             and now_ns - received_ns < MAX_CONTROLLER_AGE_NS)
    return controller_type(sequence=command["sequence"], received_ns=received_ns,
                           press_ns=command["pressNs"], press_generation=command["pressGeneration"],
                           connected=command["connected"], fresh=fresh,
                           square_held=fresh and command["squareHeld"])


def controller_event(controller):
    return {"sequence": controller.sequence, "receivedNs": controller.received_ns,
            "pressNs": controller.press_ns, "pressGeneration": controller.press_generation,
            "connected": controller.connected, "fresh": controller.fresh,
            "squareHeld": controller.square_held}


def freeze(value):
    if isinstance(value, dict):
        return MappingProxyType({key: freeze(item) for key, item in value.items()})
    if isinstance(value, list):
        return tuple(freeze(item) for item in value)
    return value


def encode_event(event):
    # Only negotiated preview frames use a binary envelope. The length
    # prefix and the replaceable, single-packet writer stay the same.
    if "previewJpeg" in event:
        metadata = event.copy()
        jpeg = memoryview(metadata.pop("previewJpeg"))
        if (metadata.get("event") != "frame" or "previewJpegBase64" in metadata
                or not 1 <= jpeg.nbytes <= PREVIEW_BYTE_LIMIT):
            raise ValueError("Invalid binary preview frame")
        header = json.dumps(metadata, allow_nan=False, separators=(",", ":")).encode("utf-8")
        if len(header) > FRAME_METADATA_LIMIT:
            raise ValueError("Binary preview metadata exceeds 64 KiB")
        size = 8 + len(header) + jpeg.nbytes
        prefix = struct.pack("<I4sI", size, PREVIEW_TRANSPORT.encode("ascii"), len(header))
        return b"".join((prefix, header, jpeg))
    payload = json.dumps(event, allow_nan=False, separators=(",", ":")).encode("utf-8")
    if not 1 <= len(payload) <= EVENT_LIMIT:
        raise ValueError("Worker event exceeds 4 MiB + 64 KiB")
    return struct.pack("<I", len(payload)) + payload


class Latest:
    """One replaceable pending item. Consumers never drain old work."""

    def __init__(self):
        self._value = None
        self._available = threading.Condition()

    def put(self, value):
        with self._available:
            self._value = value
            self._available.notify()

    def take(self, timeout=0):
        with self._available:
            # Check and wait under the same lock as put so a frame published
            # between the check and sleep cannot lose its wakeup. The default
            # remains nonblocking for the event writer and error collector.
            if timeout != 0:  # None waits for a publication or shutdown sentinel.
                self._available.wait_for(lambda: self._value is not None, timeout)
            value, self._value = self._value, None
            return value


class PreviewCadence:
    """Choose current previews at the requested rate without queuing frames."""

    def __init__(self, fps=PREVIEW_FPS):
        if type(fps) is not int or not 1 <= fps <= 240:
            raise ValueError("Preview frame rate must be in 1..240")
        self._fps = fps
        self._next = None

    def ready(self, now_ns):
        # Scale the nanosecond clock instead of rounding 1/60 s to 17 ms.
        # Advancing an existing deadline absorbs ordinary capture/processing
        # jitter; scheduling from every accepted frame would discard a 16 ms
        # frame following a 17 ms frame and can nearly halve the preview rate.
        now = now_ns * self._fps
        period = 1_000_000_000
        if self._next is None:
            self._next = now
        if now < self._next:
            return False
        if now - self._next >= 2 * period:
            # Keep at most one overdue deadline for jitter. A longer stall
            # consumes only the current frame and discards missed deadlines.
            self._next = now + period
        else:
            self._next += period
        return True


class EventWriter:
    """A blocked desktop cannot grow an unbounded Python output queue."""

    def __init__(self, descriptor, *, binary_previews=False):
        self.descriptor = descriptor
        self.binary_previews = binary_previews
        self.control = queue.Queue(maxsize=8)
        self.latest = Latest()
        self.wake = threading.Event()
        self.stopping = threading.Event()
        self.failed = threading.Event()
        self.thread = threading.Thread(target=self._run, daemon=True, name="ApolloEvents")
        self.thread.start()

    def send(self, event, *, frame=False):
        encoded = encode_event(event)
        if frame:
            self.latest.put(encoded)
        else:
            self.control.put_nowait(encoded)
        self.wake.set()

    def _run(self):
        try:
            while True:
                self.wake.clear()
                # Observe close before draining. A terminal control event
                # posted during the drain must still be written on the next pass.
                stopping = self.stopping.is_set()
                try:
                    packet = self.control.get_nowait()
                except queue.Empty:
                    packet = self.latest.take()
                if packet is None:
                    if stopping:
                        return
                    self.wake.wait()
                    continue
                view = memoryview(packet)
                while view:
                    count = os.write(self.descriptor, view)
                    if count <= 0:
                        raise OSError("Apollo closed the event pipe")
                    view = view[count:]
                del view, packet
        except OSError:
            self.failed.set()

    def close(self):
        self.latest.take()
        self.stopping.set()
        self.wake.set()
        self.thread.join(timeout=0.3)


def install_api_path(explicit_path=None):
    if hasattr(sys, '_apollo_embedded_modules'):
        import apollo_cv
        return
    # Source/build/deploy layouts are explicit, not inherited PYTHONPATH.
    here = Path(__file__).resolve()
    candidates = ([Path(explicit_path)] if explicit_path else
                  [here.parents[2] / "python", here.parent / "python",
                   here.parent.parent / "python"])
    for candidate in candidates:
        if any((candidate / "apollo_cv" / name).is_file() for name in ('__init__.py','__init__.pyd')):
            sys.path.insert(0, str(candidate))
            return
    raise RuntimeError("Apollo CV Python API files are missing")


def load_script(path, settings):
    embedded = embedded_module(path)
    if embedded:
        module = importlib.import_module(embedded)
    else:
        path = Path(path).resolve(strict=True)
        # User scripts may import neighboring source modules; they are trusted code.
        sys.path.insert(0, str(path.parent))
        spec = importlib.util.spec_from_file_location(path.stem if path.suffix.lower()=='.pyd' else "apollo_user_cv", path)
        if spec is None or spec.loader is None:
            raise ValueError("Could not load selected Python script")
        module = importlib.util.module_from_spec(spec)
        sys.modules[spec.name] = module
        spec.loader.exec_module(module)
    if not callable(getattr(module, "process", None)):
        raise ValueError("Script must export process(frame, context)")
    if hasattr(module, "update_settings") and not callable(module.update_settings):
        raise ValueError("Script update_settings must be callable")
    if hasattr(module, "configure"):
        if not callable(module.configure):
            raise ValueError("Script configure must be callable")
        module.configure(settings)
    return module


def validate_frame(frame, np):
    if not isinstance(frame, np.ndarray) or frame.dtype != np.uint8:
        raise ValueError("Frame must be a NumPy uint8 array")
    if frame.ndim != 3 or frame.shape[2] != 3:
        raise ValueError("Frame must have BGR shape height x width x 3")
    height, width = frame.shape[:2]
    if not 1 <= width <= MAX_WIDTH or not 1 <= height <= MAX_HEIGHT:
        raise ValueError("Frame dimensions exceed 3840 x 2160")
    return width, height


def validate_result(result, np, result_type):
    if not isinstance(result, result_type):
        raise ValueError("process must return apollo_cv.Result")
    if result.feedback is not None:
        if type(result.feedback) is not bytes or len(result.feedback) > 255:
            raise ValueError("Feedback must be bytes of length 0..255, or None")
    if result.preview is not None:
        validate_frame(result.preview, np)
    return result


def make_preview(frame, cv2, binary=False):
    height, width = frame.shape[:2]
    scale = min(PREVIEW_WIDTH / width, PREVIEW_HEIGHT / height, 1.0)
    if scale < 1:
        frame = cv2.resize(frame, (max(1, int(width * scale)), max(1, int(height * scale))),
                           interpolation=cv2.INTER_AREA)
    okay, encoded = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, PREVIEW_JPEG_QUALITY])
    if not okay or len(encoded) > PREVIEW_BYTE_LIMIT:
        raise ValueError("Could not produce bounded preview JPEG")
    # imencode owns this buffer. Keep it alive until the writer builds the
    # packet, without copying the JPEG through a Python string.
    return memoryview(encoded) if binary else base64.b64encode(encoded).decode("ascii")


class PreviewEncoder:
    """Bounded display work, independent of feedback/inference scheduling.

    Only the newest pending image and newest encoded preview are retained.
    A plugin may reuse its own preview buffer. Only the exact read-only
    capture view, already detached from the driver, can be shared as-is.
    """
    _STOP = object()

    def __init__(self, cv2, stopped, errors, *, binary_previews=False):
        self.pending, self.completed = Latest(), Latest()
        self.cv2, self.stopped, self.errors = cv2, stopped, errors
        self.binary_previews = binary_previews
        self.thread = threading.Thread(target=self._run, daemon=True, name="ApolloPreview")
        self.thread.start()

    def submit(self, image, sequence, captured_ms, revision, *, capture=None):
        if image is not capture or image.flags.writeable:
            image = image.copy()
        self.pending.put((image, sequence, captured_ms, revision))

    def _run(self):
        try:
            while not self.stopped.is_set():
                value = self.pending.take(timeout=None)
                if value is self._STOP or self.stopped.is_set():
                    return
                self._encode(*value)
                del value  # Don't retain a full capture while Live view is hidden.
        except Exception as error:
            self.errors.put(str(error))
            self.stopped.set()

    def _encode(self, image, sequence, captured_ms, revision):
        if clock_ms()-captured_ms >= MAX_FRAME_AGE_MS:
            return
        encoded = make_preview(image, self.cv2, self.binary_previews)
        if not self.stopped.is_set() and clock_ms()-captured_ms < MAX_FRAME_AGE_MS:
            self.completed.put((encoded, sequence, captured_ms, revision))

    def take(self, revision):
        value = self.completed.take()
        if value is not None and value[3] == revision and clock_ms()-value[2] < MAX_FRAME_AGE_MS:
            return value[:3]
        return "", 0, 0

    def close(self):
        self.pending.put(self._STOP)
        self.thread.join(timeout=0.2)
        if not self.thread.is_alive():
            self.pending.take()
        self.completed.take()


class ModelKeyExchange:
    """Single in-flight, memory-only request on the existing private IPC pipes."""
    def __init__(self, writer, stopped):
        self.writer, self.stopped = writer, stopped
        self.lock = threading.Lock()
        self.event = threading.Event()
        self.sequence = 0
        self.pending = None
        self.result = None

    def request(self, metadata):
        with self.lock:
            if self.pending is not None:
                raise RuntimeError('A model authorization is already pending')
            self.sequence += 1
            self.pending = self.sequence
            self.result = None
            self.event.clear()
            request_id = self.sequence
        try:
            self.writer.send(dict(version=1, event='model_key_request', requestId=request_id, **metadata))
            deadline = time.monotonic()+40
            while not self.event.wait(0.1):
                if self.stopped.is_set(): raise RuntimeError('Model loading stopped')
                if time.monotonic() >= deadline: raise RuntimeError('Model authorization timed out; check the connection and sign in again')
            with self.lock:
                key, error = self.result
                self.result = None
            if self.stopped.is_set():
                key[:] = b'\0'*len(key)
                raise RuntimeError('Model loading stopped')
            if error: raise RuntimeError(error)
            return key
        finally:
            with self.lock:
                self.pending = None
                if self.result is not None:
                    key, _ = self.result
                    key[:] = b'\0'*len(key)
                    self.result = None

    def reply(self, command):
        if (set(command) != {'version','command','requestId','key','error'} or type(command['version']) is not int or command['version']!=1
            or type(command['requestId']) is not int or not 0<command['requestId']<=2147483647
            or not isinstance(command['key'],str) or len(command['key'])>44
            or not isinstance(command['error'],str) or len(command['error'])>300):
            raise ValueError('Invalid model authorization response')
        try: key=bytearray(base64.b64decode(command['key'],validate=True))
        except ValueError: raise ValueError('Invalid model authorization key') from None
        if (command['error'] and key) or (not command['error'] and len(key)!=32):
            key[:]=b'\0'*len(key)
            raise ValueError('Invalid model authorization result')
        with self.lock:
            if command['requestId']==self.pending and self.result is None:
                self.result=(key,command['error']); self.event.set()
            else: key[:]=b'\0'*len(key)  # Discard a late reply after cancellation.


def command_loop(stream, stopped, errors, settings_updates, controller_updates, vision_updates=None,
                 pitch_recorder=None, model_keys=None, preview_hidden=None):
    last_vision_revision = 0
    last_revision = 0
    last_controller_sequence = last_press_generation = last_controller_ns = 0
    try:
        while not stopped.is_set():
            command = read_command(stream)
            if command is None:
                stopped.set()
                return
            if command.get('command')=='model_key' and model_keys is not None:
                model_keys.reply(command)
                continue
            if command.get("command") == "preview" and preview_hidden is not None:
                if (set(command) != {"version", "command", "enabled"}
                        or type(command["version"]) is not int or command["version"] != 1
                        or type(command["enabled"]) is not bool):
                    raise ValueError("Invalid preview command")
                if command["enabled"]:
                    preview_hidden.clear()
                else:
                    preview_hidden.set()
                continue
            if command.get("command") == "pitch_capture" and pitch_recorder is not None:
                if command.get('version') != 1 or not isinstance(command.get('settings'), dict):
                    raise ValueError('Invalid pitch recorder command')
                pitch_recorder.command(command['settings'])
                continue
            if command.get("command") == "controller":
                validate_controller(command)
                if command["sequence"] <= last_controller_sequence:
                    raise ValueError("Controller sequences must strictly increase")
                if command["pressGeneration"] < last_press_generation:
                    raise ValueError("Controller press generation cannot go backwards")
                if command["receivedNs"] and command["receivedNs"] < last_controller_ns:
                    raise ValueError("Controller input timestamps cannot go backwards")
                last_controller_sequence = command["sequence"]
                last_press_generation = command["pressGeneration"]
                last_controller_ns = command["receivedNs"] or last_controller_ns
                controller_updates.put(freeze(command))
                continue
            if command.get("command") == "vision" and vision_updates is not None:
                if set(command) != {"version", "command", "revision", "scriptPath", "settings"}:
                    raise ValueError("Unexpected vision fields")
                revision = command["revision"]
                if type(revision) is not int or not last_vision_revision < revision <= 2147483647:
                    raise ValueError("Invalid vision revision")
                validate_start(dict(version=command["version"], command="start", deviceIndex=0,
                                    scriptPath=command["scriptPath"], settings=command["settings"],
                                    width=640, height=480, fps=60))
                last_vision_revision = revision
                vision_updates.put((revision, command["scriptPath"], freeze(command["settings"])))
                continue
            if command.get("command") == "settings":
                validate_settings(command)
                revision = command["revision"]
                if revision <= last_revision:
                    raise ValueError("Settings revisions must strictly increase")
                last_revision = revision
                # Deep-copy into an immutable snapshot before publishing. No
                # user callbacks run on this command-reader thread.
                settings_updates.put((revision, freeze(command["settings"])))
                continue
            if (set(command) != {"version", "command"}
                    or type(command["version"]) is not int
                    or command["version"] != 1 or command["command"] != "stop"):
                raise ValueError("Only version 1 stop, settings or controller is accepted after startup")
            stopped.set()
    except (ValueError, UnicodeError, RecursionError, OSError) as error:
        errors.put(str(error))
        stopped.set()
    finally:
        # Stop/EOF/error wins over any unapplied update. An in-progress callback
        # is cooperative; execute suppresses its acknowledgement and result.
        settings_updates.take()
        controller_updates.take()


def capture_loop(capture, pending, stopped, errors, np, pitch_recorder=None):
    sequence = 0
    try:
        while not stopped.is_set():
            okay, frame = capture.read()
            captured_ns = time.perf_counter_ns()
            captured = clock_ms()  # Driver read completion, not exposure/HDMI time.
            if not okay or frame is None:
                raise RuntimeError("Capture stopped providing video frames")
            validate_frame(frame, np)
            sequence += 1
            # Detach from the backend before publishing to another thread.
            owned = np.array(frame, order="C", copy=True)
            owned.setflags(write=False)
            if pitch_recorder is not None and pitch_recorder.requested:
                pitch_recorder.offer((sequence, captured_ns, owned))
            pending.put((sequence, captured, owned, captured_ns))
    except Exception as error:
        errors.put(str(error))
        stopped.set()
    finally:
        capture.release()


def capture_fourcc(capture, cv2):
    value = int(capture.get(cv2.CAP_PROP_FOURCC))
    return ''.join(chr((value >> (8*i)) & 255) for i in range(4)) if value > 0 else 'unknown'


def configure_capture(capture, start, cv2):
    capture.set(cv2.CAP_PROP_FRAME_WIDTH, start['width'])
    capture.set(cv2.CAP_PROP_FRAME_HEIGHT, start['height'])
    capture.set(cv2.CAP_PROP_FPS, start['fps'])
    # DSHOW may report the requested FPS even when the chosen format is slower.
    # Elgato 4K S: 1080p YUY2 tops out at 60; NV12 supports 120 over USB 3.
    # FPS changes reset the subtype in OpenCV, so request FOURCC last.
    original = capture_fourcc(capture, cv2)
    if start['fps'] > 60 and original == 'YUY2':
        accepted = capture.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*'NV12'))
        if not accepted or capture_fourcc(capture, cv2) != 'NV12':
            # Other cameras may offer high-rate YUY2 but no NV12. Restore the
            # driver's original format rather than forcing a global codec.
            restored = capture.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*original))
            if not restored or not capture.isOpened() or capture_fourcc(capture, cv2) != original:
                raise RuntimeError('Could not restore the capture format; choose a supported capture mode')
            print('Capture: NV12 unavailable; retaining '+original+'. Requested FPS is not a measured rate.')
    actual = capture_fourcc(capture, cv2)
    print(f"Capture: {actual}; requested {start['width']}x{start['height']} at {start['fps']} FPS")
    return actual


def execute(start, writer, command_stream, stopped, api_path=None):
    install_api_path(api_path)
    import numpy as np
    import cv2
    from apollo_cv import Context, ControllerState, Result

    settings = freeze(start["settings"])
    script = None
    vision_revision = 0
    pending, errors, settings_updates, controller_updates = Latest(), Latest(), Latest(), Latest()
    vision_updates = Latest()
    from apollo_cv.pitch_capture import RecorderService
    pitch_recorder = RecorderService()
    controller_command = None
    from apollo_cv.model_crypto import set_key_provider
    model_keys = ModelKeyExchange(writer, stopped)
    set_key_provider(model_keys.request)
    binary_previews = getattr(writer, "binary_previews", False)
    preview_hidden = threading.Event()
    reader = threading.Thread(target=command_loop,
                              args=(command_stream, stopped, errors, settings_updates, controller_updates,
                                    vision_updates, pitch_recorder, model_keys),
                              kwargs={"preview_hidden": preview_hidden} if binary_previews else {},
                              daemon=True,
                              name="ApolloCommands")
    reader.start()
    capture = None
    capture_thread = None
    preview_encoder = None
    try:
        script = load_script(start["scriptPath"], settings) if start["scriptPath"] else None
        if stopped.is_set():
            error = errors.take()
            if error:
                raise RuntimeError(error)
            return
        # Explicit DSHOW selection makes numeric device indices reproducible.
        capture = cv2.VideoCapture(start["deviceIndex"], cv2.CAP_DSHOW)
        if not capture.isOpened():
            raise RuntimeError("Could not open the selected DirectShow video device")
        pixel_format = configure_capture(capture, start, cv2)
        ready = {"version": 1, "event": "ready", "pythonVersion": sys.version.split()[0],
                 "opencvVersion": cv2.__version__, "deviceIndex": start["deviceIndex"],
                 "width": int(capture.get(cv2.CAP_PROP_FRAME_WIDTH)),
                 "height": int(capture.get(cv2.CAP_PROP_FRAME_HEIGHT)),
                 "fps": capture.get(cv2.CAP_PROP_FPS), "backend": capture.getBackendName(),
                 "scriptPath": start["scriptPath"], "pixelFormat": pixel_format}
        if binary_previews:
            ready["previewControl"] = True
        writer.send(ready)
        capture_thread = threading.Thread(target=capture_loop,
                                          args=(capture, pending, stopped, errors, np, pitch_recorder),
                                          daemon=True, name="ApolloCapture")
        capture_thread.start()
        preview_cadence = PreviewCadence(min(start["fps"], PREVIEW_FPS))
        preview_encoder = PreviewEncoder(cv2, stopped, errors, binary_previews=binary_previews)
        while not stopped.is_set() and not writer.failed.is_set():
            # Frame arrival wakes processing directly; a short bounded timeout
            # still observes Stop or a broken output pipe if capture stalls.
            sample = pending.take(timeout=0.1)
            if stopped.is_set() or writer.failed.is_set():
                break
            if sample is None:
                continue
            sequence, captured, source, captured_ns = sample
            if clock_ms() - captured >= MAX_FRAME_AGE_MS:
                continue
            vision_update = vision_updates.take()
            if vision_update is not None:
                vision_revision, path, settings = vision_update
                previous, script = script, None
                error_text = ""
                try:
                    if callable(getattr(previous, "close", None)):
                        previous.close()
                    if path and not stopped.is_set():
                        script = load_script(path, settings)
                except Exception as error:
                    error_text = str(error)[:1000]
                    traceback.print_exc(file=sys.stderr)
                if stopped.is_set():
                    break
                writer.send({"version": 1, "event": "vision_state", "revision": vision_revision,
                             "running": script is not None, "error": error_text})
                # Configuration may be slow. Use a newly captured frame next.
                continue
            update = settings_updates.take()
            if stopped.is_set() or writer.failed.is_set():
                break
            if update is not None:
                revision, next_settings = update
                updater = getattr(script, "update_settings", None)
                if updater is not None:
                    updater(next_settings)
                if stopped.is_set() or writer.failed.is_set():
                    break
                settings = next_settings
                writer.send({"version": 1, "event": "settings_applied", "revision": revision})
                # A slow settings callback must not send old camera data to
                # process or start a new frame after Stop.
                if stopped.is_set() or writer.failed.is_set():
                    break
                if clock_ms() - captured >= MAX_FRAME_AGE_MS:
                    continue
            # A view with a read-only owning base prevents accidental setflags(True).
            frame = source.view()
            frame.setflags(write=False)
            width, height = validate_frame(frame, np)
            controller_update = controller_updates.take()
            if controller_update is not None:
                controller_command = controller_update
            controller = controller_snapshot(controller_command, ControllerState, time.perf_counter_ns())
            preview_requested = not preview_hidden.is_set() and preview_cadence.ready(time.monotonic_ns())
            started_ns = time.perf_counter_ns()
            try:
                result = (validate_result(script.process(frame, Context(sequence, captured, settings, captured_ns, controller, preview_requested)),
                                          np, Result) if script is not None else Result(preview=frame))
            except Exception as error:
                if not vision_revision:
                    raise  # Preserve legacy direct-script startup semantics.
                traceback.print_exc(file=sys.stderr)
                previous, script = script, None
                try:
                    if callable(getattr(previous, "close", None)):
                        previous.close()
                except Exception:
                    traceback.print_exc(file=sys.stderr)
                writer.send({"version": 1, "event": "vision_state", "revision": vision_revision,
                             "running": False, "error": str(error)[:1000]})
                result = Result(preview=frame)
            processing_ms = (time.perf_counter_ns() - started_ns) / 1_000_000
            completed = clock_ms()
            if stopped.is_set():
                break
            # Slow inference cannot re-label an old frame as a fresh result.
            if completed - captured >= MAX_FRAME_AGE_MS:
                continue
            preview, preview_sequence, preview_captured = preview_encoder.take(vision_revision)
            if preview_hidden.is_set():
                preview, preview_sequence, preview_captured = "", 0, 0
                preview_requested = False
            preview_key = "previewJpeg" if binary_previews and preview else "previewJpegBase64"
            writer.send({"version": 1, "event": "frame", "sequence": sequence,
                         "visionRevision": vision_revision,
                         "capturedMs": captured, "capturedNs": captured_ns, "completedMs": completed,
                         "processingMs": processing_ms, "width": width, "height": height,
                         "controller": controller_event(controller),
                         preview_key: preview, "previewSequence": preview_sequence,
                         "previewCapturedMs": preview_captured,
                         "feedbackHex": (result.feedback or b"").hex()}, frame=True)
            # Enqueue feedback first. Compression must never delay its release.
            if result.preview is not None and preview_requested:
                if not stopped.is_set():
                    preview_encoder.submit(result.preview, sequence, captured, vision_revision, capture=frame)
        error = errors.take()
        if error:
            raise RuntimeError(error)
    finally:
        stopped.set()
        set_key_provider(None)
        pitch_recorder.close()
        if preview_encoder is not None:
            preview_encoder.close()
        if capture_thread is not None:
            capture_thread.join(timeout=0.2)
        elif capture is not None:
            capture.release()
        # The host kills the worker if a plugin's close or driver call blocks.
        if callable(getattr(script, "close", None)):
            script.close()


def main():
    if sys.platform == "win32":
        import msvcrt
        msvcrt.setmode(sys.stdout.fileno(), os.O_BINARY)
        msvcrt.setmode(sys.stdin.fileno(), os.O_BINARY)
    descriptor = os.dup(sys.stdout.fileno())
    # Also redirect native extension writes to stdout, not just Python print().
    if sys.platform == "win32":
        set_std_handle = ctypes.windll.kernel32.SetStdHandle
        set_std_handle.argtypes = [ctypes.c_ulong, ctypes.c_void_p]
        set_std_handle.restype = ctypes.c_int
        if not set_std_handle(0xFFFFFFF5, msvcrt.get_osfhandle(sys.stderr.fileno())):
            raise OSError("Could not isolate worker stdout")
    os.dup2(sys.stderr.fileno(), sys.stdout.fileno())
    sys.stdout = sys.stderr
    binary_previews = os.environ.pop("APOLLO_CV_PREVIEW_TRANSPORT", "") == PREVIEW_TRANSPORT
    writer = EventWriter(descriptor, binary_previews=binary_previews)
    stopped = threading.Event()
    exit_code = 0
    try:
        if sys.version_info < (3, 11):
            raise RuntimeError("Apollo CV requires Python 3.11 or later")
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("--api-path", help="Absolute directory containing apollo_cv")
        options = parser.parse_args()
        if options.api_path and not Path(options.api_path).is_absolute():
            raise ValueError("API path must be absolute")
        start = read_command(sys.stdin.buffer)
        if start is not None:
            execute(validate_start(start), writer, sys.stdin.buffer, stopped, options.api_path)
    except Exception as error:
        exit_code = 1
        traceback.print_exc(file=sys.stderr)
        writer.send({"version": 1, "event": "error", "message": str(error)[:1000]})
    finally:
        stopped.set()
        writer.send({"version": 1, "event": "stopped"})
        writer.close()
    return exit_code


if __name__ == "__main__":
    raise SystemExit(main())
