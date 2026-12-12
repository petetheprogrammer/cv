"""Owner reference implementation; customer decisions run in native code."""
from collections import deque
from dataclasses import dataclass
import json
import math
from pathlib import Path
import secrets
import struct
import time
import cv2
import numpy as np
from apollo_cv import ControllerState, Result
from apollo_cv.meter_detection import Observation, MeterDetector, GREEN_LOW, GREEN_HIGH, WHITE_LOW, WHITE_HIGH

@dataclass(frozen=True, slots=True)
class Decision:
    active: bool = False
    release: bool = False
    cycle: int = 0
    reason: str = "searching"
    gap_px: float | None = None
    time_to_contact_ms: float | None = None
    remaining_delay_ms: int = 0
    speed_px_per_ms: float | None = None


class ReleasePlanner:
    """One release per visible meter cycle, with a bounded timing adjustment.

    Full-bar mode forecasts contact for positive, zero and negative offsets.
    The legacy green mode waits for observed contact at nonnegative offsets.
    No advancing fill means no release.
    Missing, ambiguous, backward, or stale observations cancel a pending release.
    """

    def __init__(self, delay_ms=0, release_percent=100):
        self.delay_ms = self._validated_delay(delay_ms)
        self.release_percent = self._validated_percent(release_percent)
        self.pending_release_percent = None
        self.pending_delay_ms = None
        # A time window, not five frames, retains enough travel to arm at
        # 120 fps. Fits still favor recent motion; legacy green mode uses five.
        self.history = deque(maxlen=24)
        self.cycle = 0
        self.last_time = None
        self.last_sequence = None
        self.last_seen = None
        self.last_observation = None
        self.missing_since = None
        self.released = False
        self.armed = False
        self.contact_time = None
        self.deadline = None
        self.precontact_seen = False

    @staticmethod
    def _validated_delay(delay_ms):
        delay = float(delay_ms)
        if not math.isfinite(delay) or not -350 <= delay <= 250:
            raise ValueError("delay_ms must be a finite number from -350 to 250")
        return delay

    def update_delay(self, delay_ms):
        """Keep an acquired shot's timing stable; latest change wins next cycle."""
        delay = self._validated_delay(delay_ms)
        if self.cycle == 0 or self.missing_since is not None:
            self.delay_ms = delay
            self.pending_delay_ms = None
        else:
            self.pending_delay_ms = delay

    @staticmethod
    def _validated_percent(value):
        percent = float(value)
        if not math.isfinite(percent) or not 10 <= percent <= 100:
            raise ValueError('release_percent must be between 10 and 100')
        return percent

    def update_release_percent(self, value):
        percent = self._validated_percent(value)
        if self.cycle == 0 or self.missing_since is not None:
            self.release_percent = percent
            self.pending_release_percent = None
        else:
            self.pending_release_percent = percent

    def reset_tracking(self):
        """Cancel the old hold without resetting sender/frame identity or timing."""
        self.history.clear()
        self.released = self.armed = self.precontact_seen = False
        self.contact_time = self.deadline = self.last_observation = None
        # The next valid observation creates a fresh cycle and applies pending
        # live timing, even if a release/repress occurred between video frames.
        self.missing_since = self.last_time if self.last_time is not None else 0

    def _new_cycle(self):
        if self.pending_release_percent is not None:
            self.release_percent = self.pending_release_percent
            self.pending_release_percent = None
        if self.pending_delay_ms is not None:
            self.delay_ms = self.pending_delay_ms
            self.pending_delay_ms = None
        self.cycle = (self.cycle + 1) & 0xFFFF or 1
        self.history.clear()
        self.released = False
        self.armed = False
        self.contact_time = None
        self.deadline = None
        self.precontact_seen = False
        self.last_observation = None

    def _motion(self, now, span, full_bar):
        """Fit recent relative fill. GPU dispatch would cost more than this fit."""
        points = list(self.history)
        points = ([point for point in points if now-point[0] <= 80.001]
                  if full_bar else points[-5:])
        if len(points) < 3 or points[-1][0]-points[0][0] < 24:
            return 0.0, False, None
        times = np.array([point[0]-now for point in points], dtype=np.float64)
        gaps = np.array([point[1]*span for point in points], dtype=np.float64)
        centered = times-times.mean()
        speed = -float(np.dot(centered, gaps-gaps.mean()) / np.dot(centered, centered))
        residual = gaps-(gaps.mean()-speed*centered)
        tolerance = max(1.8, abs(gaps[0]-gaps[-1])*0.23)
        linear_error = float(np.max(np.abs(residual)))
        consistent = linear_error <= tolerance
        contact = max(0.0, gaps[-1]/speed) if speed > 0.015 else None
        # Only use acceleration when sustained curvature is visibly stronger
        # than pixel quantization and improves the fit. Uncertain curvature
        # retains the linear estimate; a credible predicted stall cancels it.
        # Integer tip/endpoints can make a quadratic fit look statistically
        # better even when linear motion already explains every sample within
        # one pixel. Extrapolating that tiny curvature can invent a future
        # stall and cancel a valid release. Require observable nonlinearity.
        if (full_bar and len(points) >= 5 and times[-1]-times[0] >= 48
                and linear_error > 1.0):
            design = np.column_stack((np.ones(len(times)), times/100, (times/100)**2))
            coefficients = np.linalg.lstsq(design, gaps, rcond=None)[0]
            quadratic_residual = gaps-design@coefficients
            velocity = -float(coefficients[1])/100
            acceleration = -2*float(coefficients[2])/10000
            curvature = abs(acceleration)*times[0]**2/2
            linear_sse = float(np.dot(residual, residual))
            quadratic_sse = float(np.dot(quadratic_residual, quadratic_residual))
            # A relative percentage alone rewards fitting quantization noise.
            # Demand at least half a source pixel of RMS improvement as well.
            improved = (quadratic_sse < linear_sse*0.45
                        and math.sqrt(linear_sse/len(points))
                        - math.sqrt(quadratic_sse/len(points)) >= 0.5)
            if (curvature >= max(2.0, abs(gaps[0]-gaps[-1])*0.08) and improved
                    and float(np.max(np.abs(quadratic_residual))) <= tolerance
                    and 0.015 <= velocity <= 4.0
                    and 0.015 <= velocity+acceleration*times[0] <= 4.0):
                discriminant = velocity*velocity+2*acceleration*max(0.0, gaps[-1])
                if discriminant <= 0:
                    return velocity, False, None
                future_velocity = math.sqrt(discriminant)
                estimate = 2*max(0.0, gaps[-1])/(velocity+future_velocity)
                if future_velocity <= 4.0 and estimate <= 250:
                    speed, consistent, contact = velocity, True, estimate
        return speed, consistent, contact

    def update(self, observation, timestamp_ms, sequence):
        now = float(timestamp_ms)
        if not math.isfinite(now):
            raise ValueError("capture timestamp must be finite")
        # Duplicate source timestamps are possible with Windows' uptime clock.
        # They do not add a velocity sample or initiate a delayed release.
        if self.last_sequence is not None and sequence <= self.last_sequence:
            return Decision(cycle=self.cycle, reason="out-of-order frame")
        self.last_sequence = sequence
        if self.last_time is not None and now < self.last_time:
            self._new_cycle()
            self.last_seen = None
            self.missing_since = now
        elif self.last_time is not None and now - self.last_time >= 75:
            # The paired receiver retires the shot when its heartbeat expires.
            # Reusing that identifier after a capture gap could never re-arm it.
            self._new_cycle()
        self.last_time = now
        if observation is None:
            if self.missing_since is None:
                self.missing_since = now
            self.history.clear()
            self.armed = False
            self.contact_time = None
            self.deadline = None
            self.precontact_seen = False
            return Decision(cycle=self.cycle, reason="meter not visible")
        if self.cycle == 0 or self.missing_since is not None:
            self._new_cycle()
        elif self.last_observation is not None:
            prior = self.last_observation
            if (observation.target_kind != prior.target_kind
                    or abs(observation.center_x - prior.center_x) > max(65, prior.width * 5)
                    or abs(observation.y - prior.y) > max(55, prior.width * 4)
                    or not 0.55 <= observation.width / prior.width <= 1.8):
                self._new_cycle()
        self.missing_since = None
        self.last_seen = now
        self.last_observation = observation
        gap = observation.gap_px
        # Full-bar observations include both independently measured endpoints.
        # Fit fractional remaining fill, then convert the slope to source px/ms.
        # Camera zoom must not turn a stationary percentage into apparent fill.
        span = 1.0
        if observation.target_kind != "green_entry":
            span = (observation.bar_bottom_y - observation.entry_y
                    if observation.bar_bottom_y is not None else 0.0)
            full_span = span
            span *= self.release_percent / 100
            gap -= full_span - span
        if not math.isfinite(span) or span <= 0:
            self.reset_tracking()
            return Decision(cycle=self.cycle, reason="bar endpoints unavailable")
        history_gap = gap / span
        if observation.target_kind != "green_entry" and self.deadline is not None and self.deadline <= now:
            self.released = True
        if self.released:
            return Decision(True, True, self.cycle, "release scheduled", gap,
                            remaining_delay_ms=0)
        if self.history and gap > self.history[-1][1] * span + max(4, observation.width * 0.35):
            had_deadline = self.deadline is not None
            self._new_cycle()
            if had_deadline:
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="fill reversed; timer cancelled")
        if not self.history or now > self.history[-1][0]:
            self.history.append((now, history_gap))
        while self.history and now - self.history[0][0] > 160:
            self.history.popleft()
        if gap >= max(3, observation.width * 0.15):
            self.precontact_seen = True
        full_bar = observation.target_kind != "green_entry"
        speed, consistent, time_to_contact = self._motion(now, span, full_bar)
        if len(self.history) >= 3 and self.history[-1][0] - self.history[0][0] >= 24:
            travel_history = list(self.history) if full_bar else list(self.history)[-5:]
            travel = (travel_history[0][1]-travel_history[-1][1])*span
            # Require real initial travel so pixel jitter on a stationary fill
            # cannot arm a shot. Once armed, small per-window movement is valid.
            if (self.precontact_seen and consistent and 0.015 <= speed <= 4.0
                    and (self.armed or travel > max(4.0, observation.width * 0.18))):
                self.armed = True
            elif self.deadline is not None and self.contact_time is None and now < self.deadline:
                # A prediction is no longer valid when the fill reverses or
                # stalls before contact. Explicit neutral cancels the GPC timer.
                self._new_cycle()
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="prediction invalidated")
        if full_bar and self.armed and self.contact_time is None and gap > 0:
            # A five/eight-frame average can still look positive after the fill
            # stops. Fresh contradictory movement must cancel a pending timer.
            recent = list(self.history)
            start = len(recent)-2
            while start > 0 and now-recent[start][0] < 24:
                start -= 1
            recent = recent[max(0, start):]
            reversed_now = (len(recent) >= 2 and
                            (recent[-1][1]-recent[-2][1])*span > max(0.8, observation.width*0.04))
            stalled_now = (len(recent) >= 2 and recent[-1][0]-recent[0][0] >= 24 and
                           (recent[0][1]-recent[-1][1])*span <= max(1.0, observation.width*0.025))
            if reversed_now or stalled_now or not consistent or not 0.015 <= speed <= 4.0:
                self._new_cycle()
                self.missing_since = now
                return Decision(cycle=self.cycle, reason="fill stalled or reversed; timer cancelled")
        if not self.armed:
            return Decision(True, False, self.cycle, "waiting for rising fill", gap)
        if gap <= 0 and self.contact_time is None:
            # A forecast can place contact between source frames; do not add
            # another frame's delay when contact is first visible afterward.
            self.contact_time = (min(now, self.deadline-self.delay_ms)
                                 if full_bar and self.deadline is not None else now)
        if full_bar:
            if self.deadline is not None and self.deadline <= now:
                # The receiver may already have executed this countdown.
                # A later estimate cannot turn that release into a new press.
                self.released = True
            elif self.contact_time is not None:
                # Once contact is seen, a positive wait is anchored there.
                self.deadline = self.contact_time+max(0.0, self.delay_ms)
            elif time_to_contact is not None and consistent:
                remaining = time_to_contact+self.delay_ms
                # Forecast for every timing sign, including zero. Future
                # observations can revise this in either direction until due.
                self.deadline = now+max(0.0, remaining) if remaining <= 80 else None
        elif self.deadline is None:
            if self.delay_ms >= 0 and self.contact_time is not None:
                self.deadline = self.contact_time + self.delay_ms
            elif self.delay_ms < 0 and speed > 0.015:
                remaining = time_to_contact + self.delay_ms
                if remaining <= 80:
                    self.deadline = now + max(0, remaining)
        if (not full_bar and self.delay_ms < 0 and self.deadline is not None and now < self.deadline
                and gap > 0 and speed > 0.015):
            # A rising fill can accelerate. Refresh its early forecast while
            # the timer is pending, but never keep postponing an accepted target.
            self.deadline = min(self.deadline, now + max(0, time_to_contact + self.delay_ms))
        if self.deadline is not None:
            remaining = max(0, math.ceil(self.deadline - now))
            self.released = remaining == 0
            return Decision(True, True, self.cycle, "release scheduled", gap,
                            time_to_contact, remaining, speed)
        return Decision(True, False, self.cycle, "tracking", gap, time_to_contact,
                        speed_px_per_ms=speed)


