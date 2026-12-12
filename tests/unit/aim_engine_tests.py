"""Synthetic algorithm fixtures, never presented as live detections."""
from dataclasses import replace
from pathlib import Path
import struct
import sys
import unittest
from unittest.mock import patch
from types import SimpleNamespace
import numpy as np
ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "scripts/cv")]
import aim_engine as aim

class AimTests(unittest.TestCase):
    def test_reused_preprocessing_matches_original_for_shapes_and_pixels(self):
        import cv2
        size=320
        tensor=np.empty((1,3,size,size),np.float32)
        canvas=np.empty((size,size,3),np.uint8)
        rng=np.random.default_rng(37)
        for height,width in [(108,192),(193,107),(191,191),(1,9),(217,333)]:
            frame=rng.integers(0,256,(height,width,3),dtype=np.uint8)
            original=frame.copy()
            for fn in [aim.letterbox,aim.stretch]:
                if fn is aim.letterbox:
                    scale=min(size/width,size/height)
                    rw,rh=round(width*scale),round(height*scale)
                    left,top=(size-rw)//2,(size-rh)//2
                    pixels=np.full((size,size,3),114,np.uint8)
                    pixels[top:top+rh,left:left+rw]=cv2.resize(frame,(rw,rh),interpolation=cv2.INTER_LINEAR)
                else:
                    pixels=cv2.resize(frame,(size,size),interpolation=cv2.INTER_LINEAR)
                expected=np.ascontiguousarray(pixels[:,:,::-1].transpose(2,0,1)[None],dtype=np.float32)/255.0
                actual,_=fn(frame,size,tensor=tensor,canvas=canvas)
                self.assertIs(actual,tensor)
                np.testing.assert_array_equal(actual,expected)
                np.testing.assert_array_equal(frame,original)

    def test_missing_model_fails(self):
        with self.assertRaisesRegex(ValueError, "Choose a trained"):
            aim.configure({})

    def test_settings_reject_invalid(self):
        for values in ({"aim_button": 1.5}, {"aim_button": 18}, {"aim_strength": 101},
                       {"aim_y": float("nan")}, {"aim_confidence": True}, {"aim_revision": 0},
                       {"aim_deadzone": 31}, {"aim_settle_px": -1}):
            with self.subTest(values=values), self.assertRaises(ValueError):
                aim.Settings.read(values)

    def test_letterbox_coordinate_mapping_and_class_filter(self):
        frame = np.zeros((1080, 1920, 3), np.uint8)
        tensor, transform = aim.letterbox(frame, 640)
        self.assertEqual(tensor.shape, (1, 3, 640, 640))
        self.assertEqual(transform, (1/3, 1/3, 0, 140))
        output = np.array([[[320, 320, 100], [290, 290, 300], [40, 40, 30],
                            [100, 100, 100], [.9, .8, .7], [.1, .2, .95]]], np.float32)
        detections = aim.decode_yolov8(output, 2, {0}, .5, transform, frame.shape)
        self.assertEqual(len(detections), 1)
        np.testing.assert_allclose(detections[0].box, (900, 300, 1020, 600), atol=.001)

    def test_wrong_model_outputs_fail(self):
        for output in (np.zeros((1, 20, 6)), np.zeros((1, 6, 100001)), np.full((1, 6, 1), np.nan)):
            with self.assertRaises(ValueError):
                aim.decode_yolov8(output, 2, {0}, .5, (1, 1, 0, 0), (640, 640, 3))

    def test_end2end_boxes_preserve_class_ids_and_letterbox_coordinates(self):
        output = np.array([[[300, 240, 340, 340, .9, 0], [20, 20, 40, 40, .99, 1],
                            [300, 240, 340, 340, .8, 0], [0, 0, 1, 1, .2, 0]]], np.float32)
        found = aim.decode_yolo_end2end(output, 2, {0}, .5, (1/3, 1/3, 0, 140), (1080, 1920, 3))
        self.assertEqual(len(found), 2)  # no second NMS pass on one-to-one outputs
        np.testing.assert_allclose(found[0].box, (900, 300, 1020, 600), atol=.001)
        self.assertEqual(found[0].label, 0)
        self.assertGreater(found[0].confidence, found[1].confidence)

    def test_end2end_stretch_clipping_and_bounded_results(self):
        output = np.tile(np.array([-10, 100, 650, 500, .9, 0], np.float32), (1, 100, 1))
        found = aim.decode_yolo_end2end(output, 1, {0}, .5, (1/3, 640/1080, 0, 0), (1080, 1920, 3))
        self.assertEqual(len(found), 64)
        np.testing.assert_allclose(found[0].box, (0, 168.75, 1920, 843.75), atol=.001)

    def test_end2end_rejects_bad_shapes_labels_scores_and_nonfinite_values(self):
        for output in (np.zeros((1, 6, 30)), np.zeros((1, 1001, 6)), np.full((1, 1, 6), np.nan),
                       np.array([[[0, 0, 30, 30, .9, .5]]]), np.array([[[0, 0, 30, 30, .9, 2]]]),
                       np.array([[[0, 0, 30, 30, 1.1, 0]]])):
            with self.subTest(shape=output.shape), self.assertRaises(ValueError):
                aim.decode_yolo_end2end(output, 2, {0}, .5, (1, 1, 0, 0), (640, 640, 3))

    def test_stretched_training_maps_boxes_back_to_widescreen(self):
        frame = np.full((1080, 1920, 3), (10, 20, 30), np.uint8)
        tensor, transform = aim.stretch(frame, 640)
        self.assertEqual(tensor.shape, (1, 3, 640, 640))
        np.testing.assert_allclose(tensor[0, :, 0, 0], [30/255, 20/255, 10/255])
        # Known screen box (900,270)-(1020,810), encoded in stretched model space.
        output = np.array([[[320], [320], [40], [320], [.9], [.1]]], np.float32)
        detections = aim.decode_yolov8(output, 2, {0}, .5, transform, frame.shape)
        self.assertEqual(len(detections), 1)
        np.testing.assert_allclose(detections[0].box, (900, 270, 1020, 810), atol=.001)

    def test_target_loss_stops_immediately(self):
        tracker = aim.Tracker()
        box = aim.Detection((510, 200, 610, 400), .9, 0)
        target, point, delta = tracker.step([box], 1000, 600, 1_000_000_000, aim.Settings())
        self.assertIs(target, box)
        self.assertGreater(delta[0], 0)
        self.assertEqual(delta[1], 0)
        target, point, delta = tracker.step([], 1000, 600, 1_016_000_000, aim.Settings())
        self.assertIsNone(target)
        self.assertEqual(delta, (0., 0.))
        self.assertIsNone(tracker.target)

    def test_radius_and_configurable_point(self):
        tracker = aim.Tracker()
        box = aim.Detection((950, 200, 1050, 600), .9, 0)
        self.assertIsNone(tracker.step([box], 1000, 600, 1, aim.Settings())[0])
        box = aim.Detection((450, 200, 550, 400), .9, 0)
        _, point, delta = tracker.step([box], 1000, 600, 2, replace(aim.Settings(), aim_y=.18))
        self.assertEqual(point, (500, 236))
        self.assertLess(delta[1], 0)

    def test_tracking_hysteresis_and_gap_reset(self):
        tracker = aim.Tracker()
        a = aim.Detection((500, 200, 580, 400), .9, 0)
        b = aim.Detection((428, 200, 508, 400), .9, 0)
        tracker.step([a], 1000, 600, 1_000_000_000, aim.Settings())
        self.assertIs(tracker.step([a, b], 1000, 600, 1_016_000_000, aim.Settings())[0], a)
        self.assertIs(tracker.step([a, b], 1000, 600, 1_200_000_000, aim.Settings())[0], b)

    def test_wire_negative_values_and_neutral(self):
        encoded = aim.encode(0x12345678, 4, aim.Settings(), (-12.34, 35), True)
        self.assertEqual(len(encoded), 32)
        self.assertEqual(encoded[:8], b"APAI\x01\x01\x00\x20")
        self.assertEqual(struct.unpack_from(">hh", encoded, 16), (-1234, 3500))
        self.assertEqual(struct.unpack_from(">H", encoded, 30)[0], sum(encoded[:30]))
        self.assertEqual(aim.encode(1, 1, aim.Settings(), (35, 35), False)[16:20], b"\0"*4)
        settings = aim.Settings.read({"aim_strength": 100})
        self.assertEqual(settings.strength, 100)
        encoded = aim.encode(1, 1, settings, (-100, 100), True)
        self.assertEqual(struct.unpack_from(">hh", encoded, 16), (-10000, 10000))
        self.assertEqual(struct.unpack_from(">H", encoded, 30)[0], sum(encoded[:30]))
        for correction in ((100.01, 0), (-100.01, 0), (0, 100.01), (0, -100.01)):
            with self.subTest(correction=correction), self.assertRaises(ValueError):
                aim.encode(1, 1, settings, correction, True)

    def test_near_target_clears_deadzone_in_every_direction(self):
        settings = aim.Settings()
        for x, y in ((12, 0), (-12, 0), (0, 12), (0, -12), (12, 12), (-12, -12)):
            tracker = aim.Tracker()
            box = aim.Detection((460+x, 220+y, 540+x, 380+y), .9, 0)
            for frame in range(10):
                _, _, drive = tracker.step([box], 1000, 600, 1_000_000_000+frame*16_000_000, settings)
                self.assertGreater(np.linalg.norm(drive), settings.deadzone)
                self.assertEqual(np.sign(drive).tolist(), np.sign((x, y)).tolist())

    def test_center_and_crossing_cancel_old_direction_without_smoothing_tail(self):
        tracker = aim.Tracker()
        def step(x, y, n):
            box = aim.Detection((460+x, 220+y, 540+x, 380+y), .9, 0)
            return tracker.step([box], 1000, 600, 1_000_000_000+n*16_000_000,
                                replace(aim.Settings(), smoothing_ms=200))[2]
        self.assertGreater(step(20, 0, 0)[0], 0)
        self.assertLess(step(-12, 0, 1)[0], -15)
        self.assertEqual(step(2, -3, 2), (0, 0))
        self.assertGreater(step(0, 12, 3)[1], 15)
        self.assertEqual(step(0, 0, 4), (0, 0))

    def test_drive_limit_is_radial_and_zero_strength_stays_zero(self):
        tracker = aim.Tracker()
        box = aim.Detection((600, 360, 680, 520), .9, 0)
        _, _, drive = tracker.step([box], 1000, 600, 1_000_000_000,
                                  replace(aim.Settings(), strength=100, deadzone=30))
        self.assertAlmostEqual(np.linalg.norm(drive), 100)
        encoded = aim.encode(1, 1, aim.Settings(), drive, True)
        self.assertLessEqual(np.linalg.norm(struct.unpack_from(">hh", encoded, 16)), 10001)
        _, _, drive = tracker.step([box], 1000, 600, 1_016_000_000, replace(aim.Settings(), strength=0))
        self.assertEqual(drive, (0, 0))

    def test_strength_ramps_to_full_drive_inside_the_selection_radius(self):
        # A 30px error inside a 240px radius used to produce only 20.5% at
        # maximum strength. It must now reach full stick without changing
        # target selection or the user's familiar lower strength values.
        box = aim.Detection((490, 220, 570, 380), .9, 0)
        previous = 0.0
        for strength in (0, 20, 35, 50, 60, 75, 90, 100):
            settings = replace(aim.Settings(), strength=strength, deadzone=8, smoothing_ms=0)
            target, _, drive = aim.Tracker().step([box], 1000, 600, 1_000_000_000, settings)
            self.assertIs(target, box)
            self.assertEqual(drive[1], 0)
            self.assertGreaterEqual(drive[0], previous)
            if 0 < strength <= 50:
                self.assertAlmostEqual(drive[0], 8+30/240*strength)
            previous = drive[0]
        self.assertEqual(previous, 100)

    def test_max_strength_eases_and_reverses_without_smoothing_lag(self):
        settings = replace(aim.Settings(), strength=100, deadzone=8, smoothing_ms=200)
        tracker = aim.Tracker()
        drives = []
        for n, x in enumerate((30, 12, 6, 3, -12)):
            box = aim.Detection((460+x, 220, 540+x, 380), .9, 0)
            drive = tracker.step([box], 1000, 600, 1_000_000_000+n*16_000_000, settings)[2]
            fresh = aim.Tracker().step([box], 1000, 600, 1_000_000_000, settings)[2]
            np.testing.assert_allclose(drive, fresh)  # braking never retains an old strong push
            drives.append(drive[0])
        self.assertLess(drives[0], 100)
        self.assertGreater(drives[0], drives[1])
        self.assertGreater(drives[1], drives[2])
        self.assertGreater(drives[2], settings.deadzone)
        self.assertEqual(drives[3], 0)
        self.assertLess(drives[4], -settings.deadzone)
        self.assertEqual(tracker.step([], 1000, 600, 1_096_000_000, settings)[2], (0, 0))

    def test_increasing_smoothing_slows_nearby_targets_at_all_strengths(self):
        for strength in (20, 85, 100):
            for x, y in ((12, 0), (0, -12), (12, 12), (-12, -12)):
                with self.subTest(strength=strength, error=(x, y)):
                    box = aim.Detection((460+x, 220+y, 540+x, 380+y), .9, 0)
                    outputs = []
                    for smoothing in (0, 35, 100, 200):
                        settings = replace(aim.Settings(), strength=strength, smoothing_ms=smoothing)
                        drive = aim.Tracker().step([box], 1000, 600, 1_000_000_000, settings)[2]
                        np.testing.assert_array_equal(np.sign(drive), np.sign((x, y)))
                        output = np.linalg.norm(drive)
                        self.assertGreater(output, settings.deadzone)
                        self.assertLessEqual(output, 100.000001)
                        outputs.append(output)
                    self.assertTrue(all(a > b for a, b in zip(outputs, outputs[1:])))

    def test_smoothing_keeps_far_acquisition_pull(self):
        for strength in (20, 85, 100):
            for x, y in ((200, 0), (0, -200), (-140, 140)):
                box = aim.Detection((460+x, 220+y, 540+x, 380+y), .9, 0)
                outputs = []
                for smoothing in (0, 35, 100, 200):
                    settings = replace(aim.Settings(), strength=strength, smoothing_ms=smoothing)
                    selected, _, drive = aim.Tracker().step([box], 1000, 600, 1_000_000_000, settings)
                    self.assertIs(selected, box)
                    outputs.append(drive)
                for output in outputs[1:]:
                    np.testing.assert_allclose(output, outputs[0])

    def test_easing_brakes_on_approach_independently_of_frame_rate(self):
        settings = replace(aim.Settings(), strength=100, deadzone=8, smoothing_ms=200)
        sequences = []
        for interval_ns in (8_333_333, 16_666_667, 33_333_333):
            tracker = aim.Tracker()
            outputs = []
            # Overlapping boxes keep the same lock through the approach.
            for n, x in enumerate((200, 160, 120, 80, 40, 12, 3)):
                box = aim.Detection((420+x, 200, 580+x, 400), .9, 0)
                selected, _, drive = tracker.step([box], 1000, 600, 1_000_000_000+n*interval_ns, settings)
                self.assertIs(selected, box)
                outputs.append(drive[0])
            self.assertEqual(outputs[0], 100)
            self.assertTrue(all(a > b for a, b in zip(outputs[1:], outputs[2:])))
            self.assertEqual(outputs[-1], 0)
            sequences.append(outputs)
        for outputs in sequences[1:]:
            np.testing.assert_allclose(outputs, sequences[0])

    def test_skipping_the_overlay_keeps_the_same_feedback(self):
        frame = np.zeros((240, 320, 3), np.uint8)
        frame.setflags(write=False)
        detector = SimpleNamespace(labels=[], detect=lambda *_: [])
        results = []
        for visible in (True, False):
            with patch.multiple(aim, _detector=detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                                _settings=aim.Settings()), patch.object(aim.time, "perf_counter_ns", return_value=1_000_000_000):
                results.append(aim.process(frame, SimpleNamespace(captured_ns=999_000_000, preview_requested=visible)))
        self.assertIsNotNone(results[0].preview)
        self.assertIsNone(results[1].preview)
        self.assertEqual(results[0].feedback, results[1].feedback)

    def test_zero_strength_and_old_frames_send_neutral_with_visible_detection(self):
        frame = np.zeros((600, 1000, 3), np.uint8)
        detector = SimpleNamespace(labels=["enemy"], detect=lambda *_: [aim.Detection((510, 200, 610, 400), .9, 0)])
        for strength, age_ns, active in ((20, 1_000_000, 1), (100, 1_000_000, 1),
                                         (0, 1_000_000, 0), (20, 50_000_000, 0),
                                         (100, 50_000_000, 0)):
            with patch.multiple(aim, _detector=detector, _tracker=aim.Tracker(), _session=1, _sequence=0,
                                _settings=replace(aim.Settings(), strength=strength)), patch.object(aim.time, "perf_counter_ns", return_value=1_000_000_000):
                result = aim.process(frame, SimpleNamespace(captured_ns=1_000_000_000-age_ns))
                self.assertEqual(result.feedback[5], active)
                if not active:
                    self.assertEqual(result.feedback[16:20], b"\0"*4)

