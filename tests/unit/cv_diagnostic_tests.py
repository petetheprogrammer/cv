"""Bundled diagnostic tests using offline pixels; never opens capture hardware."""
import importlib.util
from pathlib import Path
import sys
import unittest

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from apollo_cv import Context, Result

spec = importlib.util.spec_from_file_location(
    "apollo_cv_diagnostic_test", ROOT / "scripts/cv/frame_diagnostic.py")
diagnostic = importlib.util.module_from_spec(spec)
spec.loader.exec_module(diagnostic)


class DiagnosticTests(unittest.TestCase):
    def test_skips_copy_when_the_worker_does_not_request_a_preview(self):
        result = diagnostic.process(None, Context(1, 1000, {}, preview_requested=False))
        self.assertIsNone(result.preview)
        self.assertIsNone(result.feedback)

    def test_full_capture_detail_is_preserved_without_overlays(self):
        rng = np.random.default_rng(1234)
        frame = rng.integers(0, 256, (1080, 1920, 3), dtype=np.uint8)
        original = frame.copy()
        frame.setflags(write=False)
        result = diagnostic.process(frame, Context(1, 1000, {}))

        self.assertIsInstance(result, Result)
        self.assertIsNone(result.feedback)
        self.assertEqual(result.preview.shape, (1080, 1920, 3))
        self.assertEqual(result.preview.dtype, np.uint8)
        self.assertFalse(np.shares_memory(frame, result.preview))
        np.testing.assert_array_equal(frame, original)
        # The entire scene remains clean, including the former overlay area.
        np.testing.assert_array_equal(result.preview, original)

    def test_preview_preserves_aspect_ratio_and_never_upscales(self):
        for height, width, expected in (
            (90, 160, (90, 160, 3)),
            (1000, 500, (1000, 500, 3)),
            (1000, 2000, (1000, 2000, 3)),
            (2160, 3840, (2160, 3840, 3)),
        ):
            with self.subTest(source=(width, height)):
                frame = np.full((height, width, 3), (20, 80, 200), np.uint8)
                frame.setflags(write=False)
                first = diagnostic.process(frame, Context(2, 1017, {}))
                preserved = first.preview.copy()
                second = diagnostic.process(frame, Context(3, 1033, {}))
                self.assertEqual(first.preview.shape, expected)
                self.assertFalse(np.shares_memory(frame, first.preview))
                self.assertFalse(np.shares_memory(first.preview, second.preview))
                np.testing.assert_array_equal(first.preview, preserved)
                np.testing.assert_array_equal(frame[0, 0], [20, 80, 200])
                self.assertIsNone(second.feedback)


if __name__ == "__main__":
    unittest.main()