_detector = MeterDetector(target="bar_top")
_planner = ReleasePlanner()
last_decision = Decision()
_session_id = secrets.randbits(32) or 1
_initial_heartbeat = True
_trace = None
_press_generation = None
# OpenCV otherwise uses all logical processors on this PC. Keep the remaining
# CPU image work bounded while this script owns the worker, including preview
# conversion, and restore the worker's prior setting when the script closes.
_OPENCV_THREADS = 2
_previous_opencv_threads = None


class BoundedTrace:
    """Explicit, temporary diagnostics. Never enabled by normal script settings."""

    def __init__(self, settings):
        path = Path(settings["trace_path"])
        seconds = float(settings.get("trace_seconds", 90))
        limit = settings.get("trace_maxframes", 7200)
        if (not math.isfinite(seconds) or not 1 <= seconds <= 120
                or isinstance(limit, bool) or not isinstance(limit, int) or not 1 <= limit <= 7200):
            raise ValueError("trace_seconds must be 1..120 and trace_maxframes an integer 1..7200")
        if not path.is_absolute() or path.suffix.lower() != ".jsonl" or not path.parent.is_dir():
            raise ValueError("trace_path must be a new absolute .jsonl path in an existing directory")
        images = settings.get("trace_images", False)
        if not isinstance(images, bool):
            raise ValueError("trace_images must be true or false")
        self.shots_only = settings.get("trace_shots_only", False)
        if not isinstance(self.shots_only, bool):
            raise ValueError("trace_shots_only must be true or false")
        self.image_directory = path.with_name(path.stem + "-frames") if images else None
        if self.image_directory is not None and self.image_directory.exists():
            raise FileExistsError("Trace image directory already exists; choose a fresh trace_path")
        self.file = path.open("x", encoding="utf-8", buffering=65536)
        try:
            if self.image_directory is not None:
                self.image_directory.mkdir()
        except Exception:
            self.file.close()
            raise
        self.started_ns = time.perf_counter_ns()
        self.duration_ns = int(seconds * 1_000_000_000)
        self.frame_limit = limit
        self.frames = self.rows = self.bytes = self.images = 0
        self.last_key = None
        self.last_baseline_ns = self.last_image_ns = 0
        self.closed = False
        self._write({"event": "trace_started", "schema": 1, "started_ns": self.started_ns,
                     "seconds": seconds, "frame_limit": limit, "image_limit": 12 if images else 0,
                     "target": settings.get("target", "bar_top"),
                     "delay_ms": float(settings.get("delay_ms", 0))})
        self.file.flush()

    def _write(self, record):
        line = json.dumps(record, separators=(",", ":"), allow_nan=False) + "\n"
        self.file.write(line)
        self.bytes += len(line.encode("utf-8"))
        self.rows += 1
        if self.rows % 10 == 0:
            self.file.flush()

    def record(self, frame, context, observation, decision, feedback, detector, processing_ms,
               effective_delay_ms, pending_delay_ms):
        if self.closed:
            return
        now = time.perf_counter_ns()
        if now - self.started_ns >= self.duration_ns or self.frames >= self.frame_limit or self.bytes >= 8 * 1024 * 1024:
            self.close("limit reached")
            return
        self.frames += 1
        key = (decision.active, decision.release, decision.cycle, decision.reason,
               effective_delay_ms, pending_delay_ms)
        transition = key != self.last_key
        baseline = now - self.last_baseline_ns >= 1_000_000_000
        controller = getattr(context, "controller", ControllerState())
        shot_image = (self.shots_only and controller.fresh and controller.square_held
                      and now - self.last_image_ns >= 500_000_000)
        self.last_key = key
        if not (decision.active or transition or baseline or shot_image):
            return
        if baseline:
            self.last_baseline_ns = now
        observed = (None if observation is None else {
            "x": observation.x, "y": observation.y, "width": observation.width,
            "height": observation.height, "tip_y": observation.tip_y,
            "entry_y": observation.entry_y, "gap_px": observation.gap_px, "score": observation.score,
            "target_kind": observation.target_kind, "bar_bottom_y": observation.bar_bottom_y})
        record = {"event": "frame", "sequence": context.sequence, "captured_ms": context.captured_ms,
                  "captured_ns": getattr(context, "captured_ns", 0), "logged_ns": now,
                  "observation": observed, "detector": detector.last_debug,
                  "decision": {"active": decision.active, "release": decision.release,
                               "cycle": decision.cycle, "reason": decision.reason,
                               "gap_px": decision.gap_px, "time_to_contact_ms": decision.time_to_contact_ms,
                               "speed_px_per_ms": decision.speed_px_per_ms,
                               "remaining_delay_ms": decision.remaining_delay_ms},
                  "feedback_flags": feedback[5], "feedback_hex": feedback.hex(),
                  "effective_delay_ms": effective_delay_ms, "pending_delay_ms": pending_delay_ms,
                  "processing_before_trace_ms": processing_ms}
        record["controller"] = {"sequence": controller.sequence, "received_ns": controller.received_ns,
                                "press_ns": controller.press_ns, "press_generation": controller.press_generation,
                                "connected": controller.connected, "fresh": controller.fresh,
                                "square_held": controller.square_held}
        image_due = shot_image if self.shots_only else transition or now - self.last_image_ns >= 8_000_000_000
        if self.image_directory is not None and self.images < 12 and image_due:
            okay, encoded = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, 80])
            if okay and encoded.nbytes <= 2 * 1024 * 1024:
                filename = f"frame-{context.sequence:08d}.jpg"
                with (self.image_directory / filename).open("xb") as output:
                    output.write(memoryview(encoded))
                record["image"] = filename
                self.images += 1
                self.last_image_ns = now
        self._write(record)

    def close(self, reason="script closed"):
        if self.closed:
            return
        self.closed = True
        try:
            self._write({"event": "trace_stopped", "reason": reason, "processed_frames": self.frames,
                         "logged_rows": self.rows, "images": self.images})
        finally:
            self.file.close()


