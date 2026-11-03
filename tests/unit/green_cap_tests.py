"""Invented pixel fixtures for visible cap/notch measurement; no device I/O."""
from pathlib import Path
import sys
import unittest
import cv2
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'python'))
from apollo_cv.meter_detection import MeterDetector


def draw_meter(frame, x=600, y=300, gap=100, notch=True):
    cv2.fillPoly(frame, [np.array([[x,y+7],[x+7,y],[x+14,y+7]],np.int32)], (22,255,22))
    end=y+145
    points=[[x-2,y+gap],[x+16,y+gap],[x+16,end+8],[x+7,end if notch else end+8],[x-2,end+8]]
    cv2.fillPoly(frame,[np.array(points,np.int32)],(240,240,240))
    return frame


class GreenCapTests(unittest.TestCase):
    def test_transparent_gray_court_cannot_move_the_measured_white_tip(self):
        detector=MeterDetector(target='green_cap')
        for gray in (120,175,205):
            for gap in (120,100,80):
                frame=draw_meter(np.full((720,1280,3),gray,np.uint8),gap=gap)
                original=frame.copy();frame.setflags(write=False)
                result=detector.detect(frame)
                self.assertIsNotNone(result)
                self.assertEqual(result.target_kind,'green_cap')
                self.assertEqual(result.entry_y,300)
                self.assertEqual(result.tip_y,300+gap)
                self.assertAlmostEqual(result.bar_bottom_y,445,delta=1)
                self.assertLessEqual(result.y+result.height,frame.shape[0])
                self.assertLessEqual(result.x+result.width,frame.shape[1])
                np.testing.assert_array_equal(frame,original)

    def test_current_pixels_are_required_after_motion_and_disappearance(self):
        detector=MeterDetector(target='green_cap')
        for x,y in ((600,300),(630,310),(610,305)):
            result=detector.detect(draw_meter(np.full((720,1280,3),180,np.uint8),x,y))
            self.assertIsNotNone(result)
            self.assertAlmostEqual(result.center_x,x+7,delta=1)
            self.assertEqual(result.entry_y,y)
        self.assertIsNone(detector.detect(np.full((720,1280,3),180,np.uint8)))
        self.assertIsNone(detector.previous)

    def test_tiny_green_window_does_not_shrink_the_fill_search(self):
        detector=MeterDetector(target='green_cap')
        for window_width,window_height in ((5,1),(7,2),(15,8)):
            frame=draw_meter(np.full((720,1280,3),180,np.uint8))
            frame[295:315,590:630]=180
            left=607-window_width//2
            frame[300:300+window_height,left:left+window_width]=(22,255,22)
            result=detector.detect(frame)
            self.assertIsNotNone(result)
            self.assertEqual(result.tip_y,400)
            self.assertAlmostEqual(result.bar_bottom_y,445,delta=1)
            self.assertLessEqual(result.y+result.height,frame.shape[0])

    def test_two_meters_unnotched_fill_hidden_cap_and_clipping_are_rejected(self):
        detector=MeterDetector(target='green_cap')
        frame=np.full((720,1280,3),180,np.uint8)
        draw_meter(frame,x=400);draw_meter(frame,x=800)
        self.assertIsNone(detector.detect(frame))
        self.assertIsNone(detector.detect(draw_meter(np.full_like(frame,180),notch=False)))
        hidden=draw_meter(np.full_like(frame,180));hidden[295:315]=180
        self.assertIsNone(detector.detect(hidden))
        self.assertIsNone(detector.detect(draw_meter(np.full_like(frame,180),y=600)))
        self.assertIsNone(detector.detect(draw_meter(np.full_like(frame,180),y=100)))

    def test_automatic_processing_uses_cpu_and_a_model_cannot_change_this_mode(self):
        detector=MeterDetector(target='green_cap',backend='auto')
        self.assertIsNone(detector.cuda)
        with self.assertRaises(ValueError):MeterDetector(target='green_cap',backend='cuda')
        with self.assertRaises(ValueError):MeterDetector(target='green_cap',model_path='unused.json')


if __name__=='__main__':unittest.main()
