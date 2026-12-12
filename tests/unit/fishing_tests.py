import sys
from pathlib import Path
import struct
import unittest
from unittest.mock import patch
from types import SimpleNamespace
import numpy as np
ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'python'),str(ROOT/'scripts/cv')]
from minecraft_fishing import Fisher, Settings, BoxMotion, encode, supported_model
from aim_engine import Detection
import minecraft_fishing as fishing

class FishingTests(unittest.TestCase):
    def setUp(self):
        self.f=Fisher();self.s=Settings(enabled=True);self.now=1000
        self.labels=['on_water','under_water']
    def step(self,label=None,dt=20,dy=0,**kw):
        self.now+=dt
        d=[] if label is None else [Detection((940,500+dy,965,530+dy),.9,label)]
        return self.f.step(d,self.labels,1920,1080,self.now,self.s,**kw)
    def surface(self):
        for _ in range(12):self.step(0)
        self.assertEqual(self.f.state,'waiting')
    def dip(self):
        self.step(0,dy=20)
        return self.step(0,dy=20)
    def initial_cast(self):
        for _ in range(201):self.step()
        self.assertEqual(self.f.action,1)
    def test_full_cycle_single_reel_and_recast(self):
        self.initial_cast()
        self.assertEqual(self.f.state,'casting');self.assertEqual(self.f.action,1)
        for _ in range(40):self.step(0)
        self.assertEqual(self.f.state,'waiting')
        self.step(0,dy=20);self.assertEqual(self.f.action,1)
        flags,action=self.step(0,dy=20);self.assertEqual((flags,action),(3,2))
        for _ in range(10):self.step(1)
        self.assertEqual(self.f.action,2)
        for _ in range(50):self.step()
        self.assertEqual(self.f.state,'casting');self.assertEqual(self.f.action,3)
    def test_lost_detection_waits_four_seconds_then_recovers(self):
        self.surface()
        for _ in range(200):self.step()
        self.assertEqual((self.f.state,self.f.action),('acquiring',0))
        self.assertEqual(self.step(),(3,1))
        self.assertEqual(self.f.attempts,0,'Recovery is not a confirmed bite')
    def test_reacquisition_before_four_seconds_allows_normal_bite(self):
        self.surface()
        for _ in range(150):self.step()
        self.surface();self.dip()
        self.assertEqual((self.f.state,self.f.action),('reeling',1))
    def test_brief_missing_box_does_not_cast(self):
        self.surface()
        for _ in range(20):self.step()
        self.step(0)
        for _ in range(20):self.step()
        self.assertEqual(self.f.action,0)
    def test_unrelated_submerged_bobber_ignored(self):
        self.surface()
        for _ in range(5):
            self.now+=20
            flags,action=self.f.step([Detection((200,500,225,530),.99,1)],self.labels,1920,1080,self.now,self.s)
            self.assertNotEqual(flags,3)
    def test_dip_requires_two_consecutive_frames(self):
        self.surface();self.step(0,dy=20);self.step();self.step(0,dy=20)
        self.assertEqual(self.f.action,0)
        self.step(0,dy=20);self.assertEqual(self.f.action,1)
    def test_disable_and_stale_cancel(self):
        self.surface();self.dip()
        self.s=Settings(enabled=False)
        self.assertEqual(self.step(),(0,0));self.assertEqual(self.f.state,'off')
        self.s=Settings(enabled=True);self.surface()
        self.assertEqual(self.step(1,dt=200),(0,0));self.assertEqual(self.f.state,'recovering')
        for _ in range(5):self.assertEqual(self.step(1),(0,0))
        self.surface()
        self.assertEqual(self.f.state,'waiting','Fresh measurements recover without an enable toggle')
    def test_stale_frame_never_initial_casts(self):
        self.assertEqual(self.step(fresh=False),(0,0));self.assertEqual(self.f.state,'recovering')
    def test_recovery_cancels_recast_and_requires_new_fresh_missing_interval(self):
        self.surface();self.dip()
        old_action=self.f.action
        for _ in range(250):self.assertEqual(self.step(fresh=False),(0,0))
        self.assertEqual(self.f.action,old_action,'Five seconds of stale images must never cast')
        for _ in range(200):
            flags,action=self.step()
            self.assertNotEqual(flags,3,'Old reel/recast is never replayed during recovery')
        self.assertEqual(self.f.action,old_action)
        self.assertEqual(self.step(),(3,old_action+1))
    def test_recovery_starts_neutral_even_with_existing_action_and_visible_bobber(self):
        self.surface();self.dip()
        old_action=self.f.action
        self.assertEqual(self.step(fresh=False),(0,0))
        for _ in range(10):self.assertEqual(self.step(0),(0,0))
        self.surface()
        self.assertEqual(self.f.action,old_action)
        self.dip()
        self.assertEqual(self.f.action,old_action+1)
    def test_only_submerged_on_enable_does_not_reel(self):
        for _ in range(152):self.step(1)
        self.assertEqual(self.f.action,0);self.assertEqual(self.f.state,'waiting')
        for _ in range(200):self.step()
        self.assertEqual(self.f.action,0,'Recovery waits the entire four seconds')
        self.step();self.assertEqual(self.f.action,1)
    def test_reel_always_recasts_with_lingering_detections(self):
        self.surface();self.dip()
        reel=self.f.action
        for _ in range(49):self.step(1)
        self.assertEqual(self.f.state,'reeling')
        self.assertEqual(self.f.action,reel)
        flags,action=self.step(1)
        self.assertEqual((flags,action),(3,reel+1))
        self.assertEqual(self.f.state,'casting')
        for _ in range(10):self.step(1)
        self.assertEqual(self.f.action,reel+1, 'Retransmitted cast stays one action')
    def test_recast_delay_and_disable_cancel_pending_cast(self):
        self.s=Settings(enabled=True,recast_ms=500)
        self.surface();self.dip()
        for _ in range(24):self.step()
        self.assertEqual(self.f.action,1)
        self.s=Settings(enabled=False,recast_ms=500)
        for _ in range(30):self.assertEqual(self.step(),(0,0))
        self.assertEqual(self.f.state,'off')
    def test_empty_frames_recover_once_per_four_seconds(self):
        self.s=Settings(enabled=True,recast_ms=2000)
        cast_times=[]
        for _ in range(3000):
            previous=self.f.action
            self.step()
            if self.f.action!=previous:cast_times.append(self.now)
        self.assertEqual(cast_times,[5020+4000*i for i in range(14)])
        self.assertEqual(self.f.state,'casting')
    def test_bobber_appearing_after_cast_enters_bite_wait(self):
        self.initial_cast()
        for _ in range(150):self.step(0)
        self.assertEqual((self.f.state,self.f.action),('waiting',1))
    def test_reel_recasts_once_then_reacquires_before_recovery(self):
        self.s=Settings(enabled=True,recast_ms=2000)
        self.surface();self.dip()
        for _ in range(99):self.step()
        self.assertEqual((self.f.state,self.f.action),('reeling',1))
        self.assertEqual(self.step(),(3,2))
        for _ in range(150):self.step()
        self.assertEqual((self.f.state,self.f.action),('casting',2))
        self.surface();self.dip()
        self.assertEqual((self.f.state,self.f.action),('reeling',3))
        for _ in range(100):self.step()
        self.assertEqual((self.f.state,self.f.action),('casting',4))
    def test_moved_then_lost_bobber_waits_full_recovery_interval(self):
        self.surface()
        self.now+=20
        self.f.step([Detection((400,500,425,530),.9,0)],self.labels,1920,1080,self.now,self.s)
        for _ in range(199):self.step()
        self.assertEqual((self.f.state,self.f.action),('acquiring',0))
        self.step();self.assertEqual(self.f.action,1)
    def test_recovery_interval_independent_of_recast_delay(self):
        for delay in (500,1000,2000,4000):
            self.f=Fisher();self.now=1000;times=[]
            self.s=Settings(enabled=True,recast_ms=delay)
            for _ in range(1000):
                before=self.f.action;self.step()
                if self.f.action!=before:times.append(self.now)
            self.assertEqual(times,[5020,9020,13020,17020])
    def test_visible_bobber_waits_without_starting_state_setting(self):
        self.surface()
        for _ in range(160):self.step(0)
        self.assertEqual((self.f.state,self.f.action),('waiting',0))
    def test_old_line_state_is_ignored(self):
        s=Settings.read({'fishing_line_out':True,'fishing_enabled':True})
        self.assertEqual(s,Settings(enabled=True))
    def test_moved_bobber_is_reacquired_without_casting(self):
        self.surface()
        for _ in range(80):
            self.now+=20
            self.f.step([Detection((400,500,425,530),.9,0)],self.labels,1920,1080,self.now,self.s)
        self.assertEqual((self.f.state,self.f.action),('waiting',0))
    def test_receiver_packet_contract(self):
        p=encode(123,456,7,3,8)
        self.assertEqual(len(p),28)
        self.assertEqual(struct.unpack('>4sBBHIIHHHIH',p),(b'APFI',1,3,28,123,456,8,80,150,7,sum(p[:26])))
    def test_class_changes_alone_do_not_reel(self):
        self.surface()
        for _ in range(100):
            self.step(1);self.step(0)
        self.assertEqual(self.f.action,0)
    def test_motion_works_without_surface_class(self):
        for _ in range(12):self.step(1)
        self.assertEqual(self.f.state,'waiting')
        self.step(1,dy=20);self.step(1,dy=20)
        self.assertEqual((self.f.state,self.f.action),('reeling',1))
    def test_box_jitter_and_upward_motion_do_not_reel(self):
        self.surface()
        for y in [3,-3,2,-2,4,-4,-20,-20,0]*10:self.step(0,dy=y)
        self.assertEqual(self.f.action,0)
    def test_drop_setting_controls_threshold(self):
        self.s=Settings(enabled=True,drop_px=24)
        self.surface()
        for _ in range(10):self.step(0,dy=20)
        self.assertEqual(self.f.action,0)
        self.step(0,dy=26);self.step(0,dy=26)
        self.assertEqual(self.f.action,1)
    def test_live_drop_adjustment_preserves_resting_guide_but_clears_bite_confirmation(self):
        self.surface();self.step(0,dy=20)
        baseline=self.f.motion.baseline
        with patch.multiple(fishing,_fisher=self.f,_settings=self.s,_model=''):
            fishing.update_settings({'fishing_enabled':True,'fishing_drop_px':29})
            self.assertEqual(self.f.motion.baseline,baseline)
            self.assertEqual(self.f.motion.dip_frames,0)
            self.assertIsNone(self.f.motion.dip_since)
            self.assertEqual(self.f.action,0)
    def test_long_detection_gap_relearns_height(self):
        self.surface()
        for _ in range(45):self.step()
        for _ in range(20):self.step(0,dy=25)
        self.assertEqual(self.f.action,0)
        self.assertEqual(self.f.state,'waiting')
    def test_short_gap_keeps_guide_without_counting_missing_frames_as_a_bite(self):
        self.surface();baseline=self.f.motion.baseline
        for _ in range(20):self.step()
        self.assertEqual(self.f.motion.baseline,baseline)
        self.assertIn('holding guide',self.f.message)
        self.step(0,dy=20)
        self.assertEqual(self.f.action,0,'First returning box cannot reel on its own')
        self.step(0,dy=20)
        self.assertEqual(self.f.action,1,'Fresh consecutive bite observations still reel')
    def test_large_upward_outlier_does_not_move_guide_or_drop(self):
        self.s=Settings(enabled=True,drop_px=29)
        self.surface();baseline=self.f.motion.baseline;box=self.f.box
        self.step(0,dy=-80)
        self.assertEqual(self.f.motion.baseline,baseline)
        self.assertEqual(self.f.box,box)
        self.assertEqual(self.f.motion.drop,0)
        self.step(0)
        self.assertEqual(self.f.motion.baseline,baseline)
        self.assertEqual(self.f.action,0)
    def test_persistently_moved_bobber_relearns_without_negative_stuck_reference(self):
        self.s=Settings(enabled=True,drop_px=29)
        self.surface()
        for _ in range(60):self.step(0,dy=-80)
        self.assertEqual(self.f.state,'waiting')
        self.assertAlmostEqual(self.f.motion.baseline,435,delta=1)
        self.assertAlmostEqual(self.f.motion.drop,0,delta=1)
        self.assertEqual(self.f.action,0)
    def test_cast_waits_for_landing_before_learning_guide(self):
        self.initial_cast()
        for _ in range(20):self.step(0,dy=-80)
        self.assertFalse(self.f.motion.ready,'Do not learn the flying bobber')
        for _ in range(21):self.step(0)
        self.assertTrue(self.f.motion.ready)
        self.assertAlmostEqual(self.f.motion.baseline,515,delta=1)
        self.assertEqual(self.f.action,1)
    def test_acquisition_tolerates_isolated_box_jitter(self):
        for i in range(35):self.step(0,dy=12 if i%6==0 else 0)
        self.assertEqual(self.f.state,'waiting')
        self.assertAlmostEqual(self.f.motion.baseline,515,delta=2)
        self.assertEqual(self.f.action,0)
    def test_model_box_on_held_rod_cannot_anchor_or_block_recovery(self):
        self.labels=['bobber']
        # Actual recorded false positive on the held enchanted rod.
        rod=Detection((1378.3,474.5,1489.0,704.6),.26,0)
        for _ in range(202):
            self.now+=20
            self.f.step([rod],self.labels,1920,1080,self.now,self.s)
        self.assertFalse(self.f.motion.ready)
        self.assertEqual(self.f.action,1,'Rejected rod does not block four-second recovery')
    def test_real_bobber_wins_over_higher_confidence_oversized_rod(self):
        self.labels=['bobber']
        real=Detection((950,400,980,440),.11,0)
        rod=Detection((1378.3,474.5,1489.0,704.6),.99,0)
        for _ in range(20):
            self.now+=20
            self.f.step([rod,real],self.labels,1920,1080,self.now,self.s)
        self.assertEqual(self.f.box,real.box)
        self.assertEqual(self.f.state,'waiting')
        self.assertEqual(self.f.motion.baseline,420)
    def test_scaled_capture_has_same_motion_threshold(self):
        for scale in (1,2/3,4/9):
            motion=BoxMotion()
            def box(y):return (940*scale,y*scale,965*scale,(y+30)*scale)
            for t in range(0,240,20):self.assertFalse(motion.observe(box(500),t,1920*scale,1080*scale,12))
            self.assertTrue(motion.ready)
            self.assertFalse(motion.observe(box(514),240,1920*scale,1080*scale,12))
            self.assertTrue(motion.observe(box(514),260,1920*scale,1080*scale,12))
    def test_size_change_and_different_target_do_not_reel(self):
        self.surface()
        for _ in range(10):
            self.now+=20
            self.f.step([Detection((900,500,1020,650),.9,1)],self.labels,1920,1080,self.now,self.s)
        self.assertEqual(self.f.action,0)
    def test_single_bobber_class_motion_and_recast(self):
        self.labels=['bobber']
        self.surface();self.dip()
        self.assertEqual((self.f.state,self.f.action),('reeling',1))
        for _ in range(50):self.step()
        self.assertEqual((self.f.state,self.f.action),('casting',2))
    def test_any_bobber_restarts_the_no_detection_timer(self):
        self.labels=['bobber']
        for _ in range(200):self.step()
        self.step(0)
        for _ in range(200):self.step()
        self.assertEqual(self.f.action,0)
        self.step();self.assertEqual(self.f.action,1)
    def test_bobber_near_frame_edge_prevents_recovery(self):
        self.labels=['bobber']
        for _ in range(500):
            self.now+=20
            self.f.step([Detection((35,950,60,990),.9,0)],self.labels,1920,1080,self.now,self.s)
        self.assertEqual((self.f.state,self.f.action),('waiting',0))
    def test_disable_before_recovery_deadline_cancels(self):
        for _ in range(200):self.step()
        self.s=Settings(enabled=False)
        for _ in range(220):self.assertEqual(self.step(),(0,0))
        self.assertEqual(self.f.action,0)
    def test_supported_model_classes(self):
        self.assertTrue(supported_model(['bobber'],{0}))
        self.assertTrue(supported_model(['under_water','on_water'],{0,1}))
        self.assertFalse(supported_model(['enemy'],{0}))
        self.assertFalse(supported_model(['bobber','rod'],{0,1}))
        self.assertFalse(supported_model(['on_water','under_water'],{0}))
    def test_invalid_settings(self):
        for value in ({'fishing_confidence':float('nan')},{'fishing_confidence':0},{'fishing_confidence':.009},{'fishing_confidence':.96},
                      {'fishing_enabled':'true'},{'fishing_revision':0},{'fishing_recast_ms':0},
                      {'fishing_drop_px':float('nan')},{'fishing_drop_px':0},{'fishing_drop_px':61}):
            with self.assertRaises(ValueError):Settings.read(value)

    def test_skipping_preview_keeps_processing_and_feedback(self):
        frame = np.zeros((240, 320, 3), dtype=np.uint8)
        frame.setflags(write=False)
        detector = SimpleNamespace(labels=['bobber'], detect=lambda *_: [])
        results = []
        for visible in (True, False):
            with patch.multiple(fishing, _detector=detector, _fisher=Fisher(), _settings=Settings(),
                                _session=1, _sequence=0, _last_message=''), \
                 patch.object(fishing.time, 'perf_counter_ns', return_value=1_000_000_000):
                results.append(fishing.process(frame, SimpleNamespace(captured_ns=990_000_000, preview_requested=visible)))
        self.assertIsNotNone(results[0].preview)
        self.assertIsNone(results[1].preview)
        self.assertEqual(results[0].feedback, results[1].feedback)

    def test_detection_crop_keeps_full_frame_motion_coordinates(self):
        # Mark excluded pixels distinctly: the model must never receive them,
        # while the preview and bite scaling must retain the original geometry.
        for height,width in ((1080,1920),(720,1280),(480,854)):
            with self.subTest(height=height):
                boundary=height*2//3
                frame=np.zeros((height,width,3),dtype=np.uint8)
                frame[boundary:]=255
                detection=Detection((width/2-10,boundary-50,width/2+10,boundary-20),.03,0)
                settings=Settings.read({'fishing_confidence':.01})
                def detect(crop, live_settings):
                    self.assertEqual(crop.shape,(boundary,width,3))
                    self.assertFalse(crop.any(),'Excluded image pixels cannot influence inference')
                    self.assertEqual(live_settings.confidence,.01)
                    return [detection]
                fisher=Fisher()
                with patch.multiple(fishing,_detector=SimpleNamespace(labels=['bobber'],detect=detect),
                                    _fisher=fisher,_settings=settings,_session=1,_sequence=0,_last_message=''), \
                     patch.object(fisher,'step',wraps=fisher.step) as step, \
                     patch.object(fishing.time,'perf_counter_ns',return_value=1_000_000_000):
                    result=fishing.process(frame,SimpleNamespace(captured_ns=990_000_000))
                    self.assertEqual(step.call_args.args[0],[detection],'Decoded boxes retain full-frame coordinates')
                    self.assertEqual(step.call_args.args[2:4],(width,height),'Bite threshold scales to full capture height')
                    self.assertEqual(result.preview.shape,frame.shape)
                    self.assertTrue(np.all(result.preview[boundary+2:]==255),'Excluded area stays visible')
                    self.assertTrue(np.all(frame[boundary:]==255),'Input frame is not modified')

if __name__=='__main__':unittest.main()
