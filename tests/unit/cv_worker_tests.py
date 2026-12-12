"""Offline worker contract tests. Fake capture below never opens a video device."""
import importlib.util
import io
import json
from pathlib import Path
import queue
import struct
import subprocess
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import weakref

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from apollo_cv import Context, ControllerState, Result

spec = importlib.util.spec_from_file_location("apollo_cv_worker_test", ROOT / "tools/cv/worker.py")
worker = importlib.util.module_from_spec(spec)
spec.loader.exec_module(worker)


class WaitingCommands:
    def __init__(self, stop):
        self.stop = stop

    def readline(self, limit):
        self.stop.wait(3)
        return b""


class QueuedCommands:
    """Live test commands, with barriers that avoid timing-dependent sleeps."""

    def __init__(self, stopped):
        self.stopped = stopped
        self.pending = queue.Queue()

    def send(self, command):
        self.pending.put((json.dumps(command) + "\n").encode("utf-8"))

    def synchronize(self):
        barrier = threading.Event()
        self.pending.put(barrier)
        return barrier.wait(1)

    def readline(self, limit):
        while not self.stopped.is_set():
            try:
                value = self.pending.get(timeout=0.05)
            except queue.Empty:
                continue
            if isinstance(value, threading.Event):
                value.set()
            else:
                return value
        return b""


class FakeCapture:
    """Deterministic test pixels; deliberately not evidence of real capture."""

    def __init__(self, stopped, count=1000):
        self.stopped = stopped
        self.limit = count
        self.sequence = 0
        self.released = False

    def isOpened(self):
        return True

    def set(self, *args):
        return True

    def get(self, prop):
        return {cv2.CAP_PROP_FRAME_WIDTH: 32, cv2.CAP_PROP_FRAME_HEIGHT: 24,
                cv2.CAP_PROP_FPS: 60}.get(prop, 0)

    def getBackendName(self):
        return "TEST_FAKE_NO_DEVICE"

    def read(self):
        self.stopped.wait(0.002)
        self.sequence += 1
        if self.sequence >= self.limit:
            self.stopped.set()
        return True, np.full((24, 32, 3), self.sequence % 255, np.uint8)

    def release(self):
        self.released = True


class CollectWriter:
    def __init__(self, stopped):
        self.failed = threading.Event()
        self.stopped = stopped
        self.events = []

    def send(self, event, frame=False):
        worker.encode_event(event)
        self.events.append(event)
        if frame:
            self.stopped.set()


