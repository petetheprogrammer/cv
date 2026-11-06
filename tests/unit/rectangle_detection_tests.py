"""HUD measurements tolerate field intersections without inventing missing sides."""
from pathlib import Path
import sys
import unittest
import cv2
import numpy as np

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'scripts/cv'))
from rectangle_detection import find_rectangle


class RectangleTests(unittest.TestCase):
    hint=(.42,.36,.16,.36)

    def field_frame(self,missing=False):
        frame=np.full((1080,1920,3),32,np.uint8)
        # Different field surfaces interrupt edge contrast at a HUD upright.
        frame[485:545]=(100,145,95)
        cv2.rectangle(frame,(810,394),(1110,776),(155,155,155),6)
        frame[485:545,804:817]=(100,145,95)
        if missing:frame[390:780,804:817]=32
        return frame

    def test_split_upright_and_unequal_segment_endpoints(self):
        for size in ((1920,1080),(1280,720),(854,480)):
            with self.subTest(size=size):
                found=find_rectangle(cv2.resize(self.field_frame(),size),self.hint)
                self.assertIsNotNone(found)
                np.testing.assert_allclose(found.box,(810/1920,394/1080,300/1920,382/1080),atol=.007)

    def test_three_sides_do_not_become_a_rectangle(self):
        self.assertIsNone(find_rectangle(self.field_frame(missing=True),self.hint))

    def test_new_camera_guide_includes_top_border(self):
        frame=self.field_frame()
        self.assertIsNone(find_rectangle(frame,(.4,.52,.2,.32)))
        self.assertIsNotNone(find_rectangle(frame,self.hint))

    def test_existing_real_hud_and_hidden_frames(self):
        fixtures=Path(__file__).resolve().parents[1]/'fixtures'
        hint=(.458,.561,.0813,.1962)
        for name in ('swing-zone-visible.jpg','swing-zone-joined-edges.jpg'):
            frame=cv2.imread(str(fixtures/name))
            for size in ((1920,1080),(1280,720),(854,480)):
                with self.subTest(name=name,size=size):
                    found=find_rectangle(cv2.resize(frame,size),hint)
                    self.assertIsNotNone(found)
                    np.testing.assert_allclose(np.array(found.box)*[1920,1080,1920,1080],[886,609,148,198],atol=9)
        for name in ('swing-zone-pitch.jpg','swing-zone-hidden.jpg'):
            self.assertIsNone(find_rectangle(cv2.imread(str(fixtures/name)),hint))

    def test_competing_hud_sized_rectangles_are_ambiguous(self):
        frame=np.zeros((1080,1920,3),np.uint8)
        for left in (830,990):cv2.rectangle(frame,(left,630),(left+100,790),(155,155,155),3)
        self.assertIsNone(find_rectangle(frame,(.458,.561,.0813,.1962)))


if __name__=='__main__':unittest.main()
