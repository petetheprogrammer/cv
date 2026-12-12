"""Recording fixtures use only generated frames and temporary directories."""
import json
import os
from pathlib import Path
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import cv2
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts/cv"))
from detection_recording import DetectionRecording
from swing_diagnostics import SwingDiagnostics


class RecordingTests(unittest.TestCase):
    def test_full_queue_drops_before_constructing_telemetry_or_copying_pixels(self):
        with patch.dict(os.environ, {"APOLLO_SWING_DIAGNOSTICS": ""}):
            recorder = SwingDiagnostics()
        recorder.path = Path("unused")
        for _ in range(recorder.queue.maxsize):
            recorder.queue.put_nowait(None)
        recorder.offer(None, None, None, None, None, None)
        self.assertEqual(recorder.dropped, 1)
        self.assertTrue(recorder.queue.full())

    def test_both_writers_preserve_the_encoded_bytes(self):
        frame = np.random.default_rng(7).integers(0, 256, (90, 160, 3), dtype=np.uint8)
        ok, expected = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, 90])
        self.assertTrue(ok)
        with tempfile.TemporaryDirectory() as temp, patch.dict(os.environ, {"APOLLO_SWING_DIAGNOSTICS": temp}):
            for recorder_type in (DetectionRecording, SwingDiagnostics):
                with self.subTest(writer=recorder_type.__name__):
                    recorder = recorder_type()
                    try:
                        if isinstance(recorder, DetectionRecording):
                            recorder.offer(frame, SimpleNamespace(sequence=1, captured_ns=time.perf_counter_ns()))
                        else:
                            recorder.queue.put_nowait((frame, {"sequence": 1}))
                    finally:
                        recorder.close()
                    self.assertFalse(recorder.thread.is_alive())
                    row = json.loads((recorder.path / "frames.jsonl").read_text(encoding="utf-8"))
                    self.assertEqual((recorder.path / row["frame_file"]).read_bytes(), expected.tobytes())


if __name__ == "__main__":
    unittest.main()
