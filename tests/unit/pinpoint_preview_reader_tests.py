import importlib.util
import math
import json
from pathlib import Path
import unittest
from unittest import mock
import cv2
import numpy as np

spec=importlib.util.spec_from_file_location('preview_reader',Path(__file__).parents[2]/'tools/pinpoint_lab/preview_reader.py')
reader=importlib.util.module_from_spec(spec);spec.loader.exec_module(reader)

class PreviewReaderTests(unittest.TestCase):
    def test_reset_epoch_is_bounded_and_explicit(self):
        self.assertEqual(reader.reset_epoch('reset'),'')
        self.assertEqual(reader.reset_epoch('reset:123'),'123')
        for command in ('reset:','reset:abc','reset:123\n456','reset:'+('1'*21),'replay'):
            self.assertIsNone(reader.reset_epoch(command))
        self.assertEqual(reader.lock_epoch('lock:123'),'123')
        for command in ('lock:','lock:abc','lock:'+('1'*21),'reset:123'):
            self.assertIsNone(reader.lock_epoch(command))
    def frame(self, point=(0,0),target=(0,1)):
        image=np.zeros((300,300,3),np.uint8)
        cv2.circle(image,(150,150),81,(110,110,110),2)
        cv2.line(image,(150,80),(150,220),(220,220,220),3)
        cv2.circle(image,(round(150+target[0]*69.66),round(150+target[1]*69.66)),9,(200,255,20),3)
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
    def test_release_target_tracks_both_sides_and_vertical_change(self):
        for target in ((-.65,.76),(.65,.76),(0,.75),(0,1.1)):
            image=self.frame((.1,-.6),target)
            observed=reader.Guide.target(image,(150,150,81))
            self.assertIsNotNone(observed)
            self.assertLess(math.dist(observed,target),.03)
            self.assertIsNotNone(reader.Guide.marker(image,(150,150,81)))
    def test_two_release_targets_are_ambiguous(self):
        image=self.frame(target=(-.6,.8))
        cv2.circle(image,(192,206),9,(200,255,20),3)
        self.assertIsNone(reader.Guide.target(image,(150,150,81)))
    def test_cyan_trace_touching_ring_does_not_move_target(self):
        for dot in ((0,1),(0,-.4),(0,-1)):
            image=self.frame(dot)
            cv2.line(image,(150,80),(150,220),(200,255,20),3)
            cv2.circle(image,(round(150+dot[0]*69.66),round(150+dot[1]*69.66)),7,(255,255,255),-1)
            target=reader.Guide.target(image,(150,150,81))
            self.assertIsNotNone(target)
            self.assertLess(math.dist(target,(0,1)),.045)
    def test_bent_trace_is_not_a_second_release_ring(self):
        image=self.frame((-.3,.85))
        cv2.polylines(image,[np.array([[150,150],[110,195],[132,210]],np.int32)],False,(200,255,20),3)
        target=reader.Guide.target(image,(150,150,81))
        self.assertIsNotNone(target)
        self.assertLess(math.dist(target,(0,1)),.045)
    def test_slow_location_change_retargets_verified_drawing(self):
        learner=reader.Learner();self.animate(learner);self.animate(learner,4.5)
        self.assertIsNotNone(learner.profile)
        points=learner.profile['points']
        for i in range(12):learner.offer(9+i/100.,[0,0],[i/100.,1])
        self.assertIsNotNone(learner.profile)
        self.assertIs(learner.profile['points'],points)
        self.assertGreater(learner.profile['observedTarget'][0],.08)
        # A menu/new-pitch context destroys the retained preparation, even if
        # a plausible white point happened to be found in the same frame.
        learner.frame(9.12,[0,0],[.11,1],False)
        self.assertIsNone(learner.profile)
    def test_unverified_location_change_discards_partial_loop(self):
        learner=reader.Learner();self.animate(learner,target=[0,1])
        self.assertIsNone(learner.profile)
        self.assertTrue(learner.candidates)
        learner.offer(4.5,[0,0],[.4,.92])
        self.assertEqual(learner.candidates,[])
    def test_retargeted_profile_still_matches_following_live_loop(self):
        learner=reader.Learner();self.animate(learner,target=[0,1]);self.animate(learner,4.5,target=[0,1])
        self.animate(learner,9,target=[.6,.8])
        self.assertIsNotNone(learner.profile)
        self.assertEqual(learner.profile['observedTarget'],[.6,.8])
    def test_changed_drawing_clears_prepared_profile(self):
        learner=reader.Learner();self.animate(learner);self.animate(learner,4.5)
        self.animate(learner,9,scale=.5)
        self.assertIsNone(learner.profile)
    def test_curved_drawings_have_separate_motion_ids(self):
        ids=[]
        for variant in (1,-1):
            learner=reader.Learner()
            for i in range(900):
                t=(i%450)/100.
                if t<.4 or t>=4.1:point=[0,0]
                elif t<.6:point=[0,(t-.4)/.2]
                elif t<1.5:
                    theta=math.pi*(t-.6)/.9
                    point=[variant*.8*math.sin(theta),math.cos(theta)]
                elif t<3.2:point=[0,-1]
                elif t<3.24:point=[.6*(t-3.2)/.04,-1+1.8*(t-3.2)/.04]
                else:point=[.6,.8]
                learner.offer(i/100.,point,[.6,.8])
            self.assertIsNotNone(learner.profile)
            self.assertLess(learner.profile['holdStartMs'],learner.profile['releaseStartMs'])
            ids.append(learner.profile['motionId'])
        self.assertNotEqual(*ids)
    def test_live_hud_validates_without_relearning_its_changed_marker(self):
        guide=reader.Guide();guide.circle=(150,150,81);guide.size=(300,300)
        image=self.frame();cv2.circle(image,(150,150),9,(0,220,220),-1)
        self.assertTrue(guide.visible(image))
        self.assertEqual(json.loads(json.dumps({'valid':guide.visible(image)})),{'valid':True})
        self.assertFalse(guide.visible(np.zeros_like(image)))
        self.assertFalse(guide.visible(cv2.resize(image,(600,600))))
    @staticmethod
    def animate(learner,start=0,scale=1,target=None):
        # Neutral, draw out, return up, hold, release, endpoint dwell, reset.
        for i in range(450):
            t=i/100.
            if t<.4 or t>=4.1:y=0
            elif t<.6:y=(t-.4)/.2
            elif t<.95:y=1-2*(t-.6)/.35
            elif t<3.2:y=-1
            elif t<3.24:y=-1+2*(t-3.2)/.04
            else:y=1
            point=[0,float(np.clip(y*scale,-1,1))]
            if target is not None and 3.2<=t<4.1:
                f=min(1,(t-3.2)/.04)
                point=[target[0]*f,-1+(target[1]+1)*f]
            learner.offer(start+t,point,target)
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
    def test_short_dot_transition_retains_path_but_long_loss_clears_it(self):
        learner=reader.Learner();self.animate(learner);self.animate(learner,4.5)
        old=learner.profile
        learner.frame(9,None,[0,1],True)
        self.assertIs(learner.profile,old)
        learner.frame(9.02,[0,0],[0,1],True)
        self.assertIs(learner.profile,old)
        learner.frame(9.03,None,[0,1],True)
        learner.frame(9.09,None,[0,1],True)
        self.assertIsNone(learner.profile)
    def test_hud_loss_never_uses_dot_transition_grace(self):
        learner=reader.Learner();self.animate(learner);self.animate(learner,4.5)
        learner.frame(9,None,[0,1],False)
        self.assertIsNone(learner.profile)
    def test_lock_revalidates_prepared_profile_without_more_demo_loops(self):
        learner=reader.Learner();self.animate(learner,target=[0,1]);self.animate(learner,4.5,target=[0,1])
        check=reader.LockValidation()
        self.assertFalse(check.frame(9,[0,-1],[0,1],True,learner.profile))
        for i in range(1,6):
            self.assertFalse(check.frame(9+i*.02,[0,-1],[0,1],True,learner.profile))
        self.assertTrue(check.frame(9.14,[0,-1],[0,1],True,learner.profile))
        # A new R1 epoch cannot inherit the prior lock's acknowledgement.
        self.assertFalse(reader.LockValidation().frame(9.16,[0,-1],[0,1],True,learner.profile))
    def test_lock_refuses_stale_missing_changed_or_unlearned_preview(self):
        learner=reader.Learner();self.animate(learner,target=[0,1]);self.animate(learner,4.5,target=[0,1])
        for cause in ('gap','reverse','target','hud','point','profile','nan'):
            check=reader.LockValidation()
            check.frame(9,[0,0],[0,1],True,learner.profile)
            at=9.3 if cause=='gap' else 8.9 if cause=='reverse' else 9.14
            # Establish continuous intermediate samples for non-clock cases.
            if cause not in ('gap','reverse'):
                check.frame(9.07,[0,0],[0,1],True,learner.profile)
            self.assertFalse(check.frame(at,None if cause=='point' else [float('nan'),0] if cause=='nan' else [0,0],
                [.5,.86] if cause=='target' else [0,1],cause!='hud',None if cause=='profile' else learner.profile),cause)
    def test_prelock_partial_loop_is_not_discarded(self):
        learner=reader.Learner();self.animate(learner,target=[0,1])
        check=reader.LockValidation()
        self.assertFalse(check.frame(4.5,[0,0],[0,1],True,learner.profile))
        self.animate(learner,4.5,target=[0,1])
        self.assertIsNotNone(learner.profile)
    def test_short_ring_occlusion_preserves_preparation_but_never_authorizes_lock(self):
        learner=reader.Learner();self.animate(learner,target=[0,1]);self.animate(learner,4.5,target=[0,1])
        guide=reader.Guide();guide.circle=(150,150,81);guide.size=(300,300)
        check=reader.LockValidation()
        # Coloured rim evidence remains, but the detector cannot resolve a ring.
        with mock.patch.object(reader.Guide,'target',return_value=None):
            point,target,valid,visible=reader.observe_preview(guide,learner,self.frame(),9)
            self.assertTrue(visible);self.assertFalse(valid);self.assertIsNone(target)
            self.assertIsNotNone(learner.profile)
            self.assertFalse(check.frame(9,point,target,visible,learner.profile))
            reader.observe_preview(guide,learner,self.frame(),9.06)
            self.assertIsNone(learner.profile)
            self.assertIsNone(guide.circle)

if __name__=='__main__':unittest.main()
