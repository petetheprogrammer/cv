"""Offline full-bar motion contracts; no video capture or controller output.

These observations describe invented, analytically known trajectories. They
verify prediction mechanics, not real game latency or green-shot accuracy.
Legacy green-entry timing remains covered by green_meter_tests.py.
"""
import importlib.util
import math
from pathlib import Path
import sys
import unittest


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
spec = importlib.util.spec_from_file_location(
    "apollo_meter_prediction_test", ROOT / "scripts/cv/green_meter.py")
meter = importlib.util.module_from_spec(spec)
sys.modules[spec.name] = meter
spec.loader.exec_module(meter)


def bar(gap, *, x=100, top=100, span=200, scale=1.0):
    """Gap/span are unscaled source coordinates before camera zoom."""
    return meter.Observation(x, top, 30 * scale, 220 * scale,
                             top + gap * scale, top, 0.95, "bar_top",
                             top + span * scale)


class FullBarPredictionTests(unittest.TestCase):
    def test_zero_offset_predicts_top_before_the_contact_frame(self):
        planner = meter.ReleasePlanner(0)
        decisions = [planner.update(bar(100 - 0.5 * t), t, index + 1)
                     for index, t in enumerate(range(0, 121, 20))]
        self.assertTrue(all(not item.release for item in decisions[:-1]))
        predicted = decisions[-1]
        self.assertTrue(predicted.release)
        self.assertGreater(predicted.gap_px, 0)
        self.assertAlmostEqual(predicted.time_to_contact_ms, 80, delta=1)
        self.assertAlmostEqual(predicted.remaining_delay_ms, 80, delta=1)
        self.assertAlmostEqual(planner.deadline, 200, delta=1)

    def test_positive_offset_predicts_and_stays_anchored_across_contact(self):
        planner = meter.ReleasePlanner(40)
        for index, t in enumerate(range(0, 161, 20)):
            decision = planner.update(bar(100 - 0.5 * t), t, index + 1)
        self.assertTrue(decision.release)
        self.assertGreater(decision.gap_px, 0)
        self.assertAlmostEqual(decision.remaining_delay_ms, 80, delta=1)
        self.assertAlmostEqual(planner.deadline, 240, delta=1)
        for index, t in enumerate((180, 200, 220, 240), 10):
            with self.subTest(timestamp=t):
                decision = planner.update(bar(max(0, 100 - 0.5 * t)), t, index)
                self.assertTrue(decision.release)
                self.assertAlmostEqual(planner.deadline, 240, delta=1)
                self.assertAlmostEqual(decision.remaining_delay_ms, 240 - t, delta=1)

    def test_translation_and_zoom_preserve_time_to_the_full_bar_top(self):
        fixed, moving = meter.ReleasePlanner(0), meter.ReleasePlanner(0)
        for index, t in enumerate(range(0, 121, 20)):
            fixed_result = fixed.update(bar(100 - 0.5 * t), t, index + 1)
            moving_result = moving.update(
                bar(100 - 0.5 * t, x=100 + index * 4,
                    top=100 - index * 3, scale=1 + index * 0.05), t, index + 1)
        self.assertTrue(fixed_result.release)
        self.assertTrue(moving_result.release)
        self.assertAlmostEqual(moving.deadline, fixed.deadline, delta=1)
        self.assertAlmostEqual(moving_result.time_to_contact_ms,
                               fixed_result.time_to_contact_ms, delta=1)

    def test_valid_deceleration_can_correct_a_future_deadline_later(self):
        planner = meter.ReleasePlanner(-20)
        for index, gap in enumerate((60, 50, 40)):
            first = planner.update(bar(gap), index * 20, index + 1)
        self.assertTrue(first.release)
        accepted = planner.deadline
        slowed = planner.update(bar(34), 60, 4)
        self.assertTrue(slowed.release)
        self.assertEqual(slowed.cycle, first.cycle)
        self.assertGreater(planner.deadline, accepted)
        self.assertGreater(slowed.remaining_delay_ms, 0)
        self.assertLessEqual(slowed.remaining_delay_ms, 80)

    def test_observed_stall_or_reversal_cancels_before_the_pending_deadline(self):
        for changed_gaps in ((40, 40), (55, 55)):
            with self.subTest(changed_gaps=changed_gaps):
                planner = meter.ReleasePlanner(0)
                for index, gap in enumerate((60, 50, 40)):
                    scheduled = planner.update(bar(gap), index * 20, index + 1)
                self.assertTrue(scheduled.release)
                previous_deadline = planner.deadline
                for index, gap in enumerate(changed_gaps, 3):
                    decision = planner.update(bar(gap), index * 20, index + 1)
                self.assertLess(80, previous_deadline)
                self.assertFalse(decision.release)
                self.assertIsNone(planner.deadline)
                recovered = planner.update(bar(30), 100, 6)
                self.assertFalse(recovered.release)

    def test_completed_release_is_latched_during_the_same_visible_cycle(self):
        planner = meter.ReleasePlanner(-20)
        for index, t in enumerate(range(0, 101, 20)):
            decision = planner.update(bar(60 - 0.5 * t), t, index + 1)
        self.assertTrue(decision.release)
        self.assertEqual(decision.remaining_delay_ms, 0)
        released_cycle = decision.cycle
        changed = planner.update(bar(90), 120, 7)
        self.assertEqual(changed.cycle, released_cycle)
        self.assertTrue(changed.release)
        self.assertEqual(changed.remaining_delay_ms, 0)

    def test_timer_elapsed_between_frames_cannot_be_postponed_by_a_late_reversal(self):
        planner = meter.ReleasePlanner(-20)
        for index, t in enumerate((0, 20, 40, 60, 80)):
            scheduled = planner.update(bar(60 - 0.5 * t), t, index + 1)
        self.assertTrue(scheduled.release)
        self.assertAlmostEqual(planner.deadline, 100, delta=1)
        # No observation was delivered at the actual countdown deadline.
        # The source remains fresh; later pixels cannot undo a device release.
        overdue = planner.update(bar(90), 110, 6)
        self.assertEqual(overdue.cycle, scheduled.cycle)
        self.assertTrue(overdue.release)
        self.assertEqual(overdue.remaining_delay_ms, 0)

    def test_missing_frame_cancels_zero_offset_prediction_and_retires_its_cycle(self):
        planner = meter.ReleasePlanner(0)
        for index, t in enumerate((0, 20, 40)):
            scheduled = planner.update(bar(60 - 0.5 * t), t, index + 1)
        self.assertTrue(scheduled.release)
        missing = planner.update(None, 60, 4)
        self.assertFalse(missing.active)
        self.assertFalse(missing.release)
        self.assertIsNone(planner.deadline)
        recovered = planner.update(bar(20), 80, 5)
        self.assertNotEqual(recovered.cycle, scheduled.cycle)
        self.assertFalse(recovered.release)
        self.assertFalse(planner.armed)

    def test_120fps_observed_plateau_cancels_while_timer_is_still_future(self):
        planner = meter.ReleasePlanner(-40)
        for index in range(13):
            timestamp = index * 1000 / 120
            scheduled = planner.update(bar(100 - 0.5 * timestamp), timestamp, index + 1)
        self.assertTrue(scheduled.release)
        deadline_before_stall = planner.deadline
        self.assertAlmostEqual(deadline_before_stall, 160, delta=1)
        # Several real source times show the same fractional fill, before
        # the already-issued deadline. A stale slope must not retain it.
        for index in range(13, 17):
            timestamp = index * 1000 / 120
            self.assertLess(timestamp, deadline_before_stall)
            decision = planner.update(bar(50), timestamp, index + 1)
        self.assertFalse(decision.release)
        self.assertIsNone(planner.deadline)

    def test_slow_rising_fill_arms_at_120fps_with_enough_elapsed_motion(self):
        planner = meter.ReleasePlanner(0)
        for index in range(25):
            timestamp = index * 1000 / 120
            decision = planner.update(bar(100 - 0.1 * timestamp), timestamp, index + 1)
        self.assertTrue(planner.armed)
        self.assertFalse(decision.release)
        self.assertAlmostEqual(decision.speed_px_per_ms, 0.1, delta=0.015)

    def test_supported_acceleration_improves_over_lagging_linear_forecast(self):
        # gap(t)=120-.15*t-.0015*t^2 has an analytic positive contact root.
        # The previous latest-five linear fit at t=160 predicts 112.94 ms;
        # actual remaining time for this invented trajectory is 77.23 ms.
        contact = (-0.15 + math.sqrt(0.15 ** 2 + 4 * 0.0015 * 120)) / (2 * 0.0015)
        planner = meter.ReleasePlanner(-20)
        for index, t in enumerate(range(0, 161, 20)):
            gap = 120 - 0.15 * t - 0.0015 * t * t
            decision = planner.update(bar(gap), t, index + 1)
        linear_speed = 0.15 + 2 * 0.0015 * 120
        linear_forecast = gap / linear_speed
        true_remaining = contact - 160
        self.assertGreater(abs(linear_forecast - true_remaining), 20)
        self.assertIsNotNone(decision.time_to_contact_ms)
        self.assertLess(abs(decision.time_to_contact_ms - true_remaining), 15)
        self.assertTrue(decision.release)
        self.assertGreater(decision.remaining_delay_ms, 0)
        self.assertLessEqual(decision.remaining_delay_ms, 80)
        self.assertAlmostEqual(planner.deadline, contact - 20, delta=15)

    def test_recorded_small_endpoint_jitter_does_not_invent_a_stall(self):
        # Actual source observations, generation62 / sequences22510..22518,
        # live-shots-01.jsonl. Only translation is removed. Captured time,
        # tip-to-top distance and independently measured span are preserved.
        points = ((0.0, 128, 145), (19.6058, 124, 145), (32.8573, 119, 144),
                  (49.5185, 114, 144), (66.4131, 110, 145), (82.6431, 105, 144),
                  (102.1653, 100, 144), (115.7818, 95, 144), (133.4731, 90, 145))
        planner = meter.ReleasePlanner(0)
        for index, (timestamp, gap, span) in enumerate(points, 1):
            sample = meter.Observation(100, 100, 34, 168, 100 + gap, 100,
                                       0.95, "bar_top", 100 + span)
            result = planner.update(sample, timestamp, index)
            self.assertTrue(result.active)
            self.assertEqual(result.cycle, 1, (index, result))
        self.assertTrue(planner.armed)
        self.assertGreater(result.speed_px_per_ms, 0.2)

    def test_well_supported_deceleration_cancels_an_unreachable_contact(self):
        # Invented smooth gap=100-t+.004*t^2. Fill speed stays positive until
        # t=125, but then stops 37.5px short of the target. Strong curvature
        # is observable before that stall, unlike subpixel trace jitter.
        planner = meter.ReleasePlanner(0)
        for index, timestamp in enumerate((0, 20, 40, 60)):
            gap = 100 - timestamp + 0.004 * timestamp * timestamp
            scheduled = planner.update(bar(gap), timestamp, index + 1)
        self.assertTrue(scheduled.release)
        previous_deadline = planner.deadline
        self.assertGreater(previous_deadline, 80)
        cancelled = planner.update(bar(100 - 80 + 0.004 * 80 * 80), 80, 5)
        self.assertFalse(cancelled.release)
        self.assertIsNone(planner.deadline)
        self.assertNotEqual(cancelled.cycle, scheduled.cycle)

    def test_recorded_continuing_fill_keeps_its_precontact_countdown(self):
        # Actual generation66 / sequences23159..23171. The original predictor
        # canceled at gap18 despite uninterrupted rising fill, then could only
        # re-arm on the contact frame. This is an observation replay, not a
        # claim about the resulting game's timing or physical USB actuation.
        points = ((0.0, 63, 145), (17.9063, 57, 145), (34.1721, 51, 145),
                  (54.2307, 44, 144), (67.5565, 39, 145), (82.8999, 30, 144),
                  (100.3874, 24, 145), (117.3611, 18, 145), (137.1081, 11, 145),
                  (150.5069, 5, 145), (166.7548, 0, 145),
                  (184.3265, 6, 145), (200.1661, 13, 145))
        planner = meter.ReleasePlanner(0)
        decisions = []
        for index, (timestamp, gap, span) in enumerate(points, 1):
            sample = meter.Observation(100, 100, 34, 168, 100 + gap, 100,
                                       0.95, "bar_top", 100 + span)
            decisions.append(planner.update(sample, timestamp, index))
        self.assertTrue(decisions[6].release)
        self.assertGreater(decisions[6].remaining_delay_ms, 0)
        for result in decisions[7:]:
            self.assertEqual(result.cycle, decisions[6].cycle)
            self.assertTrue(result.release)
        self.assertGreater(decisions[7].remaining_delay_ms, 0)
        self.assertEqual(decisions[-1].remaining_delay_ms, 0)