def encode_feedback(decision, session_id, sequence, ttl_ms=75):
    """APMG v1, 24 bytes, big endian; implemented by the paired GPC receiver."""
    if not 1 <= session_id <= 0xFFFFFFFF or not 1 <= sequence <= 0xFFFFFFFF:
        raise ValueError("feedback session and sequence must be nonzero uint32")
    if not 1 <= ttl_ms <= 150:
        raise ValueError("feedback TTL must be between 1 and 150 ms")
    flags = (1 if decision.active else 0) | (2 if decision.active and decision.release else 0)
    shot = decision.cycle if decision.active else 0
    delay = decision.remaining_delay_ms if decision.active and decision.release else 0
    if (decision.active and not 1 <= shot <= 0xFFFF) or not 0 <= delay <= 1000:
        raise ValueError("invalid shot identifier or remaining delay")
    packet = struct.pack(">4sBBHIIHHH", b"APMG", 1, flags, 24, session_id, sequence,
                         shot, delay, ttl_ms)
    return packet + struct.pack(">H", sum(packet) & 0xFFFF)


def configure(settings):
    global _detector, _planner, last_decision, _session_id, _initial_heartbeat, _trace, _press_generation
    global _previous_opencv_threads
    target = settings.get("target", "bar_top")
    if target not in ("bar_top", "green_entry", "green_cap"):
        raise ValueError("target must be bar_top, green_entry or green_cap")
    close()
    _previous_opencv_threads = cv2.getNumThreads()
    try:
        cv2.setNumThreads(_OPENCV_THREADS)
        _planner = ReleasePlanner(settings.get("delay_ms", 0), settings.get("release_percent", 100))
        _trace = BoundedTrace(settings) if settings.get("trace_path") else None
        _detector = MeterDetector(diagnostics=_trace is not None, target=target,
                                  backend=settings.get("meter_backend", "auto"),
                                  model_path=settings.get('meter_model',''),
                                  model_confidence=settings.get('meter_confidence',.45))
    except Exception:
        # The host cannot call close() on a script whose configure() failed.
        close()
        raise
    print(f"Green Meter: {_detector.backend_detail}; OpenCV CPU threads: {cv2.getNumThreads()}; "
          f"target {target}; predictive release with signed timing")
    last_decision = Decision()
    _session_id = secrets.randbits(32) or 1
    _initial_heartbeat = True
    _press_generation = None


