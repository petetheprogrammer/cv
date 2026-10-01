"""Offline decoder and fresh-pixel gating tests; stubs never drive a Titan."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
import numpy as np

ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'python'),str(ROOT/'scripts/cv')]
from apollo_cv.meter_model import decode_meter,measure_meter
import green_meter as meter


class DecoderTests(unittest.TestCase):
    def test_letterbox_maps_back_to_full_resolution_and_suppresses_duplicates(self):
        # 1920x1080 -> 640x360 centered at y=140. Real source box 600,500,642,680.
        rows=np.array([[207,336.66667,14,60,.9],[207.1,336.66667,14,60,.8]],np.float32)
        found=decode_meter(rows.T[None],640,1/3,0,140,(1080,1920),.45)
        self.assertEqual(len(found),1)
        np.testing.assert_allclose(found[0][0],[600,500,642,680],atol=.001)

    def test_bad_outputs_and_nonfinite_values_fail(self):
        for output in [np.zeros((1,6,10),np.float32),np.full((1,5,1),np.nan),np.array([[[20],[20],[10],[30],[2]]])]:
            with self.subTest(shape=output.shape),self.assertRaises(ValueError):
                decode_meter(output,640,1,0,0,(1080,1920),.45)

    def test_top_third_clipped_and_low_confidence_boxes_are_rejected(self):
        rows=np.array([[200,200,40,180,.9],[5,600,40,180,.9],[500,600,40,180,.2]],np.float32)
        self.assertEqual(decode_meter(rows.T[None],640,1,0,0,(1080,1920),.45),[])

    def test_distinct_meters_remain_ambiguous(self):
        rows=np.array([[200,600,40,180,.9],[500,600,40,180,.8]],np.float32)
        self.assertEqual(len(decode_meter(rows.T[None],640,1,0,0,(1080,1920),.45)),2)

    def test_blank_bright_or_clipped_pixels_cannot_become_a_fill(self):
        for value in (0,80,170,255):
            frame=np.full((1080,1920,3),value,np.uint8)
            self.assertIsNone(measure_meter(frame,(600,500,642,680)))
            self.assertIsNone(measure_meter(frame,(-1,500,40,680)))


class StubLocator:
    name='test stub, no hardware inference'
    last_ms=0.
    def __init__(self,*args):
        self.calls=0;self.boxes=[(np.array([600.,500.,642.,680.]),.9)]
    def detect(self,frame):self.calls+=1;return self.boxes
    def close(self):pass


def pixels_measurement(*_):
    return dict(x=604,y=509,width=34,height=162.,tip_y=600.,entry_y=509.,bar_bottom_y=664.,score=.8,fit_score=2.)


class TrackingTests(unittest.TestCase):
    def setUp(self):
        self.factory=patch('apollo_cv.meter_model.MeterModel',StubLocator);self.factory.start();self.addCleanup(self.factory.stop)
        self.detector=meter.MeterDetector(target='bar_top',backend='cuda',model_path='test-only.json',diagnostics=True)
        self.addCleanup(self.detector.close)
        self.frame=np.zeros((1080,1920,3),np.uint8)

    def test_cached_box_requires_fresh_pixel_measurement_and_cancels_on_loss(self):
        with patch('apollo_cv.meter_model.measure_meter',side_effect=pixels_measurement) as measure:
            self.assertIsNotNone(self.detector.detect(self.frame))
            self.assertIsNotNone(self.detector.detect(self.frame))
            self.assertEqual(self.detector.model.calls,1)
            self.assertEqual(measure.call_count,2)
        self.detector.model.boxes=[]
        with patch('apollo_cv.meter_model.measure_meter',return_value=None):
            self.assertIsNone(self.detector.detect(self.frame))
        self.assertEqual(self.detector.model.calls,2)
        self.assertIsNone(self.detector.previous)
        self.assertIsNone(self.detector._model_box)

    def test_age_and_new_hold_force_a_new_model_check(self):
        with patch('apollo_cv.meter_model.measure_meter',side_effect=pixels_measurement):
            self.detector.detect(self.frame)
            self.detector._model_checked_ns-=76_000_000
            self.detector.detect(self.frame)
            self.assertEqual(self.detector.model.calls,2)
            self.detector.previous=None  # The physical-hold gate resets this.
            self.detector.detect(self.frame)
            self.assertEqual(self.detector.model.calls,3)

    def test_frame_limit_forces_revalidation(self):
        with patch('apollo_cv.meter_model.measure_meter',side_effect=pixels_measurement):
            self.detector.detect(self.frame)
            self.detector._model_track_frames=5
            self.detector.detect(self.frame)
            self.assertEqual(self.detector.model.calls,2)

    def test_two_model_candidates_never_measure_or_select_one(self):
        self.detector.model.boxes*=2
        with patch('apollo_cv.meter_model.measure_meter',side_effect=AssertionError('ambiguous candidates measured')):
            self.assertIsNone(self.detector.detect(self.frame))

    def test_cpu_choice_cannot_silently_run_the_model(self):
        with self.assertRaisesRegex(ValueError,'CUDA'):
            meter.MeterDetector(target='bar_top',backend='cpu',model_path='test-only.json')


if __name__=='__main__':unittest.main()
