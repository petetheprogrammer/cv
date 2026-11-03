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

    def test_moving_two_to_four_pixel_caps_remain_current_and_continuous(self):
        detector=MeterDetector(target='green_cap')
        for i in range(24):
            x,y=600-i*4,300-i//2
            frame=draw_meter(np.full((721,1281,3),180,np.uint8),x=x,y=y,gap=100-i*2)
            frame[y-2:y+12,x-2:x+18]=180
            width,height=((4,3),(2,2),(3,1),(4,2))[i%4]
            left=x+7-width//2
            frame[y:y+height,left:left+width]=(22,255,22)
            result=detector.detect(frame)
            self.assertIsNotNone(result,f'frame {i}, tiny cap {width}x{height}')
            self.assertEqual(result.entry_y,y)
            self.assertEqual(result.tip_y,y+100-i*2)
            self.assertAlmostEqual(result.center_x,x+7,delta=1)
        self.assertIsNone(detector.detect(np.full_like(frame,180)))
        self.assertIsNone(detector.previous)

    def test_fragmented_cap_is_one_meter_but_two_tiny_meters_remain_ambiguous(self):
        frame=draw_meter(np.full((720,1280,3),180,np.uint8))
        frame[298:313,595:625]=180
        frame[300:303,604:606]=(22,255,22)
        frame[300:303,609:611]=(22,255,22)
        frame[300:303,606:609]=240  # Current white source pixels bracketed by green.
        result=MeterDetector(target='green_cap').detect(frame)
        self.assertIsNotNone(result)
        self.assertEqual(result.entry_y,300)
        other=frame.copy();other[:,200:240]=frame[:,590:630]
        self.assertIsNone(MeterDetector(target='green_cap').detect(other))

    def test_tiny_green_pixels_cannot_replace_a_missing_fill_or_notch(self):
        detector=MeterDetector(target='green_cap')
        for notch in (True,False):
            frame=draw_meter(np.full((720,1280,3),180,np.uint8),notch=notch)
            frame[298:313,595:625]=180;frame[300:303,605:609]=(22,255,22)
            if notch:frame[390:470,590:630]=180
            self.assertIsNone(detector.detect(frame))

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
