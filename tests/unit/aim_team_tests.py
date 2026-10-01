"""Synthetic color-gate fixtures, not validation of real Overwatch footage."""
from dataclasses import replace
from pathlib import Path
import struct
import sys
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "scripts/cv")]
import aim_engine as aim


RED = (0, 0, 255)
BLUE = (255, 0, 0)
BOX = aim.Detection((340, 120, 420, 360), .95, 0)


def blank():
    return np.full((480, 640, 3), 45, np.uint8)


def outline(color, detection=BOX, inset=0, frame=None):
    if frame is None:
        frame = blank()
    x1, y1, x2, y2 = (int(v) for v in detection.box)
    cv2.rectangle(frame, (x1+inset, y1+inset), (x2-1-inset, y2-1-inset), color, 2)
    return frame


class TeamEvidenceTests(unittest.TestCase):
    def test_red_outline_qualifies_as_enemy(self):
        evidence = aim.team_evidence(outline(RED), BOX)
        self.assertEqual(evidence.team, "enemy")
        self.assertGreater(evidence.red, 0)
        self.assertEqual(evidence.blue, 0)

    def test_blue_outline_is_not_an_enemy(self):
        evidence = aim.team_evidence(outline(BLUE), BOX)
        self.assertEqual(evidence.team, "ally")
        self.assertGreater(evidence.blue, 0)

    def test_both_colors_fail_closed(self):
        frame = outline(BLUE, inset=6, frame=outline(RED))
        evidence = aim.team_evidence(frame, BOX)
        self.assertEqual(evidence.team, "unknown")
        self.assertGreater(evidence.red, 0)
        self.assertGreater(evidence.blue, 0)

    def test_uncolored_or_white_outline_is_unknown(self):
        for frame in (blank(), outline((255, 255, 255)), outline((110, 110, 110))):
            with self.subTest(pixel=frame[120, 340].tolist()):
                self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_red_costume_patch_in_body_center_is_insufficient(self):
        frame = blank()
        frame[190:290, 370:390] = RED
        self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_solid_red_patch_in_either_outer_third_is_not_outline_evidence(self):
        for left, right in ((342, 363), (397, 418)):
            frame = blank()
            frame[190:290, left:right] = RED
            with self.subTest(span=(left, right)):
                self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_sparse_red_pixels_are_insufficient(self):
        frame = blank()
        frame[130, 342] = RED
        frame[350, 417] = RED
        self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_centered_horizontal_nameplates_supply_color_evidence(self):
        for color, expected in ((RED, "enemy"), (BLUE, "ally")):
            frame = blank()
            frame[86:91, 351:409] = color
            with self.subTest(expected=expected):
                self.assertEqual(aim.team_evidence(frame, BOX).team, expected)

    def test_blue_nameplate_vetoes_red_outline(self):
        frame = outline(RED)
        frame[86:91, 351:409] = BLUE
        self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_red_nameplate_has_priority_over_blue_body_background(self):
        frame = blank()
        frame[180:350, 342:347] = BLUE
        frame[180:350, 413:418] = BLUE
        self.assertEqual(aim.team_evidence(frame, BOX).team, "ally")
        frame[86:91, 351:409] = RED
        self.assertEqual(aim.team_evidence(frame, BOX).team, "enemy")

    def test_conflicting_nameplates_are_unknown(self):
        frame = blank()
        frame[86:91, 351:409] = RED
        frame[100:105, 351:409] = BLUE
        self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_short_less_saturated_cyan_nameplate_blocks_aim(self):
        frame = blank()
        cyan = cv2.cvtColor(np.array([[[100, 90, 200]]], np.uint8), cv2.COLOR_HSV2BGR)[0, 0]
        frame[86:89, 372:388] = cyan
        self.assertEqual(aim.team_evidence(frame, BOX).team, "ally")

    def test_vertical_color_patch_is_not_a_nameplate(self):
        frame = blank()
        frame[65:110, 376:381] = RED
        self.assertEqual(aim.team_evidence(frame, BOX).team, "unknown")

    def test_tiny_and_offscreen_boxes_remain_unknown(self):
        red_frame = np.full((480, 640, 3), RED, np.uint8)
        for box in ((10, 10, 15, 40), (10, 10, 40, 21), (50, 50, 50, 100),
                    (40, 40, 10, 10), (-80, 120, -10, 360), (680, 120, 760, 360),
                    (100, 700, 180, 900), (100, -300, 180, -100)):
            with self.subTest(box=box):
                self.assertEqual(aim.team_evidence(red_frame, aim.Detection(box, .95, 0)).team, "unknown")

    def test_partly_clipped_boxes_are_bounded_to_available_pixels(self):
        for box in ((-15, 0, 60, 210), (590, 260, 660, 510), (340, -25, 420, 180)):
            detection = aim.Detection(box, .95, 0)
            with self.subTest(box=box):
                self.assertEqual(aim.team_evidence(outline(RED, detection), detection).team, "enemy")
                self.assertEqual(aim.team_evidence(outline(BLUE, detection), detection).team, "ally")

    def test_large_crop_downsampling_preserves_clear_outline(self):
        frame = np.full((1080, 1920, 3), 45, np.uint8)
        detection = aim.Detection((500, 180, 1100, 980), .95, 0)
        cv2.rectangle(frame, (500, 180), (1099, 979), RED, 12)
        self.assertEqual(aim.team_evidence(frame, detection).team, "enemy")