class ReleasePointTests(unittest.TestCase):
    def test_calibrated_fill_predicts_a_nearer_measured_point_at_every_scale(self):
        for scale in (.7, 1., 1.5):
            planner = meter.ReleasePlanner(0, release_percent=40)
            for index, t in enumerate(range(0, 81, 20), 1):
                decision = planner.update(bar(190-.5*t, scale=scale,
                    top=100-index*2, x=100+index*3), t, index)
            self.assertTrue(decision.release)
            self.assertAlmostEqual(planner.deadline, 140, delta=1)
            self.assertAlmostEqual(decision.remaining_delay_ms, 60, delta=1)

    def test_release_point_change_waits_for_a_new_hold(self):
        planner = meter.ReleasePlanner(0)
        for i, t in enumerate((0, 20, 40), 1):
            planner.update(bar(190-.5*t), t, i)
        planner.update_release_percent(30)
        planner.update_release_percent(40)
        current = planner.update(bar(160), 60, 4)
        self.assertFalse(current.release)
        self.assertEqual(planner.release_percent, 100)
        planner.reset_tracking()
        for i, t in enumerate((80, 100, 120, 140), 5):
            current = planner.update(bar(190-.5*(t-80)), t, i)
        self.assertEqual(planner.release_percent, 40)
        self.assertTrue(current.release)
        self.assertAlmostEqual(planner.deadline, 220, delta=1)

    def test_loss_stationary_fill_and_bad_values_cannot_schedule_release(self):
        planner = meter.ReleasePlanner(0, release_percent=40)
        for i, t in enumerate((0, 20, 40, 60), 1):
            self.assertFalse(planner.update(bar(160), t, i).release)
        planner.update(bar(140), 80, 5)
        planner.update(bar(130), 100, 6)
        self.assertTrue(planner.update(bar(120), 120, 7).release)
        self.assertFalse(planner.update(None, 130, 8).release)
        self.assertIsNone(planner.deadline)
        for value in (9.9, 100.1, float('nan'), float('inf')):
            with self.subTest(value=value), self.assertRaises(ValueError):
                planner.update_release_percent(value)


if __name__ == "__main__":
    unittest.main()
