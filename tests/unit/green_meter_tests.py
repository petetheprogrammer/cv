"""Offline pixel and timing fixtures only; never captures or writes to a Titan."""
import importlib.util
import json
from pathlib import Path
import struct
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch

import cv2
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from apollo_cv import Context, ControllerState

spec = importlib.util.spec_from_file_location("apollo_green_meter_test", ROOT / "scripts/cv/green_meter.py")
meter = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = meter
spec.loader.exec_module(meter)


def configure_legacy(settings):
    """Keep earlier green-entry fixtures explicit as the live default changes."""
    meter.configure({"target": "green_entry", **settings})


def observation(gap, x=100, y=100):
    return meter.Observation(x, y, 15, 100, y + 15 + gap, y + 15, 0.95)


def held_context(sequence, captured_ms, settings=None, captured_ns=None, generation=1):
    return Context(sequence, captured_ms, settings or {},
                   captured_ns if captured_ns is not None else int(captured_ms * 1_000_000),
                   ControllerState(sequence=sequence, received_ns=time.perf_counter_ns(), press_ns=1,
                                   press_generation=generation, connected=True, fresh=True, square_held=True))


def pixels(gap=20, x=300, y=180, shape=(540, 960, 3)):
    """A deliberately synthetic cap and fill for shape regression tests."""
    frame = np.zeros(shape, np.uint8)
    frame[y:y + 15, x:x + 15] = (45, 220, 45)
    tip = y + 14 + gap
    frame[tip:y + 110, x + 4:x + 11] = (235, 235, 235)
    return frame