class AimTrackerStabilityTests(unittest.TestCase):
    """Association fixtures; these do not establish in-game identity accuracy."""

    @staticmethod
    def box(x, confidence=.9, label=0, width=60):
        return aim.Detection((x-width/2, 220, x+width/2, 380), confidence, label)

    def test_closer_neighbor_cannot_steal_a_visible_lock(self):
        tracker = aim.Tracker()
        current = self.box(600)
        tracker.step([current], 1000, 600, 1_000_000_000, aim.Settings())
        for n, x in enumerate((510, 495, 520, 499), 1):
            neighbor = self.box(x, .99)
            selected, _, correction = tracker.step([neighbor, current], 1000, 600,
                                                    1_000_000_000+n*16_000_000, aim.Settings())
            self.assertIs(selected, current)
            self.assertGreater(correction[0], 0)

    def test_missing_frame_is_neutral_and_original_identity_survives(self):
        tracker = aim.Tracker()
        original, neighbor = self.box(600), self.box(480)
        tracker.step([original], 1000, 600, 1_000_000_000, aim.Settings())
        for n, candidates in ((1, []), (2, [neighbor])):
            selected, point, correction = tracker.step(candidates, 1000, 600,
                                                       1_000_000_000+n*16_000_000, aim.Settings())
            self.assertIsNone(selected)
            self.assertIsNone(point)
            self.assertIsNone(tracker.target)
            self.assertEqual(correction, (0, 0))
        selected, _, correction = tracker.step([neighbor, original], 1000, 600, 1_048_000_000, aim.Settings())
        self.assertIs(selected, original)
        self.assertGreater(correction[0], 0)

    def test_missing_identity_can_be_replaced_after_bounded_grace(self):
        tracker = aim.Tracker()
        original, neighbor = self.box(600), self.box(480)
        tracker.step([original], 1000, 600, 1_000_000_000, aim.Settings())
        for n in range(1, 5):
            self.assertEqual(tracker.step([neighbor], 1000, 600,
                                         1_000_000_000+n*16_000_000, aim.Settings())[2], (0, 0))
        selected, point, correction = tracker.step([neighbor], 1000, 600, 1_080_000_000, aim.Settings())
        self.assertIs(selected, neighbor)
        self.assertEqual(point, (480, 300))
        self.assertLess(correction[0], 0)
        self.assertEqual(tracker.velocity, (0, 0))

    def test_ambiguous_crossing_emits_no_correction_or_identity_swap(self):
        tracker = aim.Tracker()
        original = self.box(500, width=80)
        tracker.step([original], 1000, 600, 1_000_000_000, aim.Settings())
        contenders = [self.box(488, width=80), self.box(512, width=80)]
        for n in range(1, 9):
            selected, point, correction = tracker.step(contenders, 1000, 600,
                                                       1_000_000_000+n*16_000_000, aim.Settings())
            self.assertIsNone(selected)
            self.assertIsNone(point)
            self.assertEqual(correction, (0, 0))
        self.assertIs(tracker.step([original], 1000, 600, 1_144_000_000, aim.Settings())[0], original)

    def test_class_change_cannot_reuse_a_lock(self):
        tracker = aim.Tracker()
        original, different = self.box(550), self.box(550, label=1)
        tracker.step([original], 1000, 600, 1_000_000_000, aim.Settings())
        selected, _, correction = tracker.step([different], 1000, 600, 1_016_000_000, aim.Settings())
        self.assertIsNone(selected)
        self.assertEqual(correction, (0, 0))

    def test_lead_is_bounded_by_detected_body_dimensions(self):
        tracker = aim.Tracker()
        settings = replace(aim.Settings(), lead_ms=100)
        tracker.step([self.box(550, width=20)], 1000, 600, 1_000_000_000, settings)
        target, point, _ = tracker.step([self.box(558, width=20)], 1000, 600, 1_001_000_000, settings)
        self.assertIsNotNone(target)
        self.assertEqual(point, (563, 300))

    def test_outside_radius_is_neutral_during_identity_grace(self):
        tracker = aim.Tracker()
        settings = replace(aim.Settings(), radius=100)
        tracker.step([self.box(595)], 1000, 600, 1_000_000_000, settings)
        selected, _, correction = tracker.step([self.box(610), self.box(480)], 1000, 600,
                                                1_016_000_000, settings)
        self.assertIsNone(selected)
        self.assertEqual(correction, (0, 0))


if __name__ == "__main__":
    unittest.main()