class WorkerTests(unittest.TestCase):
    def test_fast_capture_requests_nv12_after_fps_reset(self):
        class FormatCapture:
            def __init__(self, supported=True):
                self.format='YUY2';self.supported=supported;self.calls=[]
            def get(self, prop):return cv2.VideoWriter_fourcc(*self.format)
            def isOpened(self):return True
            def set(self, prop, value):
                self.calls.append((prop,value))
                if prop == cv2.CAP_PROP_FPS:self.format='YUY2'
                if prop == cv2.CAP_PROP_FOURCC:
                    name=''.join(chr((value>>(8*i))&255) for i in range(4))
                    if name=='NV12' and not self.supported:
                        self.format='MJPG'  # Driver partially changed before rejection.
                        return False
                    self.format=name
                return True
        start={'width':1920,'height':1080,'fps':120}
        capture=FormatCapture()
        self.assertEqual(worker.configure_capture(capture,start,cv2),'NV12')
        self.assertEqual(capture.calls[-1],(cv2.CAP_PROP_FOURCC,cv2.VideoWriter_fourcc(*'NV12')))
        capture=FormatCapture(False)
        self.assertEqual(worker.configure_capture(capture,start,cv2),'YUY2')
        capture=FormatCapture()
        self.assertEqual(worker.configure_capture(capture,{**start,'fps':60},cv2),'YUY2')
        self.assertFalse(any(prop==cv2.CAP_PROP_FOURCC for prop,value in capture.calls))

    def setUp(self):
        self.directory = tempfile.TemporaryDirectory(prefix="apollo-cv-unit-")
        self.script = Path(self.directory.name) / "plugin.py"
        self.script.write_text("from apollo_cv import Result\ndef process(frame, context):\n    return Result()\n", encoding="utf-8")
        self.start = {"version": 1, "command": "start", "deviceIndex": 0,
                      "scriptPath": str(self.script), "settings": {},
                      "width": 32, "height": 24, "fps": 60}

    def tearDown(self):
        self.directory.cleanup()

    def controller_command(self, **overrides):
        now_ns = time.perf_counter_ns()
        command = {"version": 1, "command": "controller", "sequence": 1,
                   "receivedNs": now_ns, "pressNs": now_ns - 1_000_000,
                   "pressGeneration": 1, "connected": True, "squareHeld": True}
        command.update(overrides)
        return command

    def test_command_boundaries_and_duplicates(self):
        self.assertEqual(worker.read_command(io.BytesIO(b'{"version":1}\n')), {"version": 1})
        self.assertIsNone(worker.read_command(io.BytesIO()))
        bad = [b"{}", b"[]\n", b'{"a":1,"a":2}\n', b'{"a":NaN}\n',
               b'{"a":1e999}\n', b" " * 65536 + b"\n", b"\xff\n"]
        for raw in bad:
            with self.subTest(raw=raw[:60]), self.assertRaises((ValueError, UnicodeError)):
                worker.read_command(io.BytesIO(raw))
        nested = {"child": 0}
        for _ in range(15):
            nested = {"child": nested}
        with self.assertRaises(ValueError):
            worker.strict_json(json.dumps(nested))

    def test_start_rejects_coercions_unknown_fields_and_bad_paths(self):
        self.assertEqual(worker.validate_start(self.start), self.start)
        cases = [("version", True), ("version", 2), ("deviceIndex", -1),
                 ("deviceIndex", True), ("deviceIndex", 32), ("fps", 0),
                 ("width", 8000), ("height", 3000), ("settings", []),
                 ("scriptPath", "relative.py"), ("unexpected", 1)]
        for key, value in cases:
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                worker.validate_start({**self.start, key: value})

    def test_capture_survives_vision_start_stop_and_missing_model(self):
        self.script.write_text("from apollo_cv import Result\ndef process(frame, context):\n    return Result(preview=frame, feedback=b'ok')\n", encoding="utf-8")
        broken = Path(self.directory.name) / "missing_model.py"
        broken.write_text("raise RuntimeError('Model is missing')\n", encoding="utf-8")
        stopped = threading.Event()
        capture, commands = FakeCapture(stopped), QueuedCommands(stopped)
        writer = CollectWriter(stopped)
        stage = 0

        def change(revision, path):
            commands.send(dict(version=1, command="vision", revision=revision, scriptPath=path, settings={}))
            self.assertTrue(commands.synchronize())

        def send(event, frame=False):
            nonlocal stage
            writer.events.append(event)
            if not frame:
                return
            if stage == 0:
                self.assertEqual(event["feedbackHex"], "")
                if not event["previewJpegBase64"]:
                    return  # Compression finishes independently of first feedback.
                stage = 1
                change(1, str(self.script))
            elif stage == 1 and event["visionRevision"] == 1:
                self.assertEqual(event["feedbackHex"], b'ok'.hex())
                stage = 2
                change(2, "")
            elif stage == 2 and event["visionRevision"] == 2:
                self.assertEqual(event["feedbackHex"], "")
                stage = 3
                change(3, str(broken))
            elif stage == 3 and event["visionRevision"] == 3:
                self.assertEqual(event["feedbackHex"], "")
                stage = 4
                stopped.set()

        with patch.object(cv2, "VideoCapture", return_value=capture) as opener, \
                patch.object(writer, "send", side_effect=send):
            worker.execute(worker.validate_start({**self.start, "scriptPath": ""}), writer, commands, stopped)
        self.assertEqual(stage, 4)
        opener.assert_called_once()
        self.assertTrue(capture.released)
        states = [event for event in writer.events if event["event"] == "vision_state"]
        self.assertEqual([event["running"] for event in states], [True, False, False])
        self.assertIn("Model is missing", states[-1]["error"])

    def test_settings_are_deeply_immutable(self):
        settings = worker.freeze({"nested": [{"value": 2}]})
        context = Context(1, 2, settings)
        self.assertEqual(context.captured_ns, 0)  # Existing three-argument scripts.
        precise = Context(1, 2, settings, captured_ns=123456789)
        self.assertEqual(precise.captured_ns, 123456789)
        with self.assertRaises(TypeError):
            settings["new"] = 1
        with self.assertRaises(TypeError):
            settings["nested"][0]["value"] = 3
        with self.assertRaises(AttributeError):
            context.sequence = 5
        with self.assertRaises(AttributeError):
            precise.captured_ns = 42
        self.assertEqual(context.controller, ControllerState())
        self.assertFalse(context.controller.square_held)
        with self.assertRaises(AttributeError):
            context.controller.square_held = True

    def test_controller_commands_validate_identity_timestamps_and_types(self):
        valid = self.controller_command()
        self.assertEqual(worker.validate_controller(valid), valid)
        cases = [("version", True), ("version", 2), ("extra", 1),
                 ("sequence", True), ("sequence", 0), ("sequence", 1.5),
                 ("sequence", worker.MAX_COUNTER + 1), ("pressGeneration", -1),
                 ("pressGeneration", 0), ("pressGeneration", True),
                 ("pressGeneration", worker.MAX_COUNTER + 1),
                 ("receivedNs", 0), ("receivedNs", -1), ("receivedNs", 1.5),
                 ("receivedNs", 9223372036854775808),
                 ("receivedNs", time.perf_counter_ns() + 1_000_000_000),
                 ("pressNs", 0), ("pressNs", valid["receivedNs"] + 1),
                 ("pressNs", True), ("connected", 1), ("connected", False),
                 ("squareHeld", 1)]
        for key, value in cases:
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                worker.validate_controller({**valid, key: value})
        worker.validate_controller(self.controller_command(squareHeld=False, pressNs=0, pressGeneration=0))
        worker.validate_controller(self.controller_command(connected=False, squareHeld=False,
                                                            receivedNs=0, pressNs=0))

    def test_controller_snapshot_expires_and_preserves_source_identity(self):
        command = self.controller_command()
        received_ns = command["receivedNs"]
        for age_ns, fresh in ((0, True), (74_999_999, True), (75_000_000, False),
                              (200_000_000, False), (-1_000_000, True), (-1_000_001, False)):
            with self.subTest(age_ns=age_ns):
                value = worker.controller_snapshot(command, ControllerState, received_ns + age_ns)
                self.assertEqual(value.fresh, fresh)
                self.assertEqual(value.square_held, fresh)
                self.assertTrue(value.connected)
                self.assertEqual(value.sequence, 1)
                self.assertEqual(value.received_ns, received_ns)
                self.assertEqual(value.press_ns, command["pressNs"])
                self.assertEqual(value.press_generation, 1)
                with self.assertRaises(AttributeError):
                    value.fresh = True
        self.assertEqual(worker.controller_snapshot(None, ControllerState, received_ns), ControllerState())
        disconnected = self.controller_command(sequence=2, connected=False, squareHeld=False,
                                               receivedNs=0, pressNs=0)
        value = worker.controller_snapshot(disconnected, ControllerState, received_ns)
        self.assertFalse(value.fresh or value.square_held or value.connected)
        self.assertEqual(value.sequence, 2)

    def test_controller_future_allowance_uses_performance_clock(self):
        now = time.perf_counter_ns()
        with patch.object(worker.time, "perf_counter_ns", return_value=now):
            worker.validate_controller(self.controller_command(receivedNs=now + 1_000_000))
            with self.assertRaisesRegex(ValueError, "future"):
                worker.validate_controller(self.controller_command(receivedNs=now + 1_000_001))

    def test_controller_replay_or_regression_stops_and_discards_pending_state(self):
        first = self.controller_command(sequence=3, pressGeneration=4)
        cases = ({**first, "sequence": 3},
                 {**first, "sequence": 4, "pressGeneration": 3},
                 {**first, "sequence": 4, "receivedNs": first["receivedNs"] - 1})
        for later in cases:
            with self.subTest(later=later):
                stopped, errors, settings, controller = (threading.Event(), worker.Latest(),
                                                          worker.Latest(), worker.Latest())
                data = ((json.dumps(first) + "\n") + (json.dumps(later) + "\n")).encode()
                worker.command_loop(io.BytesIO(data), stopped, errors, settings, controller)
                self.assertTrue(stopped.is_set())
                self.assertIsNotNone(errors.take())
                self.assertIsNone(controller.take())

    def test_controller_coalescing_retains_new_press_and_never_consumes_settings(self):
        stopped, errors, settings, controller = (threading.Event(), worker.Latest(),
                                                  worker.Latest(), worker.Latest())
        commands = QueuedCommands(stopped)
        reader = threading.Thread(target=worker.command_loop,
                                  args=(commands, stopped, errors, settings, controller), daemon=True)
        reader.start()
        try:
            commands.send({"version": 1, "command": "settings", "revision": 1, "settings": {"delay_ms": -90}})
            commands.send(self.controller_command(sequence=1))
            commands.send(self.controller_command(sequence=2, squareHeld=False))
            commands.send(self.controller_command(sequence=3, pressGeneration=2))
            self.assertTrue(commands.synchronize())
            newest = controller.take()
            self.assertTrue(newest["squareHeld"])
            self.assertEqual(newest["sequence"], 3)
            self.assertEqual(newest["pressGeneration"], 2)
            with self.assertRaises(TypeError):
                newest["squareHeld"] = False
            revision, snapshot = settings.take()
            self.assertEqual((revision, snapshot["delay_ms"]), (1, -90))
            commands.send(self.controller_command(sequence=4))
            # This regresses the generation and must fail before publishing.
            self.assertTrue(stopped.wait(1))
            self.assertIn("generation", errors.take())
            self.assertIsNone(controller.take())
        finally:
            stopped.set()
            reader.join(timeout=1)
        self.assertFalse(reader.is_alive())

    def test_stop_discards_pending_controller_and_settings_together(self):
        stopped, errors, settings, controller = (threading.Event(), worker.Latest(),
                                                  worker.Latest(), worker.Latest())
        data = (json.dumps(self.controller_command()) + "\n").encode()
        data += b'{"version":1,"command":"settings","revision":1,"settings":{}}\n'
        data += b'{"version":1,"command":"stop"}\n'
        worker.command_loop(io.BytesIO(data), stopped, errors, settings, controller)
        self.assertTrue(stopped.is_set())
        self.assertIsNone(errors.take())
        self.assertIsNone(controller.take())
        self.assertIsNone(settings.take())

    def test_frame_controller_metadata_matches_context_despite_updates_during_process(self):
        stopped = threading.Event()
        capture, writer, commands = FakeCapture(stopped), CollectWriter(stopped), QueuedCommands(stopped)
        observed = []
        update_settings = unittest.mock.Mock()

        def open_capture(*args):
            commands.send(self.controller_command())
            self.assertTrue(commands.synchronize())
            return capture

        def process(frame, context):
            observed.append(context)
            if len(observed) == 1:
                commands.send(self.controller_command(sequence=2, squareHeld=False))
                commands.send(self.controller_command(sequence=3, pressGeneration=2))
                self.assertTrue(commands.synchronize())
            elif len(observed) == 2:
                commands.send(self.controller_command(sequence=4, pressGeneration=2,
                                                       connected=False, squareHeld=False,
                                                       receivedNs=0, pressNs=0))
                self.assertTrue(commands.synchronize())
            return Result()

        def send(event, frame=False):
            writer.events.append(event)
            if frame and len(observed) == 3:
                stopped.set()

        script = SimpleNamespace(process=process, update_settings=update_settings)
        with patch.object(cv2, "VideoCapture", side_effect=open_capture) as opener, \
                patch.object(worker, "load_script", return_value=script), \
                patch.object(writer, "send", side_effect=send):
            worker.execute(self.start, writer, commands, stopped)
        frames = [event for event in writer.events if event["event"] == "frame"]
        self.assertEqual(len(frames), 3)
        self.assertEqual([context.controller.press_generation for context in observed], [1, 2, 2])
        self.assertEqual([context.controller.square_held for context in observed], [True, True, False])
        self.assertEqual([context.controller.sequence for context in observed], [1, 3, 4])
        self.assertFalse(observed[-1].controller.connected)
        for event, context in zip(frames, observed):
            self.assertEqual(event["controller"], worker.controller_event(context.controller))
            self.assertEqual(event["sequence"], context.sequence)
        self.assertLess(observed[0].sequence, observed[1].sequence)
        self.assertLess(observed[1].sequence, observed[2].sequence)
        self.assertEqual([event["event"] for event in writer.events], ["ready", "frame", "frame", "frame"])
        update_settings.assert_not_called()
        opener.assert_called_once()
        self.assertTrue(capture.released)

    def test_live_settings_validation_matches_startup_structure_bounds(self):
        valid = {"version": 1, "command": "settings", "revision": 1,
                 "settings": {"delay_ms": -90, "nested": [{"enabled": True}]}}
        self.assertEqual(worker.validate_settings(valid), valid)
        cases = [("version", True), ("version", 2), ("command", "start"),
                 ("revision", True), ("revision", 0), ("revision", -1),
                 ("revision", 1.0), ("revision", 2147483648), ("settings", []),
                 ("settings", {"x": float("nan")}),
                 ("settings", {"x": "x" * 8193}),
                 ("settings", {"x": [0] * 4096}), ("extra", 1)]
        nested = 0
        for _ in range(13):
            nested = {"x": nested}
        cases.append(("settings", nested))
        for key, value in cases:
            with self.subTest(key=key, value=str(value)[:50]), self.assertRaises(ValueError):
                worker.validate_settings({**valid, key: value})
        worker.validate_settings({**valid, "revision": 2147483647})

    def test_latest_replaces_without_backlog(self):
        latest = worker.Latest()
        for number in range(1000):
            latest.put(number)
        self.assertEqual(latest.take(), 999)
        self.assertIsNone(latest.take())

    def test_latest_wait_returns_prequeued_value_without_sleeping(self):
        latest = worker.Latest()
        latest.put("already available")
        with patch.object(latest._available, "wait", side_effect=AssertionError("Unexpected wait")):
            self.assertEqual(latest.take(timeout=1), "already available")
            self.assertIsNone(latest.take())  # Default take is still nonblocking.

    def test_latest_put_wakes_waiter_and_coalesces_multiple_publications(self):
        latest = worker.Latest()
        waiting = threading.Event()
        completed = threading.Event()
        received = []
        wait = latest._available.wait

        def observed_wait(timeout=None):
            # The condition lock is still held here. A producer cannot publish
            # until wait atomically releases it, exercising the wakeup boundary.
            waiting.set()
            return wait(timeout)

        def consume():
            received.append(latest.take(timeout=2))
            completed.set()

        with patch.object(latest._available, "wait", side_effect=observed_wait):
            consumer = threading.Thread(target=consume, daemon=True)
            consumer.start()
            try:
                self.assertTrue(waiting.wait(1), "Consumer did not wait for a frame")
                # Hold the lock across publication to ensure all three frames
                # arrive before the awakened consumer can take the latest one.
                with latest._available:
                    latest.put("old")
                    latest.put("superseded")
                    latest.put("newest")
                self.assertTrue(completed.wait(1), "Published frame did not wake processing")
                self.assertEqual(received, ["newest"])
                self.assertIsNone(latest.take())
            finally:
                latest.put("test cleanup")
                consumer.join(timeout=1)
        self.assertFalse(consumer.is_alive())

    def test_latest_wait_times_out_without_a_value(self):
        latest = worker.Latest()
        # Python 3.12's Windows monotonic clock can stay unchanged after a
        # short wait. Condition.wait_for then recomputes a remaining float
        # slightly above 0.01, making this assertion depend on clock ticks.
        # Advance its clock deterministically past the deadline; retain the
        # real condition wait and every timeout assertion.
        with patch.object(threading, "_time", side_effect=[100000.0, 100000.02]), \
                patch.object(latest._available, "wait", wraps=latest._available.wait) as wait:
            self.assertIsNone(latest.take(timeout=0.01))
        self.assertGreaterEqual(wait.call_count, 1)
        self.assertTrue(all(0 < call.args[0] <= 0.01 for call in wait.call_args_list))

    def test_latest_spurious_wakeup_keeps_waiting_for_a_value(self):
        latest = worker.Latest()
        first_wait = threading.Event()
        second_wait = threading.Event()
        completed = threading.Event()
        received = []
        wait = latest._available.wait
        calls = 0

        def observed_wait(timeout=None):
            nonlocal calls
            calls += 1
            (first_wait if calls == 1 else second_wait).set()
            return wait(timeout)

        def consume():
            received.append(latest.take(timeout=2))
            completed.set()

        with patch.object(latest._available, "wait", side_effect=observed_wait):
            consumer = threading.Thread(target=consume, daemon=True)
            consumer.start()
            try:
                self.assertTrue(first_wait.wait(1))
                with latest._available:
                    latest._available.notify_all()  # No frame accompanies this notification.
                self.assertTrue(second_wait.wait(1))
                self.assertFalse(completed.is_set())
                latest.put("frame")
                self.assertTrue(completed.wait(1))
                self.assertEqual(received, ["frame"])
            finally:
                latest.put("test cleanup")
                consumer.join(timeout=1)
        self.assertFalse(consumer.is_alive())

    def test_result_validates_feedback_and_frames(self):
        pixels = np.zeros((3, 4, 3), np.uint8)
        worker.validate_result(Result(preview=pixels, feedback=bytes(255)), np, Result)
        bad = [None, {}, Result(feedback=bytes(256)), Result(feedback=bytearray(4)),
               Result(feedback="abcd"), Result(preview=np.zeros((3, 4), np.uint8)),
               Result(preview=np.zeros((3, 4, 3), np.float32)),
               Result(preview=np.zeros((0, 4, 3), np.uint8))]
        for result in bad:
            with self.subTest(result=type(result)), self.assertRaises(ValueError):
                worker.validate_result(result, np, Result)

    def test_capture_publishes_newest_readonly_frame_and_releases(self):
        stopped, pending, errors = threading.Event(), worker.Latest(), worker.Latest()
        capture = FakeCapture(stopped, count=5)
        before_ns = time.perf_counter_ns()
        worker.capture_loop(capture, pending, stopped, errors, np)
        after_ns = time.perf_counter_ns()
        sequence, captured, frame, captured_ns = pending.take()
        self.assertEqual(sequence, 5)
        self.assertGreater(captured, 0)
        self.assertLessEqual(before_ns, captured_ns)
        self.assertLessEqual(captured_ns, after_ns)
        self.assertEqual(int(frame[0, 0, 0]), 5)
        self.assertFalse(frame.flags.writeable)
        view = frame.view()
        with self.assertRaises(ValueError):
            view.setflags(write=True)
        self.assertTrue(capture.released)
        self.assertIsNone(errors.take())

    def test_precise_capture_timestamp_precedes_ownership_copy(self):
        stopped, pending, errors = threading.Event(), worker.Latest(), worker.Latest()
        capture = FakeCapture(stopped, count=1)
        copy_started = []
        array = np.array

        def observe_copy(frame, **kwargs):
            copy_started.append(time.perf_counter_ns())
            return array(frame, **kwargs)

        with patch.object(np, "array", side_effect=observe_copy):
            worker.capture_loop(capture, pending, stopped, errors, np)
        sample = pending.take()
        self.assertLessEqual(sample[3], copy_started[0])
        self.assertIsNone(errors.take())

    def test_padded_capture_is_detached_and_contiguous(self):
        stopped, pending, errors = threading.Event(), worker.Latest(), worker.Latest()
        capture = FakeCapture(stopped)
        storage = np.full((24, 40, 3), 17, np.uint8)

        def read():
            stopped.set()
            return True, storage[:, :32]

        with patch.object(capture, "read", side_effect=read):
            worker.capture_loop(capture, pending, stopped, errors, np)
        frame = pending.take()[2]
        storage.fill(0)
        self.assertTrue(frame.flags.c_contiguous and frame.flags.owndata)
        self.assertFalse(frame.flags.writeable)
        self.assertTrue(np.all(frame == 17))
        self.assertIsNone(errors.take())

    @unittest.skipUnless(sys.platform == "win32", "Windows QPC contract")
    def test_perf_counter_nanoseconds_share_native_qpc_epoch(self):
        import ctypes
        frequency, before, after = (ctypes.c_longlong() for _ in range(3))
        kernel = ctypes.windll.kernel32
        self.assertTrue(kernel.QueryPerformanceFrequency(ctypes.byref(frequency)))
        self.assertTrue(kernel.QueryPerformanceCounter(ctypes.byref(before)))
        captured_ns = time.perf_counter_ns()
        self.assertTrue(kernel.QueryPerformanceCounter(ctypes.byref(after)))
        self.assertLessEqual(before.value * 1_000_000_000 // frequency.value, captured_ns)
        self.assertLessEqual(captured_ns, after.value * 1_000_000_000 // frequency.value)

    def test_capture_failure_stops_and_reports(self):
        stopped, pending, errors = threading.Event(), worker.Latest(), worker.Latest()
        capture = FakeCapture(stopped)
        with patch.object(capture, "read", return_value=(False, None)):
            worker.capture_loop(capture, pending, stopped, errors, np)
        self.assertTrue(stopped.is_set())
        self.assertIn("stopped providing", errors.take())
        self.assertTrue(capture.released)
        self.assertIsNone(pending.take())

    def test_preview_is_bounded_and_decodable(self):
        import base64
        for source, expected in (((1080, 1920), (1080, 1920)),
                                 ((2160, 3840), (1080, 1920)),
                                 ((1000, 500), (1000, 500)),
                                 ((2160, 1080), (1080, 540)),
                                 ((360, 640), (360, 640))):
            with self.subTest(source=source):
                pixels = np.zeros((*source, 3), np.uint8)
                encoded = worker.make_preview(pixels, cv2)
                image = cv2.imdecode(np.frombuffer(base64.b64decode(encoded), np.uint8), cv2.IMREAD_COLOR)
                self.assertEqual(image.shape, (*expected, 3))
        # Busy imagery must fit both the JPEG and framed-event bounds without
        # reducing 1080p resolution or exceeding the old 512 KiB transport.
        pixels = np.random.default_rng(123).integers(0, 256, (1080, 1920, 3), dtype=np.uint8)
        encoded = worker.make_preview(pixels, cv2)
        self.assertGreater(len(encoded), 512 * 1024)
        self.assertLessEqual(len(base64.b64decode(encoded)), worker.PREVIEW_BYTE_LIMIT)
        packet = worker.encode_event({'version': 1, 'event': 'frame', 'previewJpegBase64': encoded})
        self.assertLessEqual(len(packet), worker.EVENT_LIMIT + 4)

    def test_preview_cadence_keeps_sixty_fps_through_capture_jitter(self):
        # Model both coarse 16/17 ms capture delivery and high-resolution
        # processing completion jitter at 59.94/60 Hz. These are offline clocks.
        base = 10_000_000_000
        stamps_ms = [base + (index * 1000 // 60) * 1_000_000
                     for index in range(1200)]
        jitter = (0, -3_000_000, 3_000_000, -900_000, 700_000)
        stamps_60 = [base + index * 1_000_000_000 // 60 + jitter[index % len(jitter)]
                     for index in range(1200)]
        stamps_5994 = [base + index * 1_000_000_000_000 // 59940 + jitter[index % len(jitter)]
                       for index in range(1200)]
        for label, stamps in (("16/17 ms", stamps_ms), ("60 Hz", stamps_60),
                              ("59.94 Hz", stamps_5994)):
            with self.subTest(clock=label):
                cadence = worker.PreviewCadence()
                count = sum(cadence.ready(stamp) for stamp in stamps)
                self.assertGreaterEqual(count, 1198)

    def test_preview_cadence_caps_faster_sources_without_sleeping(self):
        for target_hz in (15, 30, 60, 120):
            for source_hz in (120, 240, 1000):
                with self.subTest(target_hz=target_hz, source_hz=source_hz):
                    cadence = worker.PreviewCadence(target_hz)
                    count = sum(cadence.ready(index * 1_000_000_000 // source_hz)
                                for index in range(source_hz * 10))
                    self.assertGreaterEqual(count, target_hz * 10 - 1)
                    self.assertLessEqual(count, target_hz * 10 + 1)

    def test_preview_cadence_discards_stall_deadlines_without_catchup(self):
        cadence = worker.PreviewCadence()
        self.assertTrue(cadence.ready(0))
        self.assertFalse(cadence.ready(0))
        self.assertTrue(cadence.ready(17_000_000))
        stalled_at = 2_000_000_000
        self.assertTrue(cadence.ready(stalled_at))
        # No accumulated quota can release a burst after a two-second stall.
        for offset_ms in range(17):
            self.assertFalse(cadence.ready(stalled_at + offset_ms * 1_000_000))
        self.assertTrue(cadence.ready(stalled_at + 17_000_000))
        self.assertFalse(cadence.ready(stalled_at + 17_000_000))

    def test_script_contract_and_exception(self):
        self.script.write_text("x=1\n", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "process"):
            worker.load_script(self.script, worker.freeze({}))
        self.script.write_text("raise RuntimeError('test import failure')\n", encoding="utf-8")
        with self.assertRaisesRegex(RuntimeError, "test import failure"):
            worker.load_script(self.script, worker.freeze({}))
        self.script.write_text("def process(frame, context): pass\nupdate_settings = 1\n",
                               encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "update_settings must be callable"):
            worker.load_script(self.script, worker.freeze({}))

    def test_worker_pipeline_with_explicit_fake_capture(self):
        self.script.write_text("from apollo_cv import Result\ndef process(frame, context):\n"
                               "    assert not frame.flags.writeable\n"
                               "    assert context.captured_ns > 0\n"
                               "    return Result(preview=frame, feedback=b'\\x01\\xff')\n", encoding="utf-8")
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        with patch.object(cv2, "VideoCapture", return_value=capture) as opener:
            worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        opener.assert_called_once_with(0, cv2.CAP_DSHOW)
        self.assertEqual([event["event"] for event in writer.events], ["ready", "frame"])
        frame = writer.events[1]
        self.assertEqual(frame["feedbackHex"], "01ff")
        self.assertEqual(frame["previewJpegBase64"], "")
        self.assertEqual(frame["previewSequence"], 0)
        self.assertGreaterEqual(frame["completedMs"], frame["capturedMs"])
        self.assertGreater(frame["capturedNs"], 0)
        self.assertLessEqual(frame["capturedNs"], time.perf_counter_ns())
        self.assertTrue(capture.released)

    def test_slow_preview_cannot_block_feedback(self):
        stopped, encoding, release = threading.Event(), threading.Event(), threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        feedback_during_encoding=[]
        def compress(*args):
            encoding.set()
            release.wait(1)
            return 'test-only-preview'
        def send(event, frame=False):
            if frame and encoding.is_set():
                feedback_during_encoding.append(event)
                if len(feedback_during_encoding) == 4:
                    stopped.set()
                    release.set()
        script=SimpleNamespace(process=lambda f,c: Result(preview=f,feedback=b'fresh'))
        with patch.object(cv2,'VideoCapture',return_value=capture), \
             patch.object(worker,'load_script',return_value=script), \
             patch.object(worker,'make_preview',side_effect=compress), \
             patch.object(writer,'send',side_effect=send):
            worker.execute(self.start,writer,WaitingCommands(stopped),stopped)
        self.assertEqual(len(feedback_during_encoding),4)
        self.assertTrue(all(e['feedbackHex']==b'fresh'.hex() for e in feedback_during_encoding))
        self.assertEqual(len({e['sequence'] for e in feedback_during_encoding}),4)

    def test_hidden_preview_skips_encoding_and_preserves_script_feedback(self):
        stopped = threading.Event()
        capture, writer, commands = FakeCapture(stopped), CollectWriter(stopped), QueuedCommands(stopped)
        writer.binary_previews = True
        requests = []

        def visible(enabled):
            commands.send(dict(version=1, command="preview", enabled=enabled))
            self.assertTrue(commands.synchronize())

        def process(frame, context):
            requests.append(context.preview_requested)
            return Result(preview=frame, feedback=b"ok")  # Even plugins ignoring the hint avoid JPEG work.

        def send(event, frame=False):
            if event["event"] == "ready":
                self.assertTrue(event["previewControl"])
                visible(False)
                return
            self.assertTrue(frame)
            self.assertEqual(event["feedbackHex"], "6f6b")
            if len(requests) <= 10:
                self.assertEqual(event["previewSequence"], 0)
                self.assertEqual(event["previewJpegBase64"], "")
                self.assertFalse(requests[-1])
                encoder.assert_not_called()
                if len(requests) == 10:
                    visible(True)
            elif "previewJpeg" in event:
                stopped.set()

        with patch.object(cv2, "VideoCapture", return_value=capture) as opener, \
             patch.object(worker, "load_script", return_value=SimpleNamespace(process=process)), \
             patch.object(worker, "make_preview", wraps=worker.make_preview) as encoder, \
             patch.object(writer, "send", side_effect=send):
            worker.execute(self.start, writer, commands, stopped)
        opener.assert_called_once()
        self.assertTrue(requests[10])
        self.assertLess(capture.sequence, capture.limit)
        encoder.assert_called()

    def test_preview_command_is_typed_and_bounded(self):
        for changes in ({"enabled": 1}, {"version": True}, {"version": 2}, {"extra": False}):
            event = {"version": 1, "command": "preview", "enabled": False, **changes}
            stopped, hidden, errors = threading.Event(), threading.Event(), worker.Latest()
            worker.command_loop(io.BytesIO((json.dumps(event) + "\n").encode()), stopped, errors,
                                worker.Latest(), worker.Latest(), preview_hidden=hidden)
            self.assertIn("Invalid preview command", errors.take())
            self.assertFalse(hidden.is_set())

    def test_preview_encoder_owns_pixels_and_drops_superseded_pending_images(self):
        stopped, entered, release, finished= (threading.Event() for _ in range(4))
        errors=worker.Latest()
        seen=[]
        def compress(image, cv, binary):
            self.assertFalse(binary)
            entered.set()
            release.wait(1)
            seen.append(int(image[0,0,0]))
            if len(seen)==2: finished.set()
            return str(seen[-1])
        with patch.object(worker,'make_preview',side_effect=compress):
            encoder=worker.PreviewEncoder(cv2,stopped,errors)
            try:
                image=np.full((24,32,3),10,np.uint8)
                captured=worker.clock_ms()
                encoder.submit(image,1,captured,3)
                self.assertTrue(entered.wait(1))
                image.fill(20);encoder.submit(image,2,captured,3)
                image.fill(30);encoder.submit(image,3,captured,3)
                image.fill(40)
                release.set()
                self.assertTrue(finished.wait(1))
                # Completion publication follows the callback return.
                value=encoder.completed.take(timeout=1)
                if value[1]!=3: value=encoder.completed.take(timeout=1)
                self.assertEqual(value,('30',3,captured,3))
                self.assertEqual(seen,[10,30])
                encoder.completed.put(value)
                self.assertEqual(encoder.take(4),('',0,0))
                encoder.completed.put(('old',3,captured-300,4))
                self.assertEqual(encoder.take(4),('',0,0))
                self.assertIsNone(errors.take())
            finally:
                stopped.set();release.set();encoder.close()

    def test_encoder_releases_the_last_capture_before_waiting_and_close_wakes_it(self):
        stopped, errors, released = threading.Event(), worker.Latest(), threading.Event()
        encoder = worker.PreviewEncoder(cv2, stopped, errors, binary_previews=True)
        try:
            capture = np.zeros((24, 32, 3), np.uint8)
            capture.setflags(write=False)
            reference = weakref.ref(capture, lambda _: released.set())
            encoder.submit(capture, 1, worker.clock_ms(), 1, capture=capture)
            del capture
            self.assertIsNotNone(encoder.completed.take(timeout=2))
            self.assertTrue(released.wait(1))
            self.assertIsNone(reference())
            self.assertTrue(encoder.thread.is_alive())
        finally:
            encoder.close()
        self.assertFalse(encoder.thread.is_alive())
        self.assertIsNone(errors.take())

    def test_writer_drains_control_events_before_closing_while_idle(self):
        with tempfile.TemporaryFile() as sink:
            writer = worker.EventWriter(sink.fileno())
            events = [{"version": 1, "event": name} for name in ("ready", "error", "stopped")]
            try:
                for event in events:
                    writer.send(event)
            finally:
                writer.close()
            self.assertFalse(writer.thread.is_alive())
            self.assertFalse(writer.failed.is_set())
            sink.seek(0)
            self.assertEqual(sink.read(), b"".join(worker.encode_event(e) for e in events))

    def test_preview_error_stops_worker(self):
        stopped=threading.Event();errors=worker.Latest()
        with patch.object(worker,'make_preview',side_effect=ValueError('bad preview')):
            encoder=worker.PreviewEncoder(cv2,stopped,errors)
            try:
                encoder.submit(np.zeros((24,32,3),np.uint8),1,worker.clock_ms(),0)
                self.assertTrue(stopped.wait(1))
                self.assertEqual(errors.take(),'bad preview')
            finally:
                stopped.set();encoder.close()

    def test_only_original_immutable_capture_is_shared_for_preview(self):
        stopped, errors = threading.Event(), worker.Latest()
        owner = np.zeros((24, 32, 3), np.uint8)
        owner.setflags(write=False)
        capture = owner.view()
        plugin = np.zeros_like(owner)
        plugin.setflags(write=False)
        seen = queue.Queue()

        def compress(image, cv, binary):
            seen.put(image)
            return "test"

        with patch.object(worker, "make_preview", side_effect=compress):
            encoder = worker.PreviewEncoder(cv2, stopped, errors)
            try:
                for image in (capture, plugin, capture[:, ::-1]):
                    encoder.submit(image, 1, worker.clock_ms(), 0, capture=capture)
                    delivered = seen.get(timeout=1)
                    self.assertEqual(np.shares_memory(delivered, image), image is capture)
                    np.testing.assert_array_equal(delivered, image)
            finally:
                stopped.set()
                encoder.close()
        self.assertIsNone(errors.take())

    def test_precise_context_and_frame_event_keep_identical_source_timestamp(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        observed = []

        def observe(frame, context):
            observed.append(context.captured_ns)
            return Result(feedback=context.captured_ns.to_bytes(8, "big"))

        with patch.object(cv2, "VideoCapture", return_value=capture), \
                patch.object(worker, "load_script", return_value=SimpleNamespace(process=observe)):
            worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        event = writer.events[1]
        self.assertEqual(observed, [event["capturedNs"]])
        self.assertEqual(int(event["feedbackHex"], 16), event["capturedNs"])
        self.assertGreater(event["capturedNs"], 0)

    def test_stop_while_waiting_does_not_process_a_late_capture(self):
        stopped = threading.Event()
        waiting = threading.Event()
        pending, errors = worker.Latest(), worker.Latest()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        wait = pending._available.wait

        def observed_wait(timeout=None):
            waiting.set()
            return wait(timeout)

        def late_capture():
            stopped.wait(2)
            return True, np.zeros((24, 32, 3), np.uint8)

        def stop_when_processing_waits():
            waiting.wait(1)
            stopped.set()

        stopper = threading.Thread(target=stop_when_processing_waits, daemon=True)
        stopper.start()
        try:
            with patch.object(worker, "Latest", side_effect=[pending, errors, worker.Latest(), worker.Latest(), worker.Latest(), worker.Latest(), worker.Latest()]), \
                    patch.object(pending._available, "wait", side_effect=observed_wait), \
                    patch.object(cv2, "VideoCapture", return_value=capture), \
                    patch.object(capture, "read", side_effect=late_capture), \
                    patch.object(worker, "load_script") as load:
                load.return_value = SimpleNamespace(process=unittest.mock.Mock(return_value=Result()))
                worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
                load.return_value.process.assert_not_called()
        finally:
            stopped.set()
            stopper.join(timeout=1)
        self.assertTrue(waiting.is_set(), "Stop must occur while processing awaits capture")
        self.assertEqual([event["event"] for event in writer.events], ["ready"])
        self.assertTrue(capture.released)
        self.assertFalse(stopper.is_alive())

    def test_mutating_script_fails_and_capture_is_released(self):
        self.script.write_text("def process(frame, context):\n    frame[0,0,0]=2\n", encoding="utf-8")
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        with patch.object(cv2, "VideoCapture", return_value=capture):
            with self.assertRaises(ValueError):
                worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        self.assertTrue(stopped.is_set())
        self.assertTrue(capture.released)
        self.assertEqual([event["event"] for event in writer.events], ["ready"])

    def test_slow_processing_drops_expired_results_while_capture_continues(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)

        def slow_process(frame, context):
            time.sleep(0.27)  # Deliberately exceed the documented 250 ms budget.
            return Result(feedback=b"old")

        deadline = threading.Timer(0.4, stopped.set)
        deadline.start()
        try:
            with patch.object(cv2, "VideoCapture", return_value=capture), \
                    patch.object(worker, "load_script", return_value=SimpleNamespace(process=slow_process)):
                worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        finally:
            stopped.set()
            deadline.cancel()
        self.assertGreater(capture.sequence, 10)
        self.assertEqual([event["event"] for event in writer.events], ["ready"])
        self.assertTrue(capture.released)

    def test_framing_and_event_limits(self):
        event = {"version": 1, "event": "stopped"}
        encoded = worker.encode_event(event)
        self.assertEqual(struct.unpack("<I", encoded[:4])[0], len(encoded) - 4)
        self.assertEqual(json.loads(encoded[4:]), event)
        with self.assertRaises(ValueError):
            worker.encode_event({"data": "x" * worker.EVENT_LIMIT})
        with self.assertRaises(ValueError):
            worker.encode_event({"value": float("nan")})

    def test_binary_preview_bytes_and_metadata_match_the_legacy_frame(self):
        import base64
        pixels = np.random.default_rng(42).integers(0, 256, (360, 640, 3), dtype=np.uint8)
        legacy = worker.make_preview(pixels, cv2)
        raw = worker.make_preview(pixels, cv2, True)
        fields = dict(version=1, event="frame", sequence=45, capturedMs=600,
                      capturedNs=9007199254740993, previewSequence=44,
                      previewCapturedMs=583, feedbackHex="aabb")
        event = dict(fields, previewJpeg=raw)
        packet = worker.encode_event(event)
        length, magic, header = struct.unpack_from("<I4sI", packet)
        self.assertEqual((length, magic), (len(packet) - 4, b"APJ1"))
        self.assertEqual(json.loads(packet[12:12+header]), fields)
        self.assertEqual(packet[12+header:], base64.b64decode(legacy))
        self.assertIs(event["previewJpeg"], raw)
        self.assertLess(len(packet), len(worker.encode_event(dict(fields, previewJpegBase64=legacy))))
        for bad in (dict(previewJpeg=b""), dict(previewJpeg=b"x" * (worker.PREVIEW_BYTE_LIMIT + 1)),
                    dict(event="ready"), dict(previewJpegBase64=""), dict(extra="x" * 65536),
                    dict(processingMs=float("nan"))):
            with self.subTest(field=next(iter(bad))), self.assertRaises(ValueError):
                worker.encode_event({**event, **bad})

    def test_negotiated_capture_sends_binary_previews_and_json_feedback(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        writer.binary_previews = True
        packets = []

        def send(event, *, frame=False):
            packets.append(worker.encode_event(event))
            if "previewJpeg" in event:
                stopped.set()

        with patch.object(cv2, "VideoCapture", return_value=capture), patch.object(writer, "send", side_effect=send):
            worker.execute({**self.start, "scriptPath": ""}, writer, WaitingCommands(stopped), stopped)
        self.assertEqual(json.loads(packets[0][4:])["event"], "ready")
        self.assertEqual(json.loads(packets[1][4:])["previewJpegBase64"], "")
        length, magic, size = struct.unpack_from("<I4sI", packets[-1])
        self.assertEqual((length, magic), (len(packets[-1]) - 4, b"APJ1"))
        fields = json.loads(packets[-1][12:12+size])
        self.assertLess(fields["previewSequence"], fields["sequence"])
        self.assertLessEqual(fields["previewCapturedMs"], fields["capturedMs"])
        image = cv2.imdecode(np.frombuffer(packets[-1], np.uint8, offset=12+size), cv2.IMREAD_COLOR)
        self.assertEqual(image.shape, (24, 32, 3))
        self.assertTrue(capture.released)

    def test_stop_commands_and_parent_eof(self):
        for data in (b'{"version":1,"command":"stop"}\n', b""):
            stopped, errors = threading.Event(), worker.Latest()
            worker.command_loop(io.BytesIO(data), stopped, errors, worker.Latest(), worker.Latest())
            self.assertTrue(stopped.is_set())
            self.assertIsNone(errors.take())
        stopped, errors = threading.Event(), worker.Latest()
        worker.command_loop(io.BytesIO(b'{"version":1,"command":"start"}\n'), stopped, errors,
                            worker.Latest(), worker.Latest())
        self.assertTrue(stopped.is_set())
        self.assertIn("Only version 1 stop", errors.take())

    def test_live_commands_coalesce_and_reject_replay_before_plugin_execution(self):
        stopped, errors, updates = threading.Event(), worker.Latest(), worker.Latest()
        commands = QueuedCommands(stopped)
        reader = threading.Thread(target=worker.command_loop,
                                  args=(commands, stopped, errors, updates, worker.Latest()), daemon=True)
        reader.start()
        try:
            for revision in (2, 4, 7):
                commands.send({"version": 1, "command": "settings", "revision": revision,
                               "settings": {"nested": [{"value": revision}]}})
            self.assertTrue(commands.synchronize())
            revision, settings = updates.take()
            self.assertEqual(revision, 7)
            self.assertEqual(settings["nested"][0]["value"], 7)
            with self.assertRaises(TypeError):
                settings["nested"][0]["value"] = 8
            self.assertIsNone(updates.take())
            commands.send({"version": 1, "command": "settings", "revision": 6, "settings": {}})
            self.assertTrue(stopped.wait(1))
            self.assertIn("strictly increase", errors.take())
            self.assertIsNone(updates.take())
        finally:
            stopped.set()
            reader.join(timeout=1)
        self.assertFalse(reader.is_alive())

    def test_stop_discards_all_queued_live_settings(self):
        stopped, errors, updates = threading.Event(), worker.Latest(), worker.Latest()
        data = b'{"version":1,"command":"settings","revision":1,"settings":{"delay_ms":-90}}\n'
        data += b'{"version":1,"command":"stop"}\n'
        worker.command_loop(io.BytesIO(data), stopped, errors, updates, worker.Latest())
        self.assertTrue(stopped.is_set())
        self.assertIsNone(errors.take())
        self.assertIsNone(updates.take())

    def test_live_settings_apply_between_frames_without_reconfigure_or_capture_restart(self):
        self.script.write_text(
            "import threading\nfrom apollo_cv import Result\n"
            "configured=[]\nupdates=[]\ncontexts=[]\n"
            "def configure(settings):\n    configured.append(settings)\n"
            "def update_settings(settings):\n    updates.append((settings,threading.get_ident()))\n"
            "def process(frame,context):\n    contexts.append((context,threading.get_ident()))\n"
            "    return Result()\n", encoding="utf-8")
        initial = {"nested": [{"value": 1}], "delay_ms": 20}
        stopped = threading.Event()
        capture, commands = FakeCapture(stopped), QueuedCommands(stopped)
        writer = CollectWriter(stopped)

        def send(event, frame=False):
            writer.events.append(event)
            if not frame:
                return
            frames = sum(item["event"] == "frame" for item in writer.events)
            if frames == 1:
                for revision, delay in ((1, -40), (2, -90)):
                    commands.send({"version": 1, "command": "settings", "revision": revision,
                                   "settings": {"nested": [{"value": 2}], "delay_ms": delay}})
                self.assertTrue(commands.synchronize())
            else:
                stopped.set()

        with patch.object(cv2, "VideoCapture", return_value=capture) as opener, \
                patch.object(writer, "send", side_effect=send):
            worker.execute({**self.start, "settings": initial}, writer, commands, stopped)
        script = sys.modules["apollo_user_cv"]
        self.assertEqual(len(script.configured), 1)
        self.assertEqual(len(script.updates), 1)
        self.assertEqual(len(script.contexts), 2)
        old, new = (entry[0] for entry in script.contexts)
        self.assertEqual(old.settings["delay_ms"], 20)
        self.assertEqual(new.settings["delay_ms"], -90)
        self.assertEqual(old.settings["nested"][0]["value"], 1)
        self.assertIs(new.settings, script.updates[0][0])
        self.assertNotEqual(id(old.settings), id(new.settings))
        with self.assertRaises(TypeError):
            new.settings["nested"][0]["value"] = 3
        self.assertEqual(script.updates[0][1], script.contexts[0][1])
        self.assertEqual(script.updates[0][1], threading.get_ident())
        self.assertGreater(new.sequence, old.sequence)
        self.assertGreater(new.captured_ns, old.captured_ns)
        self.assertEqual([event["event"] for event in writer.events],
                         ["ready", "frame", "settings_applied", "frame"])
        self.assertEqual(writer.events[2], {"version": 1, "event": "settings_applied", "revision": 2})
        opener.assert_called_once()
        self.assertTrue(capture.released)

    def test_live_settings_without_optional_callback_updates_context(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        seen = []
        queued = threading.Event()

        def commands(stream, stop, errors, updates, controller_updates, vision_updates=None, pitch_recorder=None, model_keys=None):
            updates.put((1, worker.freeze({"delay_ms": -90})))
            queued.set()

        def open_capture(*args):
            self.assertTrue(queued.wait(1))
            return capture

        def process(frame, context):
            seen.append(context.settings)
            return Result()

        with patch.object(cv2, "VideoCapture", side_effect=open_capture), \
                patch.object(worker, "command_loop", side_effect=commands), \
                patch.object(worker, "load_script", return_value=SimpleNamespace(process=process)):
            worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        self.assertEqual([settings["delay_ms"] for settings in seen], [-90])
        self.assertEqual([event["event"] for event in writer.events],
                         ["ready", "settings_applied", "frame"])

    def test_stop_during_settings_callback_suppresses_ack_and_next_frame(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        process, close = unittest.mock.Mock(return_value=Result()), unittest.mock.Mock()
        queued = threading.Event()

        def commands(stream, stop, errors, updates, controller_updates, vision_updates=None, pitch_recorder=None, model_keys=None):
            updates.put((1, worker.freeze({"delay_ms": -90})))
            queued.set()

        def open_capture(*args):
            self.assertTrue(queued.wait(1))
            return capture

        def update(settings):
            stopped.set()  # Represents Stop arriving while this callback runs.

        script = SimpleNamespace(process=process, close=close, update_settings=update)
        with patch.object(cv2, "VideoCapture", side_effect=open_capture), \
                patch.object(worker, "command_loop", side_effect=commands), \
                patch.object(worker, "load_script", return_value=script):
            worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        process.assert_not_called()
        close.assert_called_once()
        self.assertEqual([event["event"] for event in writer.events], ["ready"])
        self.assertTrue(capture.released)

    def test_failed_settings_callback_closes_session_without_ack(self):
        stopped = threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        process, close = unittest.mock.Mock(return_value=Result()), unittest.mock.Mock()
        queued = threading.Event()

        def commands(stream, stop, errors, updates, controller_updates, vision_updates=None, pitch_recorder=None, model_keys=None):
            updates.put((1, worker.freeze({"delay_ms": -90})))
            queued.set()

        def open_capture(*args):
            self.assertTrue(queued.wait(1))
            return capture

        script = SimpleNamespace(process=process, close=close,
                                 update_settings=unittest.mock.Mock(side_effect=ValueError("bad timing")))
        with patch.object(cv2, "VideoCapture", side_effect=open_capture), \
                patch.object(worker, "command_loop", side_effect=commands), \
                patch.object(worker, "load_script", return_value=script):
            with self.assertRaisesRegex(ValueError, "bad timing"):
                worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        process.assert_not_called()
        close.assert_called_once()
        self.assertTrue(stopped.is_set())
        self.assertEqual([event["event"] for event in writer.events], ["ready"])
        self.assertTrue(capture.released)

    def test_slow_settings_update_discards_aged_frame_before_processing(self):
        stopped, queued = threading.Event(), threading.Event()
        capture, writer = FakeCapture(stopped), CollectWriter(stopped)
        now_ms = 1000
        seen = []

        def commands(stream, stop, errors, updates, controller_updates, vision_updates=None, pitch_recorder=None, model_keys=None):
            updates.put((1, worker.freeze({"delay_ms": -90})))
            queued.set()

        def open_capture(*args):
            self.assertTrue(queued.wait(1))
            return capture

        def update(settings):
            nonlocal now_ms
            now_ms = 1260  # Deterministic model of a callback exceeding 250 ms.

        def process(frame, context):
            seen.append(context)
            self.assertEqual(context.captured_ms, 1260)
            return Result()

        script = SimpleNamespace(process=process, update_settings=update)
        with patch.object(cv2, "VideoCapture", side_effect=open_capture), \
                patch.object(worker, "clock_ms", side_effect=lambda: now_ms), \
                patch.object(worker, "command_loop", side_effect=commands), \
                patch.object(worker, "load_script", return_value=script):
            worker.execute(self.start, writer, WaitingCommands(stopped), stopped)
        self.assertEqual(len(seen), 1)
        self.assertGreater(seen[0].sequence, 1)
        self.assertEqual(seen[0].settings["delay_ms"], -90)
        self.assertEqual([event["event"] for event in writer.events],
                         ["ready", "settings_applied", "frame"])
        self.assertTrue(capture.released)

    def test_real_subprocess_rejects_start_before_loading_script(self):
        marker = Path(self.directory.name) / "loaded.txt"
        self.script.write_text(f"from pathlib import Path\nPath({str(marker)!r}).write_text('loaded')\n", encoding="utf-8")
        command = {**self.start, "version": 2}
        completed = subprocess.run([sys.executable, "-I", str(ROOT / "tools/cv/worker.py")],
                                   input=(json.dumps(command) + "\n").encode(),
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=5)
        self.assertEqual(completed.returncode, 1)
        self.assertFalse(marker.exists())
        events, position = [], 0
        while position < len(completed.stdout):
            length = struct.unpack_from("<I", completed.stdout, position)[0]
            position += 4
            events.append(json.loads(completed.stdout[position:position + length]))
            position += length
        self.assertEqual([item["event"] for item in events], ["error", "stopped"])

    def test_script_stdout_cannot_corrupt_protocol(self):
        self.script.write_text("import os\nprint('PYTHON_SCRIPT_LOG', flush=True)\n"
                               "os.write(1,b'NATIVE_SCRIPT_LOG\\n')\n"
                               "raise RuntimeError('test failure before camera open')\n", encoding="utf-8")
        completed = subprocess.run([sys.executable, "-I", str(ROOT / "tools/cv/worker.py")],
                                   input=(json.dumps(self.start) + "\n").encode(),
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=5)
        self.assertEqual(completed.returncode, 1)
        self.assertIn(b"PYTHON_SCRIPT_LOG", completed.stderr)
        self.assertIn(b"NATIVE_SCRIPT_LOG", completed.stderr)
        self.assertNotIn(b"PYTHON_SCRIPT_LOG", completed.stdout)
        self.assertNotIn(b"NATIVE_SCRIPT_LOG", completed.stdout)
        length = struct.unpack_from("<I", completed.stdout, 0)[0]
        event = json.loads(completed.stdout[4:4 + length])
        self.assertEqual(event["event"], "error")
        self.assertIn("before camera open", event["message"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