class DetectionTests(unittest.TestCase):
    def test_tracks_a_moving_capless_meter_across_an_interrupted_pair_of_rails(self):
        first = outlined_bar_pixels(58)
        moving = outlined_bar_pixels(39, x=304, y=184)
        for x in (304, 337):
            moving[250:290, x-3:x+4] = 38
        detector = meter.MeterDetector(target="bar_top", diagnostics=True)
        self.assertIsNotNone(detector.detect(first))
        actual = detector.detect(moving)
        self.assertEqual(detector.last_debug["search"], "local_pixel_fit")
        self.assertAlmostEqual(actual.entry_y, 188, delta=1)
        self.assertEqual((actual.tip_y, actual.bar_bottom_y), (227, 334))

        for damage in ("head", "fill", "second fill", "blank"):
            with self.subTest(damage=damage):
                frame = moving.copy()
                if damage == "head":
                    frame[182:201, 300:342] = 38
                elif damage == "fill":
                    frame[227:345, 311:331] = 38
                elif damage == "second fill":
                    frame[222:345, 340:359] = moving[222:345, 311:330]
                else:
                    frame.fill(38)
                detector.detect(first)
                self.assertIsNone(detector.detect(frame))
                self.assertIsNone(detector.previous)

    def test_gray_court_meters_acquire_and_track_across_full_screen_width(self):
        for name, top, tip, bottom, width in (
                ("gray-seam", 17, 92, 162, 33), ("light-gray-court", 21, 22, 167, 34)):
            crop = cv2.imread(str(ROOT / f"tests/fixtures/green-meter/{name}.png"))
            self.assertIsNotNone(crop)
            for x in (40, 930, 1800):
                with self.subTest(fixture=name, x=x):
                    detector = meter.MeterDetector(target="bar_top", backend="cpu")
                    for dx, dy in ((0, 0), (3, 2)):
                        frame = np.full((1080, 1920, 3), 25, np.uint8)
                        y = 420 + dy
                        frame[y:y+crop.shape[0], x+dx:x+dx+crop.shape[1]] = crop
                        actual = detector.detect(frame)
                        self.assertIsNotNone(actual)
                        self.assertAlmostEqual(actual.width, width, delta=1)
                        self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                         (y+top, y+tip, y+bottom))

    def test_gray_court_recovery_requires_current_head_and_bottom_notch(self):
        crop = cv2.imread(str(ROOT / "tests/fixtures/green-meter/gray-seam.png"))
        self.assertIsNotNone(crop)
        for missing in ("head", "notch"):
            with self.subTest(missing=missing):
                damaged = crop.copy()
                if missing == "head":
                    damaged[:42] = 100
                else:
                    damaged[160:] = 100
                frame = np.full((1080, 1920, 3), 25, np.uint8)
                frame[420:420+crop.shape[0], 1700:1700+crop.shape[1]] = damaged
                self.assertIsNone(meter.MeterDetector(target="bar_top").detect(frame))

    def test_interrupted_outlines_and_shadow_edges_do_not_drop_the_same_meter(self):
        for name, top, tip, bottom in (("interrupted-outline",17,35,168),
                                       ("gray-court-contact",16,23,161),
                                       ("outline-shadow",18,38,166)):
            crop = cv2.imread(str(ROOT / f"tests/fixtures/green-meter/{name}.png"))
            self.assertIsNotNone(crop)
            with self.subTest(fixture=name):
                detector = meter.MeterDetector(target="bar_top", diagnostics=True)
                for dx in range(3):
                    frame = np.full((1080,1920,3),25,np.uint8)
                    frame[420:420+crop.shape[0],1700+dx:1700+dx+crop.shape[1]] = crop
                    actual = detector.detect(frame)
                    self.assertIsNotNone(actual)
                    self.assertEqual(detector.last_debug["validated_candidates"],1)
                    self.assertAlmostEqual(actual.entry_y,420+top,delta=3)
                    self.assertEqual(actual.tip_y,420+tip)
                    self.assertAlmostEqual(actual.bar_bottom_y,420+bottom,delta=3)
                    self.assertGreaterEqual(actual.width,25)

    def test_transparent_gray_meter_is_detected_over_colored_court_texture(self):
        detector = meter.MeterDetector(target="bar_top", backend="cpu")
        for index, gap in enumerate((120, 100, 60, 20)):
            x, y = 300 + index * 3, 220 - index * 2
            frame = transparent_bar_pixels(gap, x, y)
            actual = detector.detect(frame)
            self.assertIsNotNone(actual)
            self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                             (y + 4, y + 4 + gap, y + 150))
        missing_head = frame.copy()
        missing_head[y:y + 18, x:x + 34] = (60, 120, 180)
        self.assertIsNone(meter.MeterDetector(target="bar_top", backend="cpu").detect(missing_head))

    def test_saved_transparent_meters_on_wood_court(self):
        directory = ROOT / "artifacts/meter-release-late/live-before-01-frames"
        if not directory.exists():
            self.skipTest("optional live diagnosis frames are not in this checkout")
        for number, top, tip, bottom in ((12185, 553, 633, 704), (12356, 567, 647, 719),
                                        (12523, 523, 603, 675), (12685, 511, 591, 662),
                                        (14073, 495, 605, 641)):
            with self.subTest(frame=number):
                source = cv2.imread(str(directory / f"frame-{number:08d}.jpg"))
                self.assertIsNotNone(source)
                actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(source)
                self.assertIsNotNone(actual)
                self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y), (top, tip, bottom))

    @staticmethod
    def full_bar_contact_pixels(gap=20, x=300, y=180, shape=(540, 960, 3)):
        """Invented fillable apex, extending the independent ribbon fixture.

        Its extra square-eroded margin is retained except for two explicit
        inward diagonal rows at the top. Those rows permit actual white/outline
        contact; this is not evidence of an unseen game's final animation.
        """
        frame = outlined_bar_pixels(gap, x=x, y=y, shape=shape)
        for offset in range(4, 6):
            if offset >= 4 + gap:
                half = offset - 3
                frame[y + offset, x + 17 - half:x + 17 + half] = 235
        return frame

    @staticmethod
    def on_court_background(frame, color):
        """Change only the invented fixture's exterior; retain every meter pixel."""
        result = frame.copy()
        result[np.all(frame == 12, axis=2)] = color
        return result

    @classmethod
    def ribbon_on_court(cls, gap, color, x=300, y=180, court_lines=False):
        """Composite the actual ribbon silhouette, including its complete outline.

        Unlike the rectangular fixture patch, the two upper corners and the
        lower V's exterior contain court pixels. The mask includes the whole
        two-pixel outline, so background edits never erase an outline pixel.
        """
        source = cls.full_bar_contact_pixels(gap, x, y)
        frame = np.empty_like(source)
        frame[:] = color
        if court_lines:
            cv2.line(frame, (0, y + 8), (frame.shape[1] - 1, y + 8), (245, 245, 245), 5)
            cv2.line(frame, (x + 1, 0), (x + 1, frame.shape[0] - 1), (245, 245, 245), 4)
            cv2.line(frame, (x - 90, y - 40), (x + 130, y + 190), (245, 245, 245), 5)
        ribbon = np.array(((16, 0), (33, 16), (33, 171),
                           (16, 155), (0, 171), (0, 16)), np.int32)
        mask = np.zeros((172, 34), np.uint8)
        cv2.fillPoly(mask, [ribbon], 255)
        cv2.polylines(mask, [ribbon], True, 255, 2)
        patch_image = source[y:y + 172, x:x + 34]
        frame[y:y + 172, x:x + 34][mask > 0] = patch_image[mask > 0]
        return frame

    def test_full_bar_shaped_exterior_preserves_head_and_notch_measurements(self):
        colors = ((20, 120, 190), (30, 160, 70), (220, 220, 220),
                  (255, 255, 255), (190, 190, 190))
        for color in colors:
            for gap in (20, 0):
                with self.subTest(background=color, gap=gap):
                    frame = self.ribbon_on_court(gap, color)
                    source = self.full_bar_contact_pixels(gap)
                    outline = np.all(source == 190, axis=2)
                    np.testing.assert_array_equal(frame[outline], source[outline])
                    np.testing.assert_array_equal(frame[180, 300], color)
                    np.testing.assert_array_equal(frame[351, 317], color)
                    actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(frame)
                    self.assertIsNotNone(actual)
                    self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                     (184, 184 + gap, 330))

    def test_full_bar_crossing_court_lines_do_not_move_measured_endpoints(self):
        detector = meter.MeterDetector(target="bar_top", backend="cpu")
        cases = ((300, 220, 30, (20, 120, 190)),
                 (307, 216, 20, (220, 220, 220)),
                 (302, 223, 10, (190, 190, 190)))
        for x, y, gap, color in cases:
            with self.subTest(background=color, gap=gap):
                frame = self.ribbon_on_court(gap, color, x, y, court_lines=True)
                for mode, current in (("tracking", detector),
                                      ("fresh", meter.MeterDetector(target="bar_top", backend="cpu"))):
                    with self.subTest(search=mode):
                        actual = current.detect(frame)
                        self.assertIsNotNone(actual)
                        self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                         (y + 4, y + 4 + gap, y + 150))

    def test_two_full_bars_on_different_court_colors_remain_ambiguous(self):
        for left_color, right_color in (((12, 12, 12), (220, 220, 220)),
                                        ((190, 190, 190), (30, 160, 70))):
            with self.subTest(left=left_color, right=right_color):
                left = self.ribbon_on_court(20, left_color, x=250)
                right = self.ribbon_on_court(0, right_color, x=650)
                for frame, expected_tip in ((left, 204), (right, 184)):
                    actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(frame)
                    self.assertIsNotNone(actual)
                    self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                     (184, expected_tip, 330))
                composite = left.copy()
                composite[:, 480:] = right[:, 480:]
                self.assertIsNone(meter.MeterDetector(target="bar_top", backend="cpu").detect(composite))

    def test_patterned_court_cannot_supply_a_missing_meter_head(self):
        source = self.ribbon_on_court(20, (12, 12, 12))
        rows, columns = np.indices(source.shape[:2])
        checker = np.where((columns // 7 + rows // 5) % 2, 220, 60).astype(np.uint8)
        background = np.repeat(checker[:, :, None], 3, axis=2)
        frame = background.copy()
        visible = np.any(source != 12, axis=2)
        frame[visible] = source[visible]
        frame[175:197, 295:340] = background[175:197, 295:340]
        detector = meter.MeterDetector(target="bar_top", backend="cpu")
        self.assertIsNone(detector.detect(frame))
        self.assertIsNotNone(detector.detect(source))
        self.assertIsNone(detector.detect(frame))
        self.assertIsNone(detector.previous)

    def test_full_bar_exterior_colors_preserve_measured_geometry(self):
        source = self.full_bar_contact_pixels(20)
        colors = ((80, 80, 80), (89, 89, 89), (90, 90, 90),
                  (160, 160, 160), (220, 220, 220),
                  (20, 120, 190), (30, 160, 70))
        for color in colors:
            with self.subTest(background=color):
                frame = self.on_court_background(source, color)
                original = frame.copy()
                frame.setflags(write=False)
                actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(frame)
                self.assertIsNotNone(actual)
                self.assertEqual((actual.x, actual.width, actual.entry_y,
                                  actual.tip_y, actual.bar_bottom_y),
                                 (300, 34, 184, 204, 330))
                np.testing.assert_array_equal(frame, original)

    def test_full_bar_tracks_motion_while_court_colors_change(self):
        detector = meter.MeterDetector(target="bar_top", backend="cpu")
        cases = ((300, 220, 40, (80, 80, 80)),
                 (306, 217, 32, (89, 89, 89)),
                 (303, 222, 24, (90, 90, 90)),
                 (311, 215, 16, (160, 160, 160)),
                 (307, 220, 8, (220, 220, 220)),
                 (315, 216, 2, (20, 120, 190)),
                 (310, 221, 0, (30, 160, 70)))
        for x, y, gap, color in cases:
            with self.subTest(x=x, y=y, gap=gap, background=color):
                frame = self.on_court_background(self.full_bar_contact_pixels(gap, x, y), color)
                actual = detector.detect(frame)
                self.assertIsNotNone(actual)
                self.assertEqual((actual.x, actual.width, actual.entry_y,
                                  actual.tip_y, actual.bar_bottom_y, actual.gap_px),
                                 (x, 34, y + 4, y + 4 + gap, y + 150, gap))
                self.assertIs(detector.previous, actual)

    def test_full_bar_contact_is_acquired_without_history_on_bright_courts(self):
        source = self.full_bar_contact_pixels(0)
        for color in ((80, 80, 80), (220, 220, 220), (20, 120, 190)):
            with self.subTest(background=color):
                frame = self.on_court_background(source, color)
                actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(frame)
                self.assertIsNotNone(actual)
                self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y, actual.gap_px),
                                 (184, 184, 330, 0))

    def test_bright_court_distractors_cannot_replace_an_acquired_full_bar(self):
        source = self.full_bar_contact_pixels(20)
        outline_only = source.copy()
        outline_only[np.all(outline_only == 235, axis=2)] = 22
        missing_top = source.copy()
        missing_top[175:197, 295:340] = 12
        missing_notch = source.copy()
        missing_notch[330:360, 295:340] = 12
        rectangle = np.full_like(source, 12)
        cv2.rectangle(rectangle, (300, 180), (333, 351), (190, 190, 190), 2)
        rectangle[215:337, 308:326] = 235
        negatives = (("outline_only", outline_only), ("missing_top", missing_top),
                     ("missing_notch", missing_notch), ("rectangle", rectangle),
                     ("blank", np.full_like(source, 12)))
        for color in ((160, 160, 160), (20, 120, 190)):
            for name, invalid in negatives:
                with self.subTest(background=color, case=name):
                    frame = self.on_court_background(invalid, color)
                    detector = meter.MeterDetector(target="bar_top", backend="cpu")
                    self.assertIsNone(detector.detect(frame))
                    self.assertIsNotNone(detector.detect(self.on_court_background(source, color)))
                    self.assertIsNone(detector.detect(frame))
                    self.assertIsNone(detector.previous)

    def test_full_bar_top_is_green_independent_in_saved_source_frames(self):
        directory = ROOT / "artifacts/green-meter/live-trace-01-frames"
        if not directory.exists():
            self.skipTest("optional source capture frames are not in this checkout")
        for number, expected_top, expected_bottom in ((481, 529, 676), (648, 512, 659), (829, 471, 618)):
            source = cv2.imread(str(directory / f"frame-{number:08d}.jpg"))
            self.assertIsNotNone(source)
            original = source.copy()
            source.setflags(write=False)
            actual = meter.MeterDetector(target="bar_top").detect(source)
            self.assertIsNotNone(actual)
            self.assertEqual(actual.target_kind, "bar_top")
            self.assertAlmostEqual(actual.entry_y, expected_top, delta=1)
            self.assertAlmostEqual(actual.bar_bottom_y, expected_bottom, delta=1)
            erased = source.copy()
            green = cv2.inRange(cv2.cvtColor(erased, cv2.COLOR_BGR2HSV), meter.GREEN_LOW, meter.GREEN_HIGH)
            erased[green > 0] = 22  # Edited offline fixture, not a new live frame.
            no_green = meter.MeterDetector(target="bar_top").detect(erased)
            self.assertIsNotNone(no_green)
            self.assertEqual((no_green.entry_y, no_green.tip_y, no_green.bar_bottom_y),
                             (actual.entry_y, actual.tip_y, actual.bar_bottom_y))
            np.testing.assert_array_equal(source, original)

    def test_full_bar_moving_fill_reaches_measured_top_at_all_pixel_parities(self):
        for dx, dy in ((0, 0), (1, 0), (0, 1), (1, 1)):
            detector = meter.MeterDetector(target="bar_top")
            for index, gap in enumerate((30, 20, 10, 5, 2, 1, 0)):
                x, y = 300 + dx + index * 3, 220 + dy - index * 2
                with self.subTest(dx=dx, dy=dy, gap=gap):
                    frame = self.full_bar_contact_pixels(gap, x, y)
                    actual = detector.detect(frame)
                    self.assertIsNotNone(actual)
                    self.assertEqual(actual.entry_y, y + 4)
                    self.assertEqual(actual.gap_px, gap)
                    self.assertEqual(actual.bar_bottom_y, y + 150)
                    if gap == 0:
                        # Fresh global discovery must also tolerate contact.
                        self.assertEqual(meter.MeterDetector(target="bar_top").detect(frame).gap_px, 0)

    def test_full_bar_search_cutoff_preserves_boundary_geometry_and_source_pixels(self):
        for y in (176, 180):
            with self.subTest(y=y):
                frame = self.full_bar_contact_pixels(20, y=y)
                original = frame.copy()
                frame.setflags(write=False)
                actual = meter.MeterDetector(target="bar_top", backend="cpu").detect(frame)
                self.assertIsNotNone(actual)
                self.assertEqual((actual.x, actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                 (300, y + 4, y + 24, y + 150))
                np.testing.assert_array_equal(frame, original)
        self.assertIsNone(meter.MeterDetector(target="bar_top", backend="cpu").detect(
            self.full_bar_contact_pixels(20, y=5)))

    def test_full_bar_above_cutoff_does_not_make_lower_meter_ambiguous(self):
        shape = (720, 960, 3)
        upper = self.full_bar_contact_pixels(20, x=250, y=40, shape=shape)
        lower = self.full_bar_contact_pixels(10, x=650, y=260, shape=shape)
        detector = meter.MeterDetector(target="bar_top", backend="cpu")
        self.assertIsNone(detector.detect(upper))
        actual = detector.detect(np.maximum(upper, lower))
        self.assertIsNotNone(actual)
        self.assertEqual((actual.x, actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                         (650, 264, 274, 410))

    def test_full_bar_crossing_search_cutoff_loses_tracking_and_reacquires(self):
        detector = meter.MeterDetector(target="bar_top", backend="cpu", diagnostics=True)
        for y in (188, 180):
            with self.subTest(y=y):
                actual = detector.detect(self.full_bar_contact_pixels(20, y=y))
                self.assertIsNotNone(actual)
                self.assertEqual(actual.entry_y, y + 4)
        self.assertEqual(detector.last_debug["search"], "local")
        self.assertIsNone(detector.detect(self.full_bar_contact_pixels(20, y=175)))
        self.assertIsNone(detector.previous)
        actual = detector.detect(self.full_bar_contact_pixels(20, y=188))
        self.assertIsNotNone(actual)
        self.assertEqual(actual.entry_y, 192)
        self.assertEqual(detector.last_debug["search"], "global")

    def test_full_bar_outline_is_not_fill_and_unseen_endpoints_are_rejected(self):
        source = self.full_bar_contact_pixels(20)
        outline_only = source.copy()
        outline_only[np.all(outline_only == 235, axis=2)] = 22
        missing_top = source.copy()
        missing_top[175:197, 295:340] = 12
        missing_notch = source.copy()
        missing_notch[330:360, 295:340] = 12
        rectangle = np.full_like(source, 12)
        cv2.rectangle(rectangle, (300, 180), (333, 351), (190, 190, 190), 2)
        rectangle[215:337, 308:326] = 235
        for frame in (outline_only, missing_top, missing_notch, rectangle,
                      source[184:, :, :], source[:344, :, :]):
            self.assertIsNone(meter.MeterDetector(target="bar_top").detect(frame))

    def test_two_complete_bars_remain_ambiguous(self):
        first = self.full_bar_contact_pixels(20, x=250)
        second = self.full_bar_contact_pixels(0, x=650)
        self.assertIsNone(meter.MeterDetector(target="bar_top").detect(np.maximum(first, second)))

    def test_full_bar_rejects_saved_idle_and_busy_court_scenes(self):
        files = [ROOT / f"artifacts/green-meter/live-trace-01-frames/frame-{number:08d}.jpg"
                 for number in (1, 604, 780)]
        files.append(ROOT / "artifacts/cv-optimize/captured.png")
        present = [path for path in files if path.exists()]
        if not present:
            self.skipTest("optional captured backgrounds are not in this checkout")
        for path in present:
            with self.subTest(path=path.name):
                self.assertIsNone(meter.MeterDetector(target="bar_top").detect(cv2.imread(str(path))))

    @staticmethod
    def thin_pixels(height=1, width=15, gap=20, x=900, y=500,
                    shape=(1080, 1920, 3), green=(22, 255, 22)):
        frame = np.zeros(shape, np.uint8)
        frame[y:y + height, x:x + width] = green
        white_width = max(2, width // 2)
        left = x + (width - white_width) // 2
        tip = y + height - 1 + gap
        frame[tip:min(shape[0], y + max(70, width * 5)), left:left + white_width] = 255
        return frame

    def test_thin_caps_survive_every_pixel_parity_and_actual_contact(self):
        for height in range(1, 8):
            for width in (5, 10, 15, 30):
                for dx, dy in ((0, 0), (0, 1), (1, 0), (1, 1)):
                    for gap in (20, 0):
                        with self.subTest(height=height, width=width, xParity=dx, yParity=dy, gap=gap):
                            frame = self.thin_pixels(height, width, gap, 900 + dx, 500 + dy)
                            actual = meter.MeterDetector().detect(frame)
                            self.assertIsNotNone(actual)
                            self.assertEqual(actual.gap_px, gap)
                            self.assertEqual(actual.entry_y, 500 + dy + height - 1)

    def test_thin_caps_at_odd_frame_and_refinement_boundaries(self):
        shape = (1081, 1921, 3)
        for x in (0, 1, 1905, 1906):
            for gap in (20, 0):
                with self.subTest(x=x, gap=gap):
                    frame = self.thin_pixels(1, 15, gap, x, 1000, shape)
                    result = meter.MeterDetector().detect(frame)
                    self.assertIsNotNone(result)
                    self.assertEqual(result.gap_px, gap)
    def test_compressed_antialiased_thin_caps_keep_a_supported_boundary(self):
        for height in (1, 2, 3, 7):
            for y in (500, 501):
                for quality in (70, 90):
                    with self.subTest(height=height, y=y, quality=quality):
                        # A desaturated single row can lose its green signal
                        # entirely under chroma subsampling. Nominal 1-row and
                        # antialiased 2+ row fixtures retain measurable green.
                        green = (22, 255, 22) if height == 1 else (65, 210, 75)
                        frame = self.thin_pixels(height, 30, 20, 900, y, green=green)
                        okay, encoded = cv2.imencode(".jpg", frame, [cv2.IMWRITE_JPEG_QUALITY, quality])
                        self.assertTrue(okay)
                        compressed = cv2.imdecode(encoded, cv2.IMREAD_COLOR)
                        actual = meter.MeterDetector().detect(compressed)
                        self.assertIsNotNone(actual)
                        self.assertAlmostEqual(actual.gap_px, 20, delta=3)

    def test_neighboring_white_bridge_cannot_hide_an_ordinary_cap(self):
        frame = pixels(gap=21)
        frame[180:195, 330:390] = (22, 255, 22)
        frame[180:195, 315:330] = 255
        actual = meter.MeterDetector().detect(frame)
        self.assertIsNotNone(actual)
        self.assertEqual((actual.x, actual.y, actual.width), (300, 180, 15))
        self.assertEqual(actual.gap_px, 21)

    def test_thin_green_noise_hud_and_unaligned_white_do_not_become_meters(self):
        green_only = self.thin_pixels()
        green_only[520:] = 0
        white_only = self.thin_pixels()
        white_only[500, 900:915] = 0
        horizontal = green_only.copy()
        horizontal[520:523, 850:970] = 255
        offcenter = green_only.copy()
        offcenter[520:590, 914:921] = 255
        short_stroke = green_only.copy()
        short_stroke[520:538, 904:911] = 255
        speckles = white_only.copy()
        speckles[500, 900:915:2] = (22, 255, 22)
        separated = white_only.copy()
        separated[500, 900:904] = (22, 255, 22)
        separated[500, 911:915] = (22, 255, 22)
        hud = np.zeros_like(green_only)
        cv2.putText(hud, "GREEN 100", (100, 220), cv2.FONT_HERSHEY_SIMPLEX, 1.5, (22, 255, 22), 2)
        for index, frame in enumerate((green_only, white_only, horizontal, offcenter, short_stroke, speckles, separated, hud)):
            with self.subTest(case=index):
                self.assertIsNone(meter.MeterDetector().detect(frame))

    def test_two_matching_thin_meters_remain_ambiguous(self):
        frame = np.maximum(self.thin_pixels(x=600), self.thin_pixels(x=1200))
        self.assertIsNone(meter.MeterDetector().detect(frame))

    def test_intact_and_white_split_thin_meters_remain_ambiguous(self):
        frame = np.maximum(self.thin_pixels(x=600, gap=20), self.thin_pixels(x=1200, gap=0))
        self.assertIsNone(meter.MeterDetector().detect(frame))

    def test_nominal_and_compressed_meter_colors_keep_contact_geometry(self):
        for green, white in (((22, 255, 22), (255, 255, 255)),
                             ((65, 210, 75), (235, 245, 250))):
            source = pixels(gap=20)
            source[180:195, 300:315] = green
            source[214:290, 304:311] = white
            okay, encoded = cv2.imencode(".jpg", source, [cv2.IMWRITE_JPEG_QUALITY, 70])
            self.assertTrue(okay)
            compressed = cv2.imdecode(encoded, cv2.IMREAD_COLOR)
            self.assertFalse(np.array_equal(source[180:195, 300:315],
                                            compressed[180:195, 300:315]))
            for frame in (source, compressed):
                with self.subTest(green=green, compressed=frame is compressed):
                    actual = meter.MeterDetector().detect(frame)
                    self.assertIsNotNone(actual)
                    self.assertAlmostEqual(actual.gap_px, 20, delta=2)

    def test_supplied_crops_have_opposite_contact_states(self):
        first = ROOT / "greenbar/Screenshot 2026-09-07 191028.png"
        second = ROOT / "greenbar/Screenshot 2026-09-07 191110.png"
        if not first.exists() or not second.exists():
            self.skipTest("optional user reference crops are not in this checkout")
        before = meter.MeterDetector().detect(cv2.imread(str(first)))
        touching = meter.MeterDetector().detect(cv2.imread(str(second)))
        self.assertIsNotNone(before)
        self.assertIsNotNone(touching)
        self.assertGreater(before.gap_px, 0)
        self.assertLess(touching.gap_px, 0)

    def test_translated_cap_tracks_relative_fill_progress(self):
        detector = meter.MeterDetector()
        for index, gap in enumerate((30, 25, 19, 14, 8, 2, -2)):
            with self.subTest(gap=gap):
                actual = detector.detect(pixels(gap, x=300 + 4 * index, y=180 - 2 * index))
                self.assertIsNotNone(actual)
                self.assertAlmostEqual(actual.gap_px, gap, delta=1)
                self.assertAlmostEqual(actual.x, 300 + 4 * index, delta=1)

    def test_blank_green_hud_horizontal_and_misaligned_white_are_rejected(self):
        blank = np.zeros((540, 960, 3), np.uint8)
        green_only = blank.copy()
        green_only[200:215, 400:415] = (45, 220, 45)
        horizontal = green_only.copy()
        horizontal[220:227, 401:470] = 240
        offcenter = green_only.copy()
        offcenter[220:300, 418:425] = 240
        green_text = blank.copy()
        cv2.putText(green_text, "GREEN 100", (100, 220), cv2.FONT_HERSHEY_SIMPLEX,
                    1.5, (40, 230, 40), 2)
        for frame in (blank, green_only, horizontal, offcenter, green_text):
            self.assertIsNone(meter.MeterDetector().detect(frame))

    def test_two_matching_meters_are_ambiguous(self):
        frame = pixels(x=250)
        second = pixels(x=650)
        frame = np.maximum(frame, second)
        self.assertIsNone(meter.MeterDetector().detect(frame))

    def test_supplied_crop_embedded_in_1080p_keeps_source_pixels(self):
        source = ROOT / "greenbar/Screenshot 2026-09-07 191028.png"
        if not source.exists():
            self.skipTest("optional user reference crop is not in this checkout")
        patch = cv2.imread(str(source))
        frame = np.zeros((1080, 1920, 3), np.uint8)
        frame[430:430 + patch.shape[0], 811:811 + patch.shape[1]] = patch
        original = frame.copy()
        frame.setflags(write=False)
        result = meter.MeterDetector().detect(frame)
        self.assertIsNotNone(result)
        self.assertEqual(result.x, 811 + 24)
        np.testing.assert_array_equal(frame, original)


class PlannerTests(unittest.TestCase):
    def test_observed_contact_releases_once_per_cycle(self):
        planner = meter.ReleasePlanner()
        decisions = [planner.update(observation(gap), 1000 + i * 16.7, i + 1)
                     for i, gap in enumerate((20, 15, 10, 5, 0, -2, -3))]
        self.assertTrue(all(d.active and not d.release for d in decisions[:4]))
        self.assertTrue(all(d.release and d.remaining_delay_ms == 0 for d in decisions[4:]))
        self.assertEqual(len({d.cycle for d in decisions}), 1)

    def test_positive_delay_schedules_only_after_observed_contact(self):
        planner = meter.ReleasePlanner(40)
        results = [planner.update(observation(gap), i * 20, i + 1)
                   for i, gap in enumerate((30, 20, 10, 0, -2, -3))]
        self.assertFalse(any(result.release for result in results[:3]))
        self.assertEqual([result.remaining_delay_ms for result in results[3:]], [40, 20, 0])
        self.assertTrue(all(result.release for result in results[3:]))

    def test_negative_delay_does_not_postpone_an_accepted_deadline(self):
        planner = meter.ReleasePlanner(-20)
        first = [planner.update(observation(gap), i * 20, i + 1)
                 for i, gap in enumerate((40, 30, 20))]
        self.assertFalse(first[0].release)
        self.assertFalse(first[1].release)
        self.assertTrue(first[2].release)
        self.assertEqual(first[2].remaining_delay_ms, 20)
        self.assertAlmostEqual(first[2].speed_px_per_ms, 0.5)
        self.assertAlmostEqual(first[2].time_to_contact_ms, 40)
        # A slower new observation must not push the accepted timer back.
        next_frame = planner.update(observation(16), 50, 4)
        self.assertTrue(next_frame.release)
        self.assertEqual(next_frame.remaining_delay_ms, 10)

    def test_accelerating_fill_can_advance_a_pending_early_release(self):
        planner = meter.ReleasePlanner(-20)
        for index, gap in enumerate((40, 30, 20), 1):
            planner.update(observation(gap), (index - 1) * 20, index)
        prior_deadline = planner.deadline
        result = planner.update(observation(11), 50, 4)
        self.assertTrue(result.release)
        self.assertLess(planner.deadline, prior_deadline)
        self.assertLess(result.remaining_delay_ms, 10)
        self.assertGreaterEqual(result.remaining_delay_ms, 0)

    def test_stationary_pixel_jitter_cannot_arm_an_early_release(self):
        random = np.random.default_rng(314159)
        for width in (15, 30):
            for mean_gap in (4, 6, 20, 80):
                for delay in (-20, -90, -150):
                    for _ in range(10):
                        planner = meter.ReleasePlanner(delay)
                        for index, jitter in enumerate(random.integers(-2, 3, 40), 1):
                            sample = meter.Observation(100, 100, width, 100,
                                                       115 + mean_gap + int(jitter), 115, 0.95)
                            result = planner.update(sample, index * 16.7, index)
                            self.assertFalse(result.release, (width, mean_gap, delay, index))

    def test_no_release_when_first_seen_at_contact_or_stationary(self):
        for gaps in ((-2, -2, -3, -4, -5), (20, 20, 20, 20, 20), (0, 0, 0, 0, 0)):
            planner = meter.ReleasePlanner(-150)
            for i, gap in enumerate(gaps):
                self.assertFalse(planner.update(observation(gap), i * 20, i + 1).release)

    def test_player_movement_does_not_look_like_fill_velocity(self):
        planner = meter.ReleasePlanner(-100)
        for i in range(8):
            # Cap and white tip move together: relative gap never changes.
            result = planner.update(observation(20, x=100 + i * 3, y=100 - i * 3), i * 17, i + 1)
            self.assertFalse(result.release)

    def test_loss_cancels_pending_and_reacquisition_has_new_id(self):
        planner = meter.ReleasePlanner(100)
        results = [planner.update(observation(gap), i * 20, i + 1)
                   for i, gap in enumerate((30, 20, 10, 0))]
        self.assertTrue(results[-1].release)
        missed = planner.update(None, 80, 5)
        self.assertFalse(missed.active)
        self.assertFalse(missed.release)
        recovered = planner.update(observation(-2), 100, 6)
        self.assertNotEqual(recovered.cycle, results[-1].cycle)
        self.assertFalse(recovered.release)

    def test_stale_gap_cannot_finish_old_delay(self):
        planner = meter.ReleasePlanner(100)
        for i, gap in enumerate((30, 20, 10, 0)):
            last = planner.update(observation(gap), i * 20, i + 1)
        self.assertTrue(last.release)
        recovered = planner.update(observation(-2), 400, 5)
        self.assertFalse(recovered.release)
        self.assertNotEqual(last.cycle, recovered.cycle)

    def test_reversal_explicitly_cancels_predicted_timer(self):
        planner = meter.ReleasePlanner(-20)
        for i, gap in enumerate((60, 50, 40)):
            scheduled = planner.update(observation(gap), i * 20, i + 1)
        self.assertTrue(scheduled.release)
        self.assertGreater(scheduled.remaining_delay_ms, 0)
        reversed_fill = planner.update(observation(50), 60, 4)
        self.assertFalse(reversed_fill.active)
        self.assertFalse(reversed_fill.release)
        self.assertNotEqual(scheduled.cycle, reversed_fill.cycle)

    def test_duplicate_timestamp_does_not_invent_velocity(self):
        planner = meter.ReleasePlanner(-150)
        for seq, gap in enumerate((20, 10, 0), start=1):
            self.assertFalse(planner.update(observation(gap), 1000, seq).release)

    def test_replay_does_not_advance_state(self):
        planner = meter.ReleasePlanner(-100)
        planner.update(observation(30), 0, 1)
        planner.update(observation(20), 20, 2)
        replay = planner.update(observation(0), 40, 2)
        self.assertFalse(replay.active)
        self.assertFalse(replay.release)

    def test_new_location_requires_new_progress_history(self):
        planner = meter.ReleasePlanner(-20)
        planner.update(observation(40), 0, 1)
        planner.update(observation(30), 20, 2)
        old_cycle = planner.cycle
        result = planner.update(observation(0, x=500), 40, 3)
        self.assertNotEqual(result.cycle, old_cycle)
        self.assertFalse(result.release)

    def test_delay_bounds(self):
        for invalid in (-351, 251, float("nan"), float("inf")):
            with self.assertRaises(ValueError):
                meter.ReleasePlanner(invalid)
        for valid in (-350, -220, -150, 0, 250):
            self.assertEqual(meter.ReleasePlanner(valid).delay_ms, valid)


class ReplayTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("apollo_meter_replay_test", ROOT / "tools/cv/replay_meter_trace.py")
        cls.replay = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.replay)

    @staticmethod
    def frame(sequence, fraction, span=160, target="bar_top", elapsed_ms=None):
        top = 100
        observed = {"x": 200, "y": top, "width": 30, "height": span,
                    "tip_y": top + fraction * span, "entry_y": top, "score": 0.95}
        if target is not None:
            observed["target_kind"] = target
            if target == "bar_top":
                observed["bar_bottom_y"] = top + span
        return {"event": "frame", "sequence": sequence,
                "captured_ns": 1_000_000_000 + int(((sequence - 1) * 20 if elapsed_ms is None else elapsed_ms) * 1_000_000),
                "observation": observed}

    def test_bar_contact_uses_fractional_gap_when_camera_zoom_changes_span(self):
        frames = [self.frame(1, 0.05, 100), self.frame(2, -0.05, 200)]
        index, observed_ns, interpolated_ns = self.replay.contact(frames)
        self.assertEqual((index, observed_ns), (1, 1_020_000_000))
        self.assertAlmostEqual(interpolated_ns, 1_010_000_000, delta=1)
        self.assertEqual(self.replay.gap(frames[0]), 5)  # Pixel reporting is unchanged.

    def test_legacy_green_entry_keeps_pixel_interpolation_and_default_target(self):
        for target in (None, "green_entry"):
            with self.subTest(target=target):
                frames = [self.frame(1, 0.05, 100, target), self.frame(2, -0.05, 200, target)]
                _, _, interpolated_ns = self.replay.contact(frames)
                self.assertAlmostEqual(interpolated_ns, 1_000_000_000 + 20_000_000 / 3, delta=1)
        mixed_spelling = [self.frame(1, 0.1, target=None), self.frame(2, -0.1, target="green_entry")]
        self.assertEqual(len(self.replay.windows(mixed_spelling)), 1)

    def test_target_changes_split_windows_and_never_create_cross_target_contact(self):
        frames = [self.frame(11, 0.2, target="green_entry"), self.frame(13, -0.1), self.frame(14, -0.2)]
        windows = self.replay.windows(frames)
        self.assertEqual([[row["sequence"] for row in window] for window in windows], [[11], [13, 14]])
        self.assertIs(windows[0][0], frames[0])
        self.assertIs(windows[1][0], frames[1])
        self.assertEqual(self.replay.contact(frames), (None, None, None))

    def test_absent_observations_and_75ms_gaps_keep_existing_window_boundaries(self):
        frames = [self.frame(1, 0.2), self.frame(4, 0.1, elapsed_ms=74),
                  self.frame(8, 0.05, elapsed_ms=149),
                  {"sequence": 10, "captured_ns": 1_170_000_000, "observation": None},
                  self.frame(12, -0.05, elapsed_ms=180)]
        windows = self.replay.windows(frames)
        self.assertEqual([[row["sequence"] for row in window] for window in windows], [[1, 4], [8], [12]])

    def test_full_bar_replay_matches_complete_observation_planner_timing(self):
        frames = [self.frame(index, fraction, span) for index, (fraction, span) in
                  enumerate(((0.6, 200), (0.5, 180), (0.4, 160), (0.3, 140)), 1)]
        result = self.replay.replay(meter, frames, -20)
        planner = meter.ReleasePlanner(-20)
        for frame, recorded in zip(frames, result["frames"]):
            decision = planner.update(meter.Observation(**frame["observation"]),
                                      frame["captured_ns"] / 1_000_000, frame["sequence"])
            self.assertEqual((recorded["active"], recorded["release"], recorded["cycle"], recorded["remainingMs"]),
                             (decision.active, decision.release, decision.cycle, decision.remaining_delay_ms))
        self.assertEqual(result["frames"][2]["remainingMs"], 60)
        self.assertEqual(result["unarmedReleasePacketCount"], 0)

    def test_trace_rejects_missing_nonfinite_and_reversed_bar_endpoints(self):
        with tempfile.TemporaryDirectory(prefix="apollo-replay-tests-") as directory:
            path = Path(directory) / "trace.jsonl"
            for bottom in (None, 100, 99, float("nan"), float("inf"), "160", True):
                with self.subTest(bottom=bottom):
                    frame = self.frame(1, 0.2)
                    frame["observation"]["bar_bottom_y"] = bottom
                    path.write_text(json.dumps({"event": "trace_started"}) + "\n" + json.dumps(frame) + "\n",
                                    encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "bar endpoints"):
                        self.replay.load_trace(path)


class BarPlanningTests(unittest.TestCase):
    @staticmethod
    def bar(fraction, span=160, x=100, y=100):
        return meter.Observation(x, y, 30, span, y + fraction * span, y, 0.95,
                                 target_kind="bar_top", bar_bottom_y=y + span)

    def tearDown(self):
        meter.close()

    def test_default_targets_full_bar_and_unknown_mode_is_rejected(self):
        meter.configure({})
        self.assertEqual(meter._detector.target, "bar_top")
        with self.assertRaises(ValueError):
            meter.configure({"target": "unknown"})
        self.assertEqual(meter._detector.target, "bar_top")

    def test_camera_zoom_and_translation_cannot_arm_stationary_fill(self):
        planner = meter.ReleasePlanner(-110)
        for index, span in enumerate((180, 175, 170, 165, 160, 155, 150), 1):
            result = planner.update(self.bar(0.4, span, x=100 + index * 3, y=100 - index * 2),
                                    index * 17, index)
            self.assertFalse(result.release)
            self.assertFalse(planner.armed)

    def test_speed_and_distance_use_relative_fill_during_zoom(self):
        planner = meter.ReleasePlanner(-20)
        for index, (fraction, span) in enumerate(((0.6, 200), (0.5, 180), (0.4, 160)), 1):
            result = planner.update(self.bar(fraction, span), (index - 1) * 20, index)
        self.assertTrue(result.release)
        self.assertAlmostEqual(result.gap_px, 64)
        self.assertAlmostEqual(result.speed_px_per_ms, 0.8)
        self.assertAlmostEqual(result.time_to_contact_ms, 80)
        self.assertEqual(result.remaining_delay_ms, 60)

    def test_target_change_cancels_previous_history_and_countdown(self):
        planner = meter.ReleasePlanner(-20)
        for index, gap in enumerate((60, 50, 40), 1):
            result = planner.update(observation(gap), index * 20, index)
        self.assertTrue(result.release)
        old_cycle = planner.cycle
        result = planner.update(self.bar(0.2), 80, 4)
        self.assertNotEqual(result.cycle, old_cycle)
        self.assertFalse(result.release)
        self.assertEqual(len(planner.history), 1)

    def test_missing_endpoint_cancels_without_inventing_a_frame_sequence(self):
        planner = meter.ReleasePlanner(-20)
        for index, fraction in enumerate((0.6, 0.5, 0.4), 1):
            result = planner.update(self.bar(fraction), index * 20, index)
        self.assertTrue(result.release)
        incomplete = meter.Observation(100, 100, 30, 160, 120, 100, 0.95, target_kind="bar_top")
        result = planner.update(incomplete, 80, 4)
        self.assertFalse(result.active)
        self.assertIsNone(planner.deadline)
        self.assertEqual(planner.last_sequence, 4)
        recovered = planner.update(self.bar(0.2), 100, 5)
        self.assertFalse(recovered.release)
        self.assertEqual(len(planner.history), 1)


class LiveTimingTests(unittest.TestCase):
    def test_idle_update_applies_without_restarting_planner(self):
        planner = meter.ReleasePlanner(20)
        planner.update(None, 1000, 1)
        planner.update_delay(-90)
        self.assertEqual(planner.delay_ms, -90)
        self.assertEqual(planner.last_sequence, 1)
        self.assertIsNone(planner.pending_delay_ms)

    def test_acquired_shot_keeps_its_offset_until_next_meter(self):
        planner = meter.ReleasePlanner(20)
        planner.update(observation(30), 1000, 1)
        cycle = planner.cycle
        planner.update_delay(-90)
        for index, gap in enumerate((20, 10, 0), 2):
            decision = planner.update(observation(gap), 980 + index * 20, index)
        self.assertEqual(planner.delay_ms, 20)
        self.assertEqual(decision.cycle, cycle)
        self.assertTrue(decision.release)
        self.assertEqual(decision.remaining_delay_ms, 20)
        planner.update(None, 1080, 5)
        planner.update(observation(40), 1100, 6)
        self.assertEqual(planner.delay_ms, -90)
        self.assertIsNone(planner.pending_delay_ms)
        self.assertNotEqual(planner.cycle, cycle)

    def test_latest_pending_change_wins_and_committed_timer_is_unchanged(self):
        planner = meter.ReleasePlanner(100)
        for index, gap in enumerate((30, 20, 10, 0), 1):
            planner.update(observation(gap), index * 20, index)
        deadline = planner.deadline
        for delay in (-90, 40, -20):
            planner.update_delay(delay)
        continued = planner.update(observation(-2), 100, 5)
        self.assertEqual(planner.deadline, deadline)
        self.assertEqual(continued.remaining_delay_ms, 80)
        self.assertEqual(planner.pending_delay_ms, -20)
        planner.update(None, 120, 6)
        planner.update(observation(30), 140, 7)
        self.assertEqual(planner.delay_ms, -20)

    def test_invalid_update_preserves_the_active_and_pending_timing(self):
        planner = meter.ReleasePlanner(20)
        planner.update(observation(30), 1000, 1)
        planner.update_delay(-40)
        for value in (-351, 251, float("nan"), float("inf")):
            with self.assertRaises(ValueError):
                planner.update_delay(value)
            self.assertEqual(planner.delay_ms, 20)
            self.assertEqual(planner.pending_delay_ms, -40)
            self.assertEqual(planner.last_sequence, 1)

    def test_script_update_keeps_sender_session_and_progress_history(self):
        configure_legacy({"delay_ms": 20})
        first = meter.process(pixels(40), held_context(1, 1000))
        meter.process(pixels(30), held_context(2, 1020))
        planner, detector = meter._planner, meter._detector
        history = list(planner.history)
        meter.update_settings({"delay_ms": -90})
        self.assertIs(meter._planner, planner)
        self.assertIs(meter._detector, detector)
        self.assertEqual(list(planner.history), history)
        third = meter.process(pixels(20), held_context(3, 1040))
        self.assertEqual(first.feedback[8:12], third.feedback[8:12])
        self.assertEqual(struct.unpack(">I", third.feedback[12:16])[0], 3)
        self.assertEqual(third.feedback[5], 1)
        self.assertEqual(planner.delay_ms, 20)
        self.assertEqual(planner.pending_delay_ms, -90)
        meter.close()


class FeedbackTests(unittest.TestCase):
    def test_exact_endian_contract_and_checksum(self):
        decision = meter.Decision(True, True, 0x1234, remaining_delay_ms=80)
        packet = meter.encode_feedback(decision, 0x11223344, 0x01020304)
        self.assertEqual(len(packet), 24)
        self.assertEqual(packet[:8], b"APMG\x01\x03\x00\x18")
        self.assertEqual(packet[8:20], bytes.fromhex("112233440102030412340050"))
        self.assertEqual(struct.unpack(">H", packet[20:22])[0], 75)
        self.assertEqual(struct.unpack(">H", packet[22:])[0], sum(packet[:22]))

    def test_neutral_packet_clears_shot_and_timer(self):
        packet = meter.encode_feedback(meter.Decision(False, True, 300, remaining_delay_ms=80), 1, 1)
        self.assertEqual(packet[5], 0)
        self.assertEqual(packet[16:20], b"\0\0\0\0")

    def test_invalid_wire_values_are_rejected(self):
        for session, sequence, ttl in ((0, 1, 75), (1, 0, 75), (1, 1, 151), (1, 1, 0)):
            with self.assertRaises(ValueError):
                meter.encode_feedback(meter.Decision(), session, sequence, ttl)
        with self.assertRaises(ValueError):
            meter.encode_feedback(meter.Decision(True, True, 1, remaining_delay_ms=1001), 1, 1)

    def test_script_marks_detection_on_preview_copy_and_keeps_initial_neutral(self):
        configure_legacy({"delay_ms": -20})
        frame = pixels()
        original = frame.copy()
        frame.setflags(write=False)
        first = meter.process(frame, held_context(1, 1000))
        self.assertEqual(first.preview.shape, original.shape)
        self.assertEqual(first.preview.dtype, original.dtype)
        self.assertFalse(np.array_equal(first.preview, original))
        np.testing.assert_array_equal(frame, original)
        self.assertEqual(first.feedback[5], 0)
        second = meter.process(frame, held_context(2, 1017))
        self.assertEqual(second.feedback[5], 1)

    def test_high_resolution_source_clock_overrides_coarse_timestamp(self):
        configure_legacy({"delay_ms": -20})
        for i, gap in enumerate((40, 30, 20)):
            context = held_context(i + 1, 1000, captured_ns=1_000_000_000 + i * 20_000_000)
            result = meter.process(pixels(gap), context)
        self.assertEqual(result.feedback[5], 3)
        self.assertEqual(struct.unpack(">H", result.feedback[18:20])[0], 20)


def outlined_bar_pixels(gap=20, x=300, y=180, width=34, height=172, shape=(540, 960, 3)):
    """Independent no-green fixture: measured ribbon proportions, invented pixels."""
    frame = np.full(shape, 12, np.uint8)
    mid = (width - 1) / 2
    shoulder = int(round(mid))
    ribbon = np.array(((int(round(mid)), 0), (width - 1, shoulder),
                       (width - 1, height - 1), (int(round(mid)), height - 1 - shoulder),
                       (0, height - 1), (0, shoulder)), np.int32)
    patch_image = np.full((height, width, 3), 22, np.uint8)
    shape_mask = np.zeros((height, width), np.uint8)
    cv2.fillPoly(shape_mask, [ribbon], 255)
    inner = cv2.erode(shape_mask, np.ones((7, 7), np.uint8), borderType=cv2.BORDER_CONSTANT, borderValue=0)
    rows, columns = np.indices((height, width))
    fill_bottom = height - 22 + np.abs(columns - mid)
    white = ((columns >= 8) & (columns < width - 8) & (rows >= 4 + gap)
             & (rows <= fill_bottom) & (inner > 0))
    patch_image[white] = 235
    cv2.polylines(patch_image, [ribbon], True, (190, 190, 190), 2)
    frame[y:y + height, x:x + width] = patch_image
    return frame


def transparent_bar_pixels(gap=20, x=300, y=220):
    """Invented transparent ribbon: gray border is darker than the wood behind it."""
    opaque = outlined_bar_pixels(gap, x=x, y=y)
    rows, columns = np.indices(opaque.shape[:2])
    texture = ((columns // 7 + rows // 19) % 3 * 7).astype(np.uint8)
    frame = np.empty_like(opaque)
    for channel, base in enumerate((60, 120, 180)):
        frame[:, :, channel] = base + texture
    frame[np.all(opaque == 190, axis=2)] = 110
    frame[np.all(opaque == 235, axis=2)] = 235
    return frame


class FullBarProcessTests(unittest.TestCase):
    def setUp(self):
        meter.configure({"delay_ms": -20, "meter_backend": "cpu"})

    def tearDown(self):
        meter.close()

    def test_transparent_meter_schedules_early_without_waiting_for_contact(self):
        for delay, step, last_gap, scheduled_index, remaining in (
                (-150, 10, 70, 2, 50), (-220, 5, 55, 10, 60), (-350, 5, 85, 3, 70)):
            with self.subTest(delay=delay):
                meter.configure({"meter_backend": "cpu", "delay_ms": delay})
                decisions = []
                for index, gap in enumerate(range(120, last_gap - 1, -step), 1):
                    frame = transparent_bar_pixels(gap, x=300 + index * 2, y=220 - index)
                    result = meter.process(frame, held_context(index, 1000 + index * 20))
                    self.assertIsNotNone(meter._detector.previous)
                    decisions.append(meter.last_decision)
                self.assertEqual(len({d.cycle for d in decisions}), 1)
                for gap, decision in zip(range(120, last_gap - 1, -step), decisions):
                    # Avoid making a floating-point fit's exact 80 ms boundary
                    # part of the contract; earlier forecasts must stay neutral.
                    if gap / (step / 20) + delay > 81:
                        self.assertFalse(decision.release)
                self.assertTrue(decisions[scheduled_index].release)
                self.assertAlmostEqual(decisions[scheduled_index].remaining_delay_ms, remaining, delta=1)
                self.assertTrue(decisions[-1].release)
                self.assertEqual(decisions[-1].remaining_delay_ms, 0)
                self.assertEqual(result.feedback[5], 3)
                self.assertEqual(decisions[-1].gap_px, last_gap)

    def test_skipping_preview_still_processes_and_clean_preview_reuses_capture(self):
        frame = outlined_bar_pixels(40)
        frame.setflags(write=False)
        held = held_context(1, 1020)
        with patch.object(meter, "_draw_detection") as draw:
            result = meter.process(frame, Context(1, 1020, {}, held.captured_ns, held.controller, False))
            draw.assert_not_called()
        self.assertIsNotNone(meter._detector.previous)
        self.assertIsNone(result.preview)
        self.assertTrue(result.feedback)
        clean = meter.process(frame, Context(2, 1040, {}, 1_040_000_000))
        self.assertIs(clean.preview, frame)

    def test_outline_follows_current_meter_and_clears_on_loss_or_release(self):
        for index, (x, y) in enumerate(((300, 220), (320, 215)), 1):
            frame = outlined_bar_pixels(40, x=x, y=y)
            original = frame.copy()
            frame.setflags(write=False)
            result = meter.process(frame, held_context(index, 1000 + index * 20))
            self.assertIsNotNone(meter._detector.previous)
            np.testing.assert_array_equal(frame, original)
            changed_y, changed_x = np.nonzero(np.any(result.preview != original, axis=2))
            self.assertGreater(len(changed_x), 0)
            self.assertGreaterEqual(changed_x.min(), x - 6)
            self.assertLessEqual(changed_x.max(), x + 40)
            self.assertGreaterEqual(changed_y.min(), y - 3)
            self.assertLessEqual(changed_y.max(), y + 180)
        missing = np.zeros_like(frame)
        result = meter.process(missing, held_context(3, 1060))
        np.testing.assert_array_equal(result.preview, missing)
        self.assertEqual(result.feedback[5], 0)
        meter.process(frame, held_context(4, 1080))
        released = meter.process(frame, Context(5, 1100, {}, 1_100_000_000))
        np.testing.assert_array_equal(released.preview, frame)
        self.assertEqual(released.feedback[5], 0)

    def test_zero_and_positive_delay_forecast_actual_fixture_contact(self):
        for offset in (0, 40):
            with self.subTest(offset=offset):
                meter.configure({"delay_ms": offset})
                results = []
                for index, gap in enumerate((30, 20, 10, 0, 0, 0), 1):
                    frame = DetectionTests.full_bar_contact_pixels(gap, x=300 + index * 2, y=220 - index)
                    results.append(meter.process(frame, held_context(index, 1000 + index * 20)))
                self.assertEqual([result.feedback[5] for result in results], [0, 1, 3, 3, 3, 3])
                self.assertEqual(struct.unpack(">H", results[2].feedback[18:20])[0], 20+offset)
                delays = [struct.unpack(">H", result.feedback[18:20])[0] for result in results[3:]]
                self.assertEqual(delays, [max(0, offset - index * 20) for index in range(3)])

    def test_no_green_moving_bar_predicts_release_and_release_cancels_it(self):
        cycles = []
        for index, gap in enumerate((60, 50, 40), 1):
            frame = outlined_bar_pixels(gap, x=300 + index * 3, y=220 - index * 2)
            result = meter.process(frame, held_context(index, 1000 + index * 20))
            self.assertIsNotNone(meter._detector.previous)
            self.assertEqual(meter._detector.previous.target_kind, "bar_top")
            cycles.append(meter._planner.cycle)
        self.assertEqual(len(set(cycles)), 1)
        self.assertEqual(result.feedback[5], 3)
        self.assertGreater(meter.last_decision.remaining_delay_ms, 0)
        self.assertLessEqual(meter.last_decision.remaining_delay_ms, 80)
        self.assertGreater(meter.last_decision.speed_px_per_ms, 0)
        released = meter.process(frame, Context(4, 1080, {}, 1_080_000_000))
        self.assertEqual(released.feedback[5], 0)
        self.assertIsNone(meter._detector.previous)
        self.assertIsNone(meter._planner.deadline)
        repressed = meter.process(frame, held_context(5, 1100, generation=2))
        self.assertEqual(repressed.feedback[5], 1)
        self.assertFalse(meter.last_decision.release)
        self.assertNotEqual(meter._planner.cycle, cycles[-1])

    def test_missing_bar_cancels_a_no_green_prediction(self):
        for index, gap in enumerate((60, 50, 40), 1):
            result = meter.process(outlined_bar_pixels(gap), held_context(index, 1000 + index * 20))
        self.assertEqual(result.feedback[5], 3)
        missing = meter.process(np.zeros((540, 960, 3), np.uint8), held_context(4, 1080))
        self.assertEqual(missing.feedback[5], 0)
        self.assertIsNone(meter._planner.deadline)

    def test_bright_court_missing_endpoint_cancels_a_pending_prediction(self):
        for index, (gap, color) in enumerate(((60, (80, 80, 80)),
                                             (50, (160, 160, 160)),
                                             (40, (20, 120, 190))), 1):
            frame = DetectionTests.on_court_background(outlined_bar_pixels(gap), color)
            result = meter.process(frame, held_context(index, 1000 + index * 20))
        self.assertEqual(result.feedback[5], 3)
        self.assertGreater(meter.last_decision.remaining_delay_ms, 0)
        missing_top = outlined_bar_pixels(30)
        missing_top[175:197, 295:340] = 12
        missing_top = DetectionTests.on_court_background(missing_top, (220, 220, 220))
        result = meter.process(missing_top, held_context(4, 1080))
        self.assertEqual(result.feedback[5], 0)
        self.assertIsNone(meter._planner.deadline)
        self.assertIsNone(meter._detector.previous)

    def test_stationary_full_bar_outline_is_not_a_rising_fill(self):
        for index in range(1, 9):
            frame = outlined_bar_pixels(30, x=300 + index * 2, y=220 - index)
            colors = ((80, 80, 80), (220, 220, 220), (30, 160, 70))
            frame = DetectionTests.on_court_background(frame, colors[index % len(colors)])
            result = meter.process(frame, held_context(index, 1000 + index * 20))
            self.assertFalse(meter.last_decision.release)
            self.assertIn(result.feedback[5], (0, 1))
        self.assertTrue(meter.last_decision.active)


class PhysicalSquareTests(unittest.TestCase):
    def setUp(self):
        configure_legacy({"delay_ms": -20})

    def tearDown(self):
        meter.close()

    def test_thin_moving_tip_reaches_contact_without_losing_the_shot(self):
        for cap_height in (1, 2, 3, 7):
            with self.subTest(cap_height=cap_height):
                configure_legacy({"delay_ms": 0})
                results, cycles = [], []
                for index, gap in enumerate((30, 20, 10, 0), 1):
                    frame = np.zeros((540, 960, 3), np.uint8)
                    x, y = 300 + index * 3, 180 - index
                    frame[y:y + cap_height, x:x + 15] = (45, 220, 45)
                    entry = y + cap_height - 1
                    # White obscures the cap's center at exact contact. The
                    # remaining green edges must keep the same meter identity.
                    frame[entry + gap:y + 110, x + 4:x + 11] = (235, 235, 235)
                    results.append(meter.process(frame, held_context(index, 1000 + index * 20)))
                    cycles.append(meter._planner.cycle)
                self.assertEqual([result.feedback[5] for result in results], [0, 1, 1, 3])
                self.assertEqual(len(set(cycles)), 1)
                self.assertEqual(meter.last_decision.gap_px, 0)

    def test_idle_never_searches_pixels_and_still_previews(self):
        frame = pixels()
        with patch.object(meter._detector, "detect", side_effect=AssertionError("Idle must not search")):
            for index in range(3):
                result = meter.process(frame, Context(index + 1, 1000 + index * 17, {}))
                self.assertEqual(result.feedback[5], 0)
                np.testing.assert_array_equal(result.preview, frame)

    def test_release_cancels_old_timer_and_same_visible_meter_restarts_on_repress(self):
        for index, gap in enumerate((60, 50, 40), 1):
            scheduled = meter.process(pixels(gap), held_context(index, 1000 + index * 20))
        self.assertEqual(scheduled.feedback[5], 3)
        old_cycle, session = meter._planner.cycle, scheduled.feedback[8:12]
        released = meter.process(pixels(30), Context(4, 1080, {}, 1_080_000_000))
        self.assertEqual(released.feedback[5], 0)
        self.assertIsNone(meter._planner.deadline)
        next_shot = meter.process(pixels(20), held_context(5, 1100, generation=2))
        self.assertEqual(next_shot.feedback[5], 1)
        self.assertNotEqual(meter._planner.cycle, old_cycle)
        self.assertEqual(next_shot.feedback[8:12], session)
        self.assertEqual(len(meter._planner.history), 1)

    def test_coalesced_release_repress_cannot_inherit_speed_or_timing(self):
        for index, gap in enumerate((60, 50, 40), 1):
            meter.process(pixels(gap), held_context(index, 1000 + index * 20))
        old_cycle = meter._planner.cycle
        meter.update_settings({"delay_ms": -90})
        result = meter.process(pixels(30), held_context(4, 1080, generation=2))
        self.assertEqual(result.feedback[5], 1)
        self.assertNotEqual(meter._planner.cycle, old_cycle)
        self.assertEqual(meter._planner.delay_ms, -90)
        self.assertFalse(meter._planner.armed)
        self.assertIsNone(meter._planner.deadline)

    def test_stale_disconnected_up_and_prepress_frames_never_search(self):
        now = time.perf_counter_ns()
        cases = (
            ControllerState(1, now - 75_000_000, 1, 1, True, True, True),
            ControllerState(1, now, 1, 1, False, False, False),
            ControllerState(1, now, 0, 1, True, True, False),
            ControllerState(1, now, now + 1, 1, True, True, True),
            ControllerState(1, now, 1, 1, True, False, False),
        )
        with patch.object(meter._detector, "detect", side_effect=AssertionError("Unusable input must not search")):
            for index, controller in enumerate(cases, 1):
                result = meter.process(pixels(), Context(index, 1000 + index * 17, {}, now, controller))
                self.assertEqual(result.feedback[5], 0)

    def test_expired_snapshot_after_processing_delay_starts_new_history(self):
        for index, gap in enumerate((60, 50, 40), 1):
            meter.process(pixels(gap), held_context(index, 1000 + index * 20))
        old_cycle = meter._planner.cycle
        now = time.perf_counter_ns()
        expired = ControllerState(4, now - 76_000_000, 1, 1, True, True, True)
        result = meter.process(pixels(30), Context(4, 1080, {}, 1_080_000_000, expired))
        self.assertEqual(result.feedback[5], 0)
        # Even if an older caller reused the generation, freshness loss reset history.
        recovered = meter.process(pixels(20), held_context(5, 1100))
        self.assertEqual(recovered.feedback[5], 1)
        self.assertNotEqual(meter._planner.cycle, old_cycle)


class TraceTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.path = Path(self.directory.name) / "meter-trace.jsonl"

    def tearDown(self):
        meter.close()
        self.directory.cleanup()

    def records(self):
        return [json.loads(line) for line in self.path.read_text().splitlines()]

    def test_full_bar_trace_preserves_measured_endpoints_and_target(self):
        meter.configure({"trace_path": str(self.path), "delay_ms": -20})
        for index, gap in enumerate((60, 50, 40), 1):
            meter.process(outlined_bar_pixels(gap), held_context(index, 1000 + index * 20))
        meter.close()
        records = self.records()
        self.assertEqual(records[0]["target"], "bar_top")
        frames = [row for row in records if row["event"] == "frame"]
        self.assertEqual([row["feedback_flags"] for row in frames], [0, 1, 3])
        observed = frames[-1]["observation"]
        self.assertEqual(observed["target_kind"], "bar_top")
        self.assertGreater(observed["bar_bottom_y"], observed["entry_y"])
        self.assertGreater(frames[-1]["decision"]["speed_px_per_ms"], 0)

    def test_disabled_by_default_and_never_changes_preview(self):
        configure_legacy({"delay_ms": -20})
        self.assertIsNone(meter._trace)
        self.assertFalse(meter._detector.diagnostics)
        ordinary_previews = [meter.process(pixels(gap), held_context(index + 1, 1000 + index * 20)).preview
                             for index, gap in enumerate((40, 30, 20))]
        configure_legacy({"trace_path": str(self.path), "delay_ms": -20})
        for index, gap in enumerate((40, 30, 20)):
            frame = pixels(gap)
            original = frame.copy()
            frame.setflags(write=False)
            result = meter.process(frame, held_context(index + 1, 1000 + index * 20, {},
                                                  1_000_000_000 + index * 20_000_000))
            np.testing.assert_array_equal(frame, original)
            np.testing.assert_array_equal(result.preview, ordinary_previews[index])
        meter.close()
        records = self.records()
        self.assertEqual(records[0]["event"], "trace_started")
        self.assertEqual(records[-1]["event"], "trace_stopped")
        frames = [record for record in records if record["event"] == "frame"]
        self.assertEqual(len(frames), 3)
        self.assertEqual([record["feedback_flags"] for record in frames], [0, 1, 3])
        self.assertEqual(frames[-1]["observation"]["gap_px"], 20)
        self.assertEqual(frames[-1]["decision"]["reason"], "release scheduled")
        self.assertEqual(frames[-1]["captured_ns"], 1_040_000_000)
        self.assertGreater(frames[-1]["detector"]["validated_candidates"], 0)
        self.assertFalse(self.path.with_name("meter-trace-frames").exists())

    def test_exclusive_creation_preserves_existing_file(self):
        self.path.write_text("existing evidence\n")
        with self.assertRaises(FileExistsError):
            configure_legacy({"trace_path": str(self.path)})
        self.assertEqual(self.path.read_text(), "existing evidence\n")

    def test_frame_limit_stops_only_trace_not_processing(self):
        configure_legacy({"trace_path": str(self.path), "trace_maxframes": 3})
        for index in range(7):
            result = meter.process(pixels(), held_context(index + 1, 1000 + index * 17))
            self.assertIsNotNone(result.preview)
            self.assertEqual(len(result.feedback), 24)
        self.assertIsNone(meter._trace)
        records = self.records()
        self.assertEqual(records[-1]["processed_frames"], 3)
        self.assertEqual(records[-1]["reason"], "limit reached")
        self.assertEqual(sum(record["event"] == "frame" for record in records), 3)

    def test_time_limit_uses_wall_clock_and_closes_file(self):
        configure_legacy({"trace_path": str(self.path), "trace_seconds": 1})
        trace = meter._trace
        trace.started_ns -= 2_000_000_000
        meter.process(pixels(), Context(1, 1000, {}))
        self.assertTrue(trace.file.closed)
        self.assertIsNone(meter._trace)
        self.assertEqual(self.records()[-1]["processed_frames"], 0)

    def test_settings_reject_unbounded_values_and_relative_paths(self):
        for extra in ({"trace_seconds": 121}, {"trace_seconds": float("nan")},
                      {"trace_maxframes": 7201}, {"trace_maxframes": True},
                      {"trace_images": "yes"}, {"trace_shots_only": "yes"}, {"trace_path": "relative.jsonl"}):
            settings = {"trace_path": str(self.path), **extra}
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                configure_legacy(settings)
        self.assertFalse(self.path.exists())

    def test_image_snapshots_are_explicit_and_bounded(self):
        trace = meter.BoundedTrace({"trace_path": str(self.path), "trace_images": True})
        frame = np.zeros((32, 48, 3), np.uint8)
        detector = meter.MeterDetector(diagnostics=True)
        try:
            for index in range(20):
                decision = meter.Decision(True, False, index + 1)
                trace.record(frame, Context(index + 1, 1000 + index * 17, {}),
                             None, decision, meter.encode_feedback(decision, 1, index + 1), detector, 0.1,
                             0, None)
        finally:
            trace.close()
        snapshots = list(self.path.with_name("meter-trace-frames").glob("*.jpg"))
        self.assertEqual(len(snapshots), 12)
        self.assertEqual(cv2.imread(str(snapshots[0])).shape, frame.shape)
        self.assertEqual(self.records()[-1]["images"], 12)

    def test_shot_snapshots_include_misses_without_spending_images_on_idle(self):
        trace = meter.BoundedTrace({"trace_path": str(self.path), "trace_images": True,
                                   "trace_shots_only": True})
        frame = np.zeros((32, 48, 3), np.uint8)
        detector = meter.MeterDetector(diagnostics=True)
        decision = meter.Decision()
        try:
            for index, held in enumerate((False, True, False, True), 1):
                with patch.object(meter.time, "perf_counter_ns", return_value=trace.started_ns+index*600_000_000):
                    context = held_context(index, index*600) if held else Context(index, index*600, {})
                    trace.record(frame, context, None, decision, meter.encode_feedback(decision, 1, index),
                                 detector, 0.1, 0, None)
        finally:
            trace.close()
        images = [row for row in self.records() if "image" in row]
        self.assertEqual([row["sequence"] for row in images], [2, 4])
        self.assertTrue(all(row["observation"] is None for row in images))


if __name__ == "__main__":
    unittest.main()