class TeamProcessTests(unittest.TestCase):
    def setUp(self):
        self.detector = SimpleNamespace(labels=["Hero"], detect=lambda *_: [BOX])

    def assert_neutral(self, result):
        self.assertEqual(result.feedback[5], 0)
        self.assertEqual(struct.unpack_from(">hh", result.feedback, 16), (0, 0))

    def test_red_then_blue_or_unknown_never_reuses_old_correction(self):
        for rejected in (outline(BLUE), blank(), outline(BLUE, inset=6, frame=outline(RED))):
            with self.subTest(color=rejected[120, 340].tolist()), \
                 patch.multiple(aim, _detector=self.detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                                _settings=replace(aim.Settings(), team_filter="red_blue")), \
                 patch.object(aim.time, "perf_counter_ns") as clock:
                clock.return_value = 1_001_000_000
                good = aim.process(outline(RED), SimpleNamespace(captured_ns=1_000_000_000))
                self.assertEqual(good.feedback[5], 1)
                self.assertGreater(struct.unpack_from(">h", good.feedback, 16)[0], 0)
                clock.return_value = 1_017_000_000
                bad = aim.process(rejected, SimpleNamespace(captured_ns=1_016_000_000))
                self.assert_neutral(bad)

    def test_each_stale_future_or_unstamped_red_frame_is_neutral(self):
        for captured in (0, 949_000_000, 950_000_000, 1_001_000_000):
            with self.subTest(captured=captured), \
                 patch.multiple(aim, _detector=self.detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                                _settings=replace(aim.Settings(), team_filter="red_blue")), \
                 patch.object(aim.time, "perf_counter_ns", return_value=1_000_000_000):
                self.assert_neutral(aim.process(outline(RED), SimpleNamespace(captured_ns=captured)))

    def test_slow_filter_or_overlay_processing_expiring_frame_is_neutral(self):
        with patch.multiple(aim, _detector=self.detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                            _settings=replace(aim.Settings(), team_filter="red_blue")), \
             patch.object(aim.time, "perf_counter_ns", side_effect=(1_001_000_000, 1_005_000_000, 1_055_000_000)):
            self.assert_neutral(aim.process(outline(RED), SimpleNamespace(captured_ns=1_000_000_000)))

    def test_filtering_uses_source_pixels_and_does_not_mutate_the_frame(self):
        frame = blank()
        before = frame.copy()
        with patch.multiple(aim, _detector=self.detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                            _settings=replace(aim.Settings(), team_filter="red_blue")), \
             patch.object(aim.time, "perf_counter_ns", return_value=1_001_000_000):
            self.assert_neutral(aim.process(frame, SimpleNamespace(captured_ns=1_000_000_000)))
        np.testing.assert_array_equal(frame, before)

    def test_off_mode_keeps_existing_model_only_selection(self):
        for frame in (blank(), outline(BLUE)):
            with patch.multiple(aim, _detector=self.detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                                _settings=aim.Settings()), \
                 patch.object(aim.time, "perf_counter_ns", return_value=1_001_000_000), \
                 patch.object(aim, "team_evidence", side_effect=AssertionError("off mode must not classify colors")):
                self.assertEqual(aim.process(frame, SimpleNamespace(captured_ns=1_000_000_000)).feedback[5], 1)