def update_settings(settings):
    """Apply live timing without restarting tracking, the sender session or CV."""
    if settings.get("target", _detector.target) != _detector.target or settings.get("meter_backend", _detector.backend) != _detector.backend:
        raise ValueError("Stop vision before changing meter target or processing backend")
    if (settings.get('meter_model',_detector.model_path)!=_detector.model_path
            or settings.get('meter_confidence',_detector.model_confidence)!=_detector.model_confidence):
        raise ValueError('Stop vision before changing the meter model or model confidence')
    _planner.update_delay(settings.get("delay_ms", 0))
    _planner.update_release_percent(settings.get("release_percent", 100))


def _draw_detection(preview, observation):
    """Mark only this frame's validated meter, without altering detector input."""
    if observation is None:
        return
    height, width = preview.shape[:2]
    left = max(0, observation.x - 4)
    right = min(width - 1, observation.x + observation.width + 3)
    top = max(0, int(math.floor(observation.y)) - 4)
    bottom = min(height - 1, int(math.ceil(observation.y + observation.height)) + 3)
    target = max(0, min(height - 1, round(observation.entry_y)))
    if observation.target_kind != 'green_entry' and observation.bar_bottom_y is not None and _planner is not None:
        target = round(observation.entry_y + (observation.bar_bottom_y-observation.entry_y)*(1-_planner.release_percent/100))
    # Cyan identifies a detected meter; green marks the measured target. It
    # does not claim that the game registered a successful green release.
    cv2.rectangle(preview, (left, top), (right, bottom), (255, 255, 0), 2, cv2.LINE_AA)
    cv2.line(preview, (left, target), (right, target), (22, 255, 22), 2, cv2.LINE_AA)


