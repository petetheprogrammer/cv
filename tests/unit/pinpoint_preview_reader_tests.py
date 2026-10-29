import importlib.util
import math
import json
from pathlib import Path
import unittest
import cv2
import numpy as np

spec=importlib.util.spec_from_file_location('preview_reader',Path(__file__).parents[2]/'tools/pinpoint_lab/preview_reader.py')
reader=importlib.util.module_from_spec(spec);spec.loader.exec_module(reader)

class PreviewReaderTests(unittest.TestCase):
    def frame(self, point=(0,0)):
        image=np.zeros((300,300,3),np.uint8)
        cv2.circle(image,(150,150),81,(110,110,110),2)
        cv2.line(image,(150,80),(150,220),(220,220,220),3)
        cv2.circle(image,(150,220),9,(200,255,20),3)
        cv2.circle(image,(round(150+point[0]*69.66),round(150+point[1]*69.66)),7,(255,255,255),-1)
        return image
    def test_reads_marker_not_the_line(self):
        for point in ((0,0),(0,-.8),(.4,-.4),(0,1)):
            observed=reader.Guide.marker(self.frame(point),(150,150,81))
            self.assertIsNotNone(observed)
            self.assertLess(math.dist(observed,point),.05)
    def test_missing_target_and_blank_are_invalid(self):
        image=self.frame();image[208:233,137:163]=0
        self.assertIsNone(reader.Guide.marker(image,(150,150,81)))
        self.assertIsNone(reader.Guide.marker(np.zeros_like(image),(150,150,81)))
    def test_ambiguous_markers_are_invalid(self):
        image=self.frame();cv2.circle(image,(180,120),7,(255,255,255),-1)
        self.assertIsNone(reader.Guide.marker(image,(150,150,81)))
    def test_live_hud_validates_without_relearning_its_changed_marker(self):
        guide=reader.Guide();guide.circle=(150,150,81);guide.size=(300,300)
        image=self.frame();cv2.circle(image,(150,150),9,(0,220,220),-1)
        self.assertTrue(guide.visible(image))
        self.assertEqual(json.loads(json.dumps({'valid':guide.visible(image)})),{'valid':True})
        self.assertFalse(guide.visible(np.zeros_like(image)))
        self.assertFalse(guide.visible(cv2.resize(image,(600,600))))
    @staticmethod
    def animate(learner,start=0,scale=1):
        # Neutral, draw out, return up, hold, release, endpoint dwell, reset.
        for i in range(450):
            t=i/100.
            if t<.4 or t>=4.1:y=0
            elif t<.6:y=(t-.4)/.2
            elif t<.95:y=1-2*(t-.6)/.35
            elif t<3.2:y=-1
            elif t<3.24:y=-1+2*(t-3.2)/.04
            else:y=1
            learner.offer(start+t,[0,float(np.clip(y*scale,-1,1))])
    def test_two_matching_loops_required(self):
        learner=reader.Learner();self.animate(learner);self.assertIsNone(learner.profile)
        self.animate(learner,4.5);self.assertIsNotNone(learner.profile)
        points=learner.profile['points'];self.assertEqual(points[0],[0,0,0]);self.assertGreater(points[-1][0],2700)
        self.assertLess(points[-1][0],3100) # endpoint presentation pause removed
        self.assertGreater(max(p[2] for p in points),.9);self.assertLess(min(p[2] for p in points),-.9)
    def test_changed_motion_needs_fresh_agreement(self):
        learner=reader.Learner();self.animate(learner);self.animate(learner,4.5,.5)
        self.assertIsNone(learner.profile)
    def test_loss_and_time_reversal_clear_learned_motion(self):
        for reason in ('missing','backwards','gap'):
            learner=reader.Learner();self.animate(learner);self.animate(learner,4.5)
            self.assertIsNotNone(learner.profile)
            learner.offer(8.99 if reason=='backwards' else 10,[0,0] if reason!='missing' else None)
            self.assertIsNone(learner.profile)
    def test_static_scene_never_learns(self):
        learner=reader.Learner()
        for i in range(2000):learner.offer(i/100.,[0,0])
        self.assertIsNone(learner.profile)

if __name__=='__main__':unittest.main()