class SettingsAndLifecycleTests(unittest.TestCase):
    def test_team_filter_settings_are_explicit_and_validated(self):
        self.assertEqual(aim.Settings.read({}).team_filter, "off")
        for mode in ("off", "red_blue"):
            self.assertEqual(aim.Settings.read({"aim_team_filter": mode}).team_filter, mode)
        for mode in (None, True, False, 0, 1, "red", "", "RED_BLUE", [], {}):
            with self.subTest(mode=mode), self.assertRaises(ValueError):
                aim.Settings.read({"aim_team_filter": mode})

    def setUp(self):
        aim.close()
        self.threads = 16
        def set_threads(count):
            self.threads = count
        self.getter = patch.object(aim.cv2, "getNumThreads", side_effect=lambda: self.threads)
        self.setter = patch.object(aim.cv2, "setNumThreads", side_effect=set_threads)
        self.getter.start()
        self.setter.start()
        self.addCleanup(self.getter.stop)
        self.addCleanup(self.setter.stop)
        self.addCleanup(aim.close)

    def test_success_close_and_repeated_close_restore_original_thread_budget(self):
        with patch.object(aim, "Detector", return_value=object()):
            aim.configure({"aim_model": "synthetic.json", "aim_team_filter": "red_blue"})
        self.assertEqual(self.threads, 2)
        aim.close()
        self.assertEqual(self.threads, 16)
        self.assertIsNone(aim._detector)
        self.assertIsNone(aim._tracker.target)
        aim.close()
        self.assertEqual(self.threads, 16)

    def test_model_initialization_failure_restores_threads_and_clears_detector(self):
        with patch.object(aim, "Detector", side_effect=RuntimeError("synthetic CUDA failure")):
            with self.assertRaisesRegex(RuntimeError, "synthetic CUDA failure"):
                aim.configure({"aim_model": "synthetic.json", "aim_team_filter": "red_blue"})
        self.assertEqual(self.threads, 16)
        self.assertIsNone(aim._detector)
        self.assertIsNone(aim._previous_opencv_threads)

    def test_reconfiguration_retains_original_thread_restore_value(self):
        with patch.object(aim, "Detector", return_value=object()):
            aim.configure({"aim_model": "synthetic.json"})
            aim.configure({"aim_model": "synthetic.json", "aim_team_filter": "red_blue"})
        self.assertEqual(self.threads, 2)
        aim.close()
        self.assertEqual(self.threads, 16)

    def test_invalid_reconfigure_restores_threads_before_rejecting_settings(self):
        with patch.object(aim, "Detector", return_value=object()):
            aim.configure({"aim_model": "synthetic.json"})
        with self.assertRaises(ValueError):
            aim.configure({"aim_model": "synthetic.json", "aim_team_filter": "invalid"})
        self.assertEqual(self.threads, 16)
        self.assertIsNone(aim._detector)

    def test_invalid_live_settings_keep_existing_filter_and_target_state(self):
        tracker = aim.Tracker()
        tracker.step([BOX], 640, 480, 1_000_000_000, aim.Settings())
        settings = replace(aim.Settings(), team_filter="red_blue")
        with patch.multiple(aim, _settings=settings, _tracker=tracker, _manifest_path="synthetic.json"):
            with self.assertRaises(ValueError):
                aim.update_settings({"aim_model": "synthetic.json", "aim_team_filter": "invalid"})
            self.assertEqual(aim._settings, settings)
            self.assertIs(aim._tracker.target, BOX)

    def test_valid_filter_change_clears_old_target_and_correction(self):
        tracker = aim.Tracker()
        tracker.step([BOX], 640, 480, 1_000_000_000, aim.Settings())
        with patch.multiple(aim, _settings=aim.Settings(), _tracker=tracker, _manifest_path="synthetic.json"):
            aim.update_settings({"aim_model": "synthetic.json", "aim_team_filter": "red_blue"})
            self.assertEqual(aim._settings.team_filter, "red_blue")
            self.assertIsNone(aim._tracker.target)
            self.assertEqual(aim._tracker.correction, (0, 0))


if __name__ == "__main__":
    unittest.main()