def process(frame, context):
    global last_decision, _initial_heartbeat, _trace, _press_generation
    processing_started_ns = time.perf_counter_ns() if _trace is not None else 0
    captured_ns = getattr(context, "captured_ns", None)
    timestamp_ms = captured_ns / 1_000_000 if captured_ns else context.captured_ms
    controller = getattr(context, "controller", ControllerState())
    age_ns = time.perf_counter_ns() - controller.received_ns
    held = (controller.connected and controller.fresh and controller.square_held
            and controller.press_generation > 0 and controller.press_ns > 0
            and -1_000_000 <= age_ns < 75_000_000
            and captured_ns and captured_ns >= controller.press_ns)
    observation = None
    if held:
        if _press_generation != controller.press_generation:
            _detector.previous = None
            _planner.reset_tracking()
            _press_generation = controller.press_generation
        observation = _detector.detect(frame)
        last_decision = _planner.update(observation, timestamp_ms, context.sequence)
    else:
        _detector.previous = None
        _press_generation = None
        if _detector.diagnostics:
            _detector.last_debug = {"search": "idle", "green_candidates": 0,
                                    "validated_candidates": 0, "associated_candidates": 0, "caps": []}
        _planner.update(None, timestamp_ms, context.sequence)
        last_decision = Decision(cycle=_planner.cycle, reason="waiting for physical Square")
    # Keep source detail; the worker applies the shared 1080p display bound.
    preview = None
    if getattr(context, "preview_requested", True):
        if observation is None:
            preview = frame
        else:
            preview = frame.copy()
            _draw_detection(preview, observation)
    decision = Decision() if _initial_heartbeat else last_decision
    _initial_heartbeat = False
    feedback = encode_feedback(decision, _session_id, context.sequence)
    if _trace is not None:
        try:
            elapsed_ms = (time.perf_counter_ns() - processing_started_ns) / 1_000_000
            _trace.record(frame, context, observation, last_decision, feedback, _detector, elapsed_ms,
                          _planner.delay_ms, _planner.pending_delay_ms)
            if _trace.closed:
                _trace = None
                _detector.diagnostics = False
        except OSError as error:
            print(f"Meter trace stopped after a file error: {error}")
            try:
                _trace.close("file error")
            except OSError:
                pass
            _trace = None
            _detector.diagnostics = False
    return Result(preview=preview, feedback=feedback)


def close():
    global _trace, _previous_opencv_threads
    trace, _trace = _trace, None
    try:
        if trace is not None:
            try:
                trace.close()
            except OSError:
                pass
    finally:
        try:
            _detector.diagnostics = False
            _detector.close()
        finally:
            previous, _previous_opencv_threads = _previous_opencv_threads, None
            if previous is not None:
                cv2.setNumThreads(previous)
