import dataclasses
import json
from pathlib import Path
import struct
import sys
import time
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'python'), str(ROOT/'scripts/cv')]
import numpy as np
import cv2
import mlb_auto_swing as swing
from aim_engine import Detection
from apollo_cv import Context
from swing_trajectory import project_ball, project_depth
from swing_pci import map_stick, ForecastStability, placement_error
from swing_zone import AutoStrikeZone, find_zone, ZoneDetection
from swing_motion import vertical_motion
from swing_contact import ContactCalibration, fit_contact, model_fingerprint


class ContactSizeTests(unittest.TestCase):
    def calibration(self):
        return ContactCalibration(12,.2,1920,1080,'test',False,'test camera',3,215)

    def samples(self, contact_ms=450, end=200, step=16):
        samples,sizes=[],[]
        for ms in range(0,end+1,step):
            t=(ms-contact_ms)/300
            depth=1-t
            r=12/depth
            samples.append((1_000_000_000+ms*1_000_000,900+20*t/depth,650+(-40*t+100*t*t)/depth))
            sizes.append((2*r,2*r))
        return samples,sizes

    def test_projected_radius_uses_the_same_depth_and_time_as_position(self):
        for contact in (350,450,600):
            samples,sizes=self.samples(contact,end=240)
            fit=fit_contact(samples,sizes,self.calibration(),1080)
            self.assertAlmostEqual(fit.radius_at(12,fit.contact_ns),12)
            target=fit.time_at_radius(12,14.57)
            self.assertAlmostEqual(fit.radius_at(12,target),14.57,places=6)
            for adjustment in (-14,14):
                radius=fit.radius_at(12,fit.contact_ns+adjustment*1_000_000)
                self.assertAlmostEqual(radius,12/(1-adjustment/300),places=6)
            self.assertIsNone(fit.radius_at(12,fit.end_ns-1))
            self.assertIsNone(fit.radius_at(12,fit.end_ns+600_000_000))
            self.assertIsNone(fit.radius_at(float('nan'),fit.contact_ns))

    def test_square_baseline_schedules_from_measured_x_clock_without_relabeling_it(self):
        calibration=self.calibration()
        samples,sizes=self.samples(end=340)
        for borrow in (False,True):
            settings=swing.Settings(enabled=True,contact_enabled=True,pitch_window=False,
                                    strikes_only=False,button=2,contact_button_baseline=borrow)
            engine=swing.SwingEngine();engine.track.calibration=calibration
            for (stamp,x,y),(w,h) in zip(samples,sizes):
                command=engine.step([Detection((x-w/2,y-h/2,x+w/2,y+h/2),.9,0)],
                    ['ball'],1920,1080,stamp,settings,decision_ns=stamp+12_000_000)
            if borrow:
                self.assertIsNotNone(engine.pending)
                self.assertEqual(command.flags,3)
                self.assertEqual(swing.encode(1,1,1,command.flags,command.action,button=2)[26],2)
            else:
                self.assertIsNone(engine.pending)
                self.assertIn('swing button changed',engine.message)
        self.assertEqual(calibration.button,1)
        self.assertFalse(calibration.matches(1280,720,False,2,True))
        self.assertFalse(calibration.matches(1920,1080,True,2,True))
        self.assertTrue(swing.Settings.read({'swing_contact_button_baseline':True}).contact_button_baseline)
    def test_edge_overlapping_balls_schedule_without_resizing_zone_or_changing_pci(self):
        # Feed measured growing/curving tracks through the actual scheduler,
        # including the separate PCI reference. No patched strike decisions.
        settings=swing.Settings(enabled=True,contact_enabled=True,pci_enabled=True,
                                pitch_window=False,zone_box=(.4,.5,.2,.3))
        samples,sizes=self.samples(end=340)
        left,top,right,bottom=swing.pixel_roi(settings.zone_box,1920,1080)
        for pci_radius in (None,14.57):
            cal=dataclasses.replace(self.calibration(),pci_radius=pci_radius)
            reference=pci_radius or cal.radius
            base_fit=fit_contact(samples,sizes,cal,1080)
            plane=(base_fit.time_at_radius(cal.radius,pci_radius) if pci_radius else base_fit.contact_ns)
            bx,by,_=base_fit.project(plane)
            cases=[((left-reference+.25,650),True),((right+reference-.25,650),True),
                   ((900,top-reference+.25),True),((900,bottom+reference-.25),True),
                   ((left-reference-1,650),False),((900,bottom+reference+1),False),
                   ((left-reference*.8,top-reference*.8),False)]
            for (tx,ty),expected in cases:
                with self.subTest(pci_radius=pci_radius,target=(tx,ty)):
                    engine=swing.SwingEngine();engine.track.calibration=cal
                    for (stamp,x,y),(w,h) in zip(samples,sizes):
                        x+=tx-bx;y+=ty-by
                        engine.step([Detection((x-w/2,y-h/2,x+w/2,y+h/2),.9,0)],
                                    ['ball'],1920,1080,stamp,settings,decision_ns=stamp+12_000_000)
                        engine.pci.step(engine,settings,1920,1080,stamp+12_000_000)
                    self.assertIsNotNone(engine.prediction)
                    self.assertEqual(engine.prediction.strike,expected)
                    self.assertEqual(engine.action,1 if expected else 0)
                    self.assertEqual(settings.zone_box,(.4,.5,.2,.3))
                    if expected:
                        self.assertAlmostEqual(engine.pending[0],1_235_000_000,delta=2)
                        np.testing.assert_allclose(engine.pci.target,(tx,ty),atol=.001)

    def test_auto_zone_margin_accepts_edge_pitches_without_changing_timing_or_pci(self):
        settings=swing.Settings(enabled=True,contact_enabled=True,pci_enabled=True,
                                pitch_window=False,zone_box=(.4,.5,.2,.3),strikes_only=False)
        samples,sizes=self.samples(end=340)
        cal=dataclasses.replace(self.calibration(),pci_radius=14.57)
        fit=fit_contact(samples,sizes,cal,1080)
        bx,by,_=fit.project(fit.time_at_radius(cal.radius,cal.pci_radius))
        left,top,right,bottom=swing.pixel_roi(settings.zone_box,1920,1080)
        mx,my=(right-left)*.10,(bottom-top)*.10
        cases=[(left-cal.pci_radius-mx/2,650,True),
               (right+cal.pci_radius+mx/2,650,True),
               (900,top-cal.pci_radius-my/2,True),
               (900,bottom+cal.pci_radius+my/2,True),
               (right+cal.pci_radius+mx+1,650,False),
               (900,bottom+cal.pci_radius+my+1,False)]
        for tx,ty,expected in cases:
            with self.subTest(target=(tx,ty)):
                results=[]
                for expanded in (False,True):
                    current=dataclasses.replace(settings,strike_box=(
                        swing.expanded_strike_box(settings.zone_box) if expanded else None))
                    engine=swing.SwingEngine();engine.track.calibration=cal
                    for (stamp,x,y),(w,h) in zip(samples,sizes):
                        x+=tx-bx;y+=ty-by
                        engine.step([Detection((x-w/2,y-h/2,x+w/2,y+h/2),.9,0)],
                                    ['ball'],1920,1080,stamp,current,decision_ns=stamp+12_000_000)
                        engine.pci.step(engine,current,1920,1080,stamp+12_000_000)
                    self.assertIsNotNone(engine.prediction)
                    self.assertEqual(engine.prediction.strike,expected if expanded else False)
                    self.assertIsNotNone(engine.pending)
                    self.assertIsNotNone(engine.pci.axes)
                    results.append((engine.pending[0],engine.pci.target,engine.pci.axes))
                self.assertEqual(results[0][0],results[1][0])
                np.testing.assert_allclose(results[0][1:],results[1][1:],atol=.001)

    def test_size_clock_recovers_different_approach_speeds_and_curved_position(self):
        for contact in (350,450,600):
            samples,sizes=self.samples(contact,end=240)
            fit=fit_contact(samples,sizes,self.calibration(),1080)
            self.assertIsNotNone(fit)
            self.assertAlmostEqual(fit.contact_ns,1_000_000_000+contact*1_000_000,delta=2)
            np.testing.assert_allclose(fit.project(fit.contact_ns)[:2],(900,650),atol=.001)
        track=swing.BallTrack();track.calibration=self.calibration();track.confirmed=True
        track.samples.extend(samples);track.sizes.extend(sizes)
        first=track.predict(1920,1080,swing.Settings(contact_enabled=True))
        second=track.predict(1920,1080,swing.Settings(contact_enabled=True,zone_box=(.4,.3,.2,.2)))
        self.assertEqual(first.contact_ns,second.contact_ns,'Moving the screen line cannot change size-based arrival time')
        self.assertEqual(first.plane_y,second.plane_y)

    def test_noisy_missing_or_unusable_sizes_cannot_fall_back_to_screen_line(self):
        samples,sizes=self.samples()
        for bad in ([(8,8)]*len(sizes),list(reversed(sizes)),[(r[0]*3,r[1]) for r in sizes],
                    [(w*(1.2 if i%2 else .8),h*(1.2 if i%2 else .8)) for i,(w,h) in enumerate(sizes)]):
            self.assertIsNone(fit_contact(samples,bad,self.calibration(),1080))
        self.assertIsNone(fit_contact(samples[:4],sizes[:4],self.calibration(),1080))
        track=swing.BallTrack();track.confirmed=True;track.samples.extend(samples);track.sizes.extend(sizes)
        self.assertIsNone(track.predict(1920,1080,swing.Settings(contact_enabled=True)))
        track.calibration=self.calibration()
        self.assertIsNone(track.predict(1280,720,swing.Settings(contact_enabled=True)))

    def test_sideways_break_in_both_directions_uses_same_size_clock(self):
        # Independent constant-acceleration paths seen through an approaching
        # perspective camera. A straight X fit misses opposite ways depending
        # on spin; neither a global offset nor a pitch-type lookup fixes this.
        for contact in (350,450,600):
            for acceleration in (-80,0,80):
                with self.subTest(contact=contact,acceleration=acceleration):
                    samples,sizes=self.samples(contact,end=240)
                    curved=[]
                    for stamp,x,y in samples:
                        t=((stamp-1_000_000_000)/1e6-contact)/300
                        curved.append((stamp,x+acceleration*t*t/(1-t),y))
                    fit=fit_contact(curved,sizes,self.calibration(),1080)
                    self.assertIsNotNone(fit)
                    self.assertAlmostEqual(fit.contact_ns,1_000_000_000+contact*1_000_000,delta=2)
                    np.testing.assert_allclose(fit.project(fit.contact_ns)[:2],(900,650),atol=.001)

    def test_recorded_forward_locations_with_future_detections_withheld(self):
        fixture=json.loads((ROOT/'tests/fixtures/swing-contact-curvature.json').read_text())
        errors=[]
        for case in fixture['cases']:
            fit=fit_contact(case['samples'],case['sizes'],ContactCalibration(**case['calibration']),1080)
            self.assertIsNotNone(fit)
            stamp,x,y=case['observed']
            self.assertGreater(stamp-case['samples'][-1][0],149_000_000)
            point=fit.project(stamp)
            self.assertIsNotNone(point)
            errors.append(np.hypot(point[0]-x,point[1]-y))
        self.assertLess(np.median(errors),3)
        self.assertLess(max(errors),7)

    def test_pci_depth_reference_adapts_to_speed_without_altering_swing_clock(self):
        target_radius=14.57
        for depth_ms in (180,300,450):
            samples=[];sizes=[]
            for ms in range(0,341,16):
                t=(ms-450)/depth_ms;depth=1-t;r=12/depth
                samples.append((1_000_000_000+ms*1_000_000,
                                900+(20*t+40*t*t)/depth,650+(-40*t+100*t*t)/depth))
                sizes.append((2*r,2*r))
            cal=dataclasses.replace(self.calibration(),pci_radius=target_radius)
            fit=fit_contact(samples,sizes,cal,1080)
            self.assertIsNotNone(fit)
            self.assertAlmostEqual(fit.contact_ns,1_450_000_000,delta=2)
            target_t=1-12/target_radius
            expected_ns=1_450_000_000+round(target_t*depth_ms*1_000_000)
            plane_ns=fit.time_at_radius(cal.radius,cal.pci_radius)
            self.assertAlmostEqual(plane_ns,expected_ns,delta=2)
            expected=(900+(20*target_t+40*target_t**2)/(1-target_t),
                      650+(-40*target_t+100*target_t**2)/(1-target_t))
            np.testing.assert_allclose(fit.project(plane_ns)[:2],expected,atol=.001)
            engine=swing.SwingEngine();engine.track.calibration=cal
            engine.track.samples.extend(samples);engine.track.sizes.extend(sizes)
            engine.track.confirmed=True;engine.track.contact_fit=fit
            engine.measured_this_frame=True;engine.last_frame_ns=samples[-1][0]
            settings=swing.Settings(enabled=True,contact_enabled=True,pci_enabled=True)
            engine.pending=(1_450_000_000-215_000_000,1_450_000_000)
            pending=engine.pending
            for adjustment in (-20,0,20):
                engine.pci.step(engine,dataclasses.replace(settings,contact_timing_ms=adjustment),1920,1080,samples[-1][0])
                np.testing.assert_allclose(engine.pci.target,expected,atol=.001)
                self.assertEqual(engine.pending,pending)
            self.assertIsNone(fit.time_at_radius(12,float('nan')))
            self.assertIsNone(fit.time_at_radius(12,1000))

    def test_placement_reference_on_held_out_real_game_feedback(self):
        fixture=json.loads((ROOT/'tests/fixtures/swing-pci-placement.json').read_text())
        before=[];after=[]
        for case in fixture['cases']:
            cal=ContactCalibration(**case['calibration'])
            fit=fit_contact(case['samples'],case['sizes'],cal,1080)
            self.assertIsNotNone(fit)
            old=fit.project(case['previous_projection_ns'])
            plane_ns=fit.time_at_radius(cal.radius,fixture['pci_radius'])
            new=fit.project(plane_ns)
            self.assertIsNotNone(old);self.assertIsNotNone(new)
            before.append(float(np.linalg.norm(np.array(old[:2])-case['target_px'])))
            after.append(float(np.linalg.norm(np.array(new[:2])-case['target_px'])))
        self.assertLess(np.median(after),20)
        self.assertLess(max(after),30)
        self.assertLess(np.median(after),np.median(before)*.5)

    def test_strike_classification_uses_placement_plane_and_preserves_contact_clock(self):
        samples=[];sizes=[]
        for ms in range(0,341,16):
            t=(ms-450)/300;depth=1-t;r=12/depth
            samples.append((1_000_000_000+ms*1_000_000,900,650+(40*t+100*t*t)/depth))
            sizes.append((2*r,2*r))
        track=swing.BallTrack();track.confirmed=True;track.samples.extend(samples);track.sizes.extend(sizes)
        track.calibration=self.calibration()
        # The contact-view ball overlaps the bottom, but the later placement
        # ball is entirely below it, even after accounting for its larger size.
        settings=swing.Settings(contact_enabled=True,zone_box=(.4,.5,.2,100/1080))
        prior=track.predict(1920,1080,settings)
        self.assertIsNotNone(prior);self.assertTrue(prior.strike)
        track.calibration=dataclasses.replace(track.calibration,pci_radius=14.57)
        placed=track.predict(1920,1080,settings)
        self.assertIsNotNone(placed);self.assertFalse(placed.strike)
        self.assertEqual(prior.contact_ns,placed.contact_ns)
        self.assertEqual(swing.swing_deadline(prior,settings),swing.swing_deadline(placed,settings))

    def test_one_deadline_drives_pci_without_legacy_delay_or_short_horizon(self):
        engine=swing.SwingEngine();engine.track.calibration=self.calibration()
        settings=swing.Settings(enabled=True,contact_enabled=True,pci_enabled=True,pitch_window=False,
                                timing_ms=-153,lead_ms=140,pci_lead_ms=30,pci_capture_delay_ms=160)
        samples,sizes=self.samples(end=340)
        scheduled=[]
        for (stamp,x,y),(w,h) in zip(samples,sizes):
            old=engine.action
            engine.step([Detection((x-w/2,y-h/2,x+w/2,y+h/2),.9,0)],['ball'],1920,1080,stamp,settings,
                        decision_ns=stamp+12_000_000)
            axes=engine.pci.step(engine,settings,1920,1080,stamp+12_000_000)
            if engine.action!=old:scheduled.append(engine.pending[0])
            if axes is not None:
                self.assertAlmostEqual(engine.pci.projection_ns,1_450_000_000,delta=2)
                np.testing.assert_allclose(engine.pci.target,(900,650),atol=.001)
        self.assertEqual(len(scheduled),1)
        self.assertAlmostEqual(scheduled[0],1_235_000_000,delta=2)
        self.assertEqual(swing.late_grace(dataclasses.replace(settings,late_grace_ms=150)),17)
        self.assertEqual(swing.late_grace(dataclasses.replace(settings,late_grace_ms=0)),0)
        p=swing.Prediction(1_450_000_000,900,650,3,True,(0,.2),'calibrated size',command_lead_ms=215)
        self.assertEqual(swing.swing_deadline(p,dataclasses.replace(settings,contact_timing_ms=-10)),1_225_000_000)

    def test_calibration_requires_distinct_reviewed_consistent_samples_and_model(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);model=root/'model.json';model.write_text('model binding fixture')
            profile=dict(schema='apollo.swing-contact/1',resolution=[1920,1080],camera='Retro',focus_detection=False,button=1,
                         model_sha256=model_fingerprint(model),samples=[dict(pitch_id=str(i),reviewed=True,
                         radius_px=r,radius_uncertainty_px=.2,command_to_contact_ms=d)
                         for i,(r,d) in enumerate(((12,210),(12.2,215),(11.9,218)))])
            path=root/'contact.json';path.write_text(json.dumps(profile))
            cal=ContactCalibration.load(path,model)
            self.assertEqual(cal.radius,12);self.assertEqual(cal.command_to_contact_ms,215)
            self.assertTrue(cal.matches(1920,1080,False));self.assertFalse(cal.matches(1920,1080,True))
            for key,value in (('reviewed',False),('pitch_id','1'),('radius_px',18),('command_to_contact_ms',400)):
                bad=json.loads(json.dumps(profile));bad['samples'][0][key]=value;path.write_text(json.dumps(bad))
                with self.assertRaises(ValueError):ContactCalibration.load(path,model)
            plane=dict(radius_px=14.5,reviewed=True,sample_count=8,validation_count=6)
            profile['pci_plane']=plane;path.write_text(json.dumps(profile))
            self.assertEqual(ContactCalibration.load(path,model).pci_radius,14.5)
            for key,value in (('radius_px',100),('radius_px',float('nan')),('radius_px',True),
                              ('reviewed',False),('sample_count',5),('validation_count',2)):
                bad=json.loads(json.dumps(profile));bad['pci_plane'][key]=value;path.write_text(json.dumps(bad))
                with self.assertRaises(ValueError):ContactCalibration.load(path,model)
            path.write_text(json.dumps(profile));model.write_text('different model')
            with self.assertRaises(ValueError):ContactCalibration.load(path,model)


class BallZoneOverlapTests(unittest.TestCase):
    def test_all_edges_include_tangency_at_multiple_resolutions(self):
        for scale in (1,2/3,4/9):
            zone=tuple(v*scale for v in (100,200,300,500));r=12*scale
            left,top,right,bottom=zone;cx=(left+right)/2;cy=(top+bottom)/2
            for x,y,dx,dy in ((left,cy,-1,0),(right,cy,1,0),(cx,top,0,-1),(cx,bottom,0,1)):
                for distance,expected in ((0,True),(r,True),(r+.1*scale,False),(r*2,False)):
                    with self.subTest(scale=scale,edge=(dx,dy),distance=distance):
                        self.assertEqual(swing.ball_overlaps_zone((x+dx*distance,y+dy*distance),r,zone),expected)

    def test_corner_overlap_is_round_instead_of_a_larger_square(self):
        zone=(100,200,300,500);r=10
        for x,y,dx,dy in ((100,200,-1,-1),(300,200,1,-1),(100,500,-1,1),(300,500,1,1)):
            self.assertTrue(swing.ball_overlaps_zone((x+dx*6,y+dy*8),r,zone))
            self.assertFalse(swing.ball_overlaps_zone((x+dx*8,y+dy*8),r,zone))
            self.assertFalse(swing.ball_overlaps_zone((x+dx*r,y+dy*r),r,zone))

    def test_invalid_geometry_cannot_report_a_strike(self):
        zone=(100,200,300,500)
        for radius in (0,-1,float('nan'),float('inf')):
            self.assertFalse(swing.ball_overlaps_zone((200,350),radius,zone))
        self.assertFalse(swing.ball_overlaps_zone((float('nan'),350),12,zone))
        self.assertFalse(swing.ball_overlaps_zone((200,350),12,(300,200,100,500)))


class VerticalMotionTests(unittest.TestCase):
    def test_speed_uses_timestamps_and_resolution_and_exposes_direction(self):
        for height, factor in ((1080, 1), (720, 2/3), (480, 4/9)):
            for fps in (30, 60, 120):
                times = [round(i*1e9/fps) for i in range(round(fps*.1)+1)]
                for speed, state in ((240, 'DROPPING'), (-240, 'RISING'), (0, 'LEVEL')):
                    samples = [(1_000_000_000+t, 960*factor, (600+speed*t/1e9)*factor) for t in times]
                    motion = vertical_motion(samples, height)
                    self.assertEqual(motion.state, state)
                    self.assertAlmostEqual(motion.speed_px_s, speed*factor, places=4)
                    self.assertAlmostEqual(motion.drop_px, speed*factor*.1, places=4)

    def test_apex_changes_direction_and_jitter_does_not_flash_red(self):
        samples = [(1_000_000_000+ms*1_000_000, 900, 600+(ms-100)**2*.005)
                   for ms in range(0, 201, 10)]
        self.assertEqual(vertical_motion(samples[:11], 1080).state, 'RISING')
        self.assertEqual(vertical_motion(samples[:16], 1080).state, 'LEVEL')
        self.assertEqual(vertical_motion(samples, 1080).state, 'DROPPING')
        jitter = [(1_000_000_000+i*20_000_000, 900, 600+(.5 if i%2 else -.5)) for i in range(6)]
        self.assertEqual(vertical_motion(jitter, 1080).state, 'LEVEL')
        self.assertIsNone(vertical_motion(samples[:2], 1080))
        self.assertIsNone(vertical_motion([samples[0], samples[1], samples[1]], 1080))
        self.assertIsNone(vertical_motion([samples[0], samples[1], samples[9]], 1080))

    def test_overlay_blanks_gaps_and_stale_repeats_without_changing_control(self):
        engine = swing.SwingEngine()
        settings = swing.Settings(enabled=False)
        now = 1_000_000_000
        for i in range(6):
            now += 20_000_000
            y = 420+i*10
            engine.step([Detection((955,y-5,965,y+5), .9, 0)], ['ball'], 1920, 1080, now, settings)
        original = np.zeros((1080,1920,3), np.uint8)
        before = (list(engine.track.samples), engine.action, engine.pending, engine.pci.axes)
        with patch.object(swing, 'draw_vertical_motion') as draw:
            swing.preview_frame(original, engine, settings, True, now)
            self.assertEqual(draw.call_args.args[2].state, 'DROPPING')
            engine.measured_this_frame = False
            swing.preview_frame(original, engine, settings, True, now)
            self.assertIsNone(draw.call_args.args[2])
            engine.repeated_this_frame = True
            swing.preview_frame(original, engine, settings, True, now+30_000_000)
            self.assertIsNotNone(draw.call_args.args[2])
            swing.preview_frame(original, engine, settings, True, now+75_000_000)
            self.assertIsNone(draw.call_args.args[2])
            swing.preview_frame(original, engine, settings, False, now)
            self.assertIsNone(draw.call_args.args[2])
            swing.preview_frame(original, engine, dataclasses.replace(settings, edit_box=1), True, now)
            self.assertIsNone(draw.call_args.args[2])
        self.assertEqual(before, (list(engine.track.samples), engine.action, engine.pending, engine.pci.axes))
        self.assertFalse(original.any())


class AutoZoneTests(unittest.TestCase):
    hint=(.458,.561,.0813,.1962)

    def test_pitch_box_edits_keep_confirmed_zone_and_pause_output(self):
        config=dict(swing_enabled=True,swing_pci_enabled=True,swing_auto_zone=True,
                    swing_zone_box=list(self.hint))
        found=ZoneDetection((.461,.563,.077,.184),.99)
        frame=np.zeros((1080,1920,3),np.uint8)
        try:
            swing.configure(config)
            swing._detector=SimpleNamespace(labels=['ball'],allowed=frozenset([0]),detect=lambda *args:[])
            with patch('swing_zone.find_zone',return_value=found):
                for i in range(3):swing._zone.update(frame,1_000_000_000+i*100_000_000,self.hint)
            self.assertEqual(swing._zone.box,found.box)
            for i,edit in enumerate((1,1,0)):
                updated=dict(config,swing_edit_box=edit,swing_enabled=False,
                             swing_pitch_box=[.2+i*.01,.2,.1,.1])
                swing.update_settings(updated)
                self.assertEqual(swing._zone.box,found.box)
                self.assertIsNone(swing._zone.candidate)
                now=1_300_000_000+i*100_000_000
                with patch('swing_zone.find_zone',return_value=None), \
                        patch.object(swing.time,'perf_counter_ns',return_value=now), \
                        patch.object(swing._engine,'step',wraps=swing._engine.step) as step:
                    result=swing.process(frame,Context(i+1,0,{},now,preview_requested=False))
                self.assertEqual(step.call_args.args[5].zone_box,found.box)
                self.assertEqual(result.feedback[5],0)
                self.assertEqual(result.feedback[30],0)
            swing.update_settings(dict(updated,swing_enabled=True))
            with patch('swing_zone.find_zone',return_value=None), \
                    patch.object(swing.time,'perf_counter_ns',return_value=1_600_000_000), \
                    patch.object(swing._engine,'step',wraps=swing._engine.step) as step:
                swing.process(frame,Context(4,0,{},1_600_000_000,preview_requested=False))
            self.assertTrue(step.call_args.args[5].enabled)
            self.assertEqual(step.call_args.args[5].zone_box,found.box)
            swing.update_settings(dict(config,swing_edit_box=2))
            self.assertIsNone(swing._zone.box,'Strike-zone guide editing still invalidates alignment')
            swing.update_settings(config)
            self.assertIsNone(swing._zone.box)
        finally:swing.close()

    def test_real_hud_and_connected_field_edges_match_but_pitch_does_not(self):
        for name in ('swing-zone-visible.jpg','swing-zone-joined-edges.jpg'):
            frame=cv2.imread(str(ROOT/'tests/fixtures'/name))
            found=find_zone(frame,self.hint)
            self.assertIsNotNone(found,name)
            actual=np.array(found.box)*[1920,1080,1920,1080]
            np.testing.assert_allclose(actual,[886,609,148,198],atol=4)
            for size in ((1280,720),(854,480)):
                smaller=find_zone(cv2.resize(frame,size),self.hint)
                self.assertIsNotNone(smaller,(name,size))
                np.testing.assert_allclose(smaller.box,found.box,atol=.007)
        for name in ('swing-zone-pitch.jpg','swing-zone-hidden.jpg'):
            self.assertIsNone(find_zone(cv2.imread(str(ROOT/'tests/fixtures'/name)),self.hint))

    def test_temporal_confirmation_freezes_during_pitch_then_changes_hitter(self):
        zone=AutoStrikeZone();frame=np.zeros((1080,1920,3),np.uint8);start=1_000_000_000
        first=ZoneDetection((.46,.56,.08,.18),.99)
        second=ZoneDetection((.46,.51,.08,.23),.99)
        with patch('swing_zone.find_zone',return_value=first) as detect:
            for ms in (0,100):self.assertFalse(zone.update(frame,start+ms*1_000_000,self.hint))
            self.assertTrue(zone.update(frame,start+200_000_000,self.hint))
            self.assertEqual(zone.box,first.box)
            zone.update(frame,start+205_000_000,self.hint)
            self.assertEqual(detect.call_count,3,'Scanner is bounded to ten checks per second')
            detect.return_value=second
            for ms in (300,400,500):
                self.assertFalse(zone.update(frame,start+ms*1_000_000,self.hint,busy=True))
            self.assertEqual(detect.call_count,3,'Active pitches do no rectangle scan')
            self.assertEqual(zone.box,first.box)
            for ms in (600,700):self.assertFalse(zone.update(frame,start+ms*1_000_000,self.hint))
            self.assertTrue(zone.update(frame,start+800_000_000,self.hint))
            self.assertEqual(zone.box,second.box)
            detect.return_value=None
            zone.update(frame,start+900_000_000,self.hint)
            self.assertEqual(zone.box,second.box,'Disappearing HUD must not erase the locked pitch box')
            self.assertFalse(zone.update(frame,start+1_000_000_000,self.hint,fresh=False))
            self.assertEqual(detect.call_count,7)
        self.assertFalse(zone.update(np.zeros((720,1280,3),np.uint8),start+2_000_000_000,self.hint,fresh=False))
        self.assertIsNone(zone.box,'Resolution changes require new confirmation')

    def test_geometry_accepts_different_hitter_heights_and_rejects_partial_or_competing_boxes(self):
        for top,bottom in ((560,815),(640,805)):
            frame=np.zeros((1080,1920,3),np.uint8)
            cv2.rectangle(frame,(886,top),(1034,bottom),(155,155,155),3)
            found=find_zone(frame,self.hint)
            self.assertIsNotNone(found)
            np.testing.assert_allclose(np.array(found.box)*[1920,1080,1920,1080],
                                       [886,top,148,bottom-top],atol=4)
        frame=np.zeros((1080,1920,3),np.uint8)
        for a,b in (((886,609),(1034,609)),((886,609),(886,807)),((1034,609),(1034,807))):
            cv2.line(frame,a,b,(155,155,155),3)
        self.assertIsNone(find_zone(frame,self.hint),'Three sides cannot establish a full zone')
        frame[:]=0
        for left in (830,990):cv2.rectangle(frame,(left,630),(left+100,790),(155,155,155),3)
        self.assertIsNone(find_zone(frame,self.hint),'Competing plausible rectangles require manual clarification')

    def test_missing_or_ambiguous_rectangle_cannot_finish_confirmation(self):
        zone=AutoStrikeZone();frame=np.zeros((1080,1920,3),np.uint8);start=1_000_000_000
        found=ZoneDetection(self.hint,.99)
        with patch('swing_zone.find_zone',side_effect=[found,found,None,found,found,found]):
            for ms in (0,100,200,300,400):
                self.assertFalse(zone.update(frame,start+ms*1_000_000,self.hint))
                self.assertIsNone(zone.box)
            self.assertTrue(zone.update(frame,start+500_000_000,self.hint))

    def test_output_waits_for_auto_zone_and_prediction_and_pci_share_it(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args):pass
            def detect(self,*args):return []
        config=dict(swing_model='fake.json',swing_enabled=True,swing_pci_enabled=True,
                    swing_auto_zone=True,swing_zone_box=list(self.hint))
        found=ZoneDetection((.461,.563,.077,.184),.99)
        frame=np.zeros((1080,1920,3),np.uint8)
        try:
            with patch.object(swing,'Detector',FakeDetector):swing.configure(config)
            with patch('swing_zone.find_zone',side_effect=[None,found,found,found]), \
                    patch.object(swing._engine,'step',wraps=swing._engine.step) as step, \
                    patch.object(swing._engine.pci,'step',wraps=swing._engine.pci.step) as pci:
                for i in range(4):
                    now=1_000_000_000+i*100_000_000
                    with patch.object(swing.time,'perf_counter_ns',return_value=now):
                        result=swing.process(frame,Context(i+1,0,{},now,preview_requested=False))
                    if i<3:
                        self.assertFalse(step.call_args.args[5].enabled)
                        self.assertIsNone(step.call_args.args[5].strike_box)
                        self.assertEqual(result.feedback[5],0)
                        self.assertEqual(result.feedback[30],0)
                effective=step.call_args.args[5]
                self.assertTrue(effective.enabled)
                self.assertEqual(effective.zone_box,found.box)
                np.testing.assert_allclose(effective.strike_box,(.4533,.5446,.0924,.2208))
                self.assertEqual(pci.call_args.args[1].zone_box,found.box)
                with patch.object(swing.cv2,'rectangle',wraps=swing.cv2.rectangle) as rectangles:
                    swing.preview_frame(frame,swing._engine,effective,True,now,swing._zone.status)
                visible=tuple(map(round,swing.pixel_roi(effective.strike_box,1920,1080)))
                self.assertTrue(any(call.args[1:3]==(visible[:2],visible[2:])
                                    for call in rectangles.call_args_list))
                self.assertEqual(swing._settings.zone_box,self.hint,'Manual fallback remains intact')
                swing.update_settings(dict(config,swing_timing_ms=-40))
                self.assertEqual(swing._zone.box,found.box,'Timing changes do not lose alignment')
                self.assertIsNone(swing._settings.strike_box,'Expansion is not saved into manual geometry')
                # Reuse the same confirmed rectangle on the next (throttled) scan.
                with patch.object(swing.time,'perf_counter_ns',return_value=now+10_000_000):
                    swing.process(frame,Context(5,0,{},now+10_000_000,preview_requested=False))
                self.assertEqual(step.call_args.args[5].strike_box,effective.strike_box)
                swing.update_settings(dict(config,swing_auto_zone=False))
                self.assertIsNone(swing._zone.box)
                with patch.object(swing.time,'perf_counter_ns',return_value=now+20_000_000):
                    swing.process(frame,Context(6,0,{},now+20_000_000,preview_requested=False))
                self.assertIsNone(step.call_args.args[5].strike_box)
        finally:swing.close()


class SwingTests(unittest.TestCase):
    def setUp(self):
        self.engine = swing.SwingEngine()
        self.settings = swing.Settings(enabled=True)
        self.now = 1_000_000_000
        self.y = 420

    def step(self, x=960, y=None, present=True, dt=20, fresh=True, settings=None, extra=()):
        self.now += dt*1_000_000
        if y is not None:
            self.y = y
        detections = ([Detection((x-5, self.y-5, x+5, self.y+5), .9, 0)] if present else [])+list(extra)
        return self.engine.step(detections, ['ball'], 1920, 1080, self.now,
            settings or self.settings, fresh)

    def acquire(self, x=960):
        command = None
        for i in range(5):
            command = self.step(x=x, y=420+i*25)
        return command

    def test_packet_exact_contract(self):
        packet = swing.encode(0x10203040, 9, 17, 3, 7, 110, 2, 123)
        self.assertEqual(len(packet), 36)
        self.assertEqual(packet[:8], b'APSW\x03\x03\x00\x24')
        self.assertEqual(struct.unpack_from('>IIHHHI', packet, 8), (0x10203040, 9, 7, 110, 150, 17))
        self.assertEqual(packet[26:28], b'\x02\x00')
        self.assertEqual(struct.unpack_from('>H', packet, 28)[0], 123)
        self.assertEqual(packet[30:34], bytes(4))
        self.assertEqual(struct.unpack_from('>H', packet, 34)[0], sum(packet[:34]))
        for flags in (0, 1):
            neutral = swing.encode(1, 1, 1, flags)
            self.assertEqual(neutral[16:20], b'\0\0\0\0')
            self.assertEqual(neutral[28:30], b'\0\0')

    def test_packet_rejects_invalid_command(self):
        for args in ((0,1,1,0), (1,0,1,0), (1,1,1,2), (1,1,1,3),
                     (1,1,1,3,1,601), (1,1,1,0,1), (1,1,1,3,1,80,4),
                     (1,1,1,3,1,80,1,751), (1,1,1,1,0,80,1,10)):
            with self.subTest(args=args), self.assertRaises(ValueError):
                swing.encode(*args)

    def test_settings_strict_validation(self):
        self.assertEqual(swing.Settings.read({}), swing.Settings())
        for confidence in (.01,.02,.03,.04):
            self.assertEqual(swing.Settings.read({'swing_confidence':confidence}).confidence,confidence)
        for value in ({'swing_enabled':1}, {'swing_confidence':float('nan')},
                      {'swing_confidence':.009},
                      {'swing_button':1.2}, {'swing_revision':True}, {'swing_timing_ms':-301},
                      {'swing_lead_ms':501}, {'swing_pulse_ms':39}, {'swing_pulse_ms':601}, {'swing_cooldown_ms':799},
                      {'swing_late_grace_ms':151}, {'swing_late_grace_ms':-1},
                      {'swing_pitch_box':[.9,.1,.2,.2]}, {'swing_zone_box':[0,0,0,.2]},
                      {'swing_edit_box':3}, {'swing_zone_box':['0',0,.2,.2]}):
            with self.subTest(value=value), self.assertRaises(ValueError):
                swing.Settings.read(value)

    def test_supported_model_targets(self):
        self.assertTrue(swing.supported_model(['baseball'], frozenset([0])))
        self.assertTrue(swing.supported_model(['person','Ball'], frozenset([1])))
        self.assertFalse(swing.supported_model(['person','ball'], frozenset([0,1])))
        self.assertFalse(swing.supported_model(['bobber'], frozenset([0])))
        self.assertFalse(swing.supported_model(['ball'], frozenset()))

    def test_neutral_handshake_and_four_point_acquisition(self):
        self.assertEqual(self.step(y=420).flags, 0)
        for y in (445,470,495):
            self.assertNotEqual(self.step(y=y).flags, 3)
        command = self.step(y=520)
        self.assertEqual((command.flags, command.action), (3,1))
        self.assertTrue(0 <= command.wait_ms <= 75)
        self.assertTrue(self.engine.prediction.strike)

    def test_waits_for_near_deadline_before_consuming_a_changing_pitch(self):
        for y in (420,445,470,495):
            self.step(y=y)
        first_capture = self.now+20_000_000
        early_contact = first_capture+240_000_000
        predicted = swing.Prediction(early_contact,960,734,3,True,(0,1))
        with patch.object(self.engine.track,'predict',return_value=predicted):
            self.assertEqual(self.step(y=520).flags,0)
        self.assertFalse(self.engine.pitch_spent)
        self.assertIsNone(self.engine.pending)
        # This shift used to cancel an early 120-ms queue and consume the pitch.
        revised = dataclasses.replace(predicted,contact_ns=early_contact+80_000_000)
        requested_due = revised.contact_ns-self.settings.lead_ms*1_000_000
        with patch.object(self.engine.track,'predict',return_value=revised):
            while self.now+20_000_000 < requested_due-75_000_000:
                self.assertEqual(self.step(y=self.y+25).flags,0)
                self.assertFalse(self.engine.pitch_spent)
            command = self.step(y=self.y+25)
        self.assertEqual((command.flags,command.action),(3,1))
        self.assertTrue(0 <= command.wait_ms <= 75)
        self.assertEqual(self.engine.pending[0],requested_due,
            'Queue later without moving the requested button deadline')
        self.assertTrue(self.engine.pitch_spent)

    def test_leaves_acquisition_roi_after_lock(self):
        self.settings = dataclasses.replace(self.settings, lead_ms=0)
        self.acquire()
        for y in (545,570,595,620,645):
            command = self.step(y=y)
        self.assertGreater(self.engine.track.box[1], .55*1080)
        self.assertEqual(command.flags, 3)
        self.assertEqual(self.engine.action, 1)

    def test_pitch_roi_only_gates_acquisition(self):
        for i in range(10):
            command = self.step(x=300, y=420+i*25)
            self.assertNotEqual(command.flags,3)
        self.assertFalse(self.engine.track.samples)
        self.settings = dataclasses.replace(self.settings, pitch_window=False, strikes_only=False)
        self.engine = swing.SwingEngine()
        self.assertEqual(self.acquire(x=300).flags,3)

    def test_stationary_and_small_jitter_never_swing(self):
        for i in range(200):
            self.assertNotEqual(self.step(y=420+(i%3)-1).flags,3)
        self.assertEqual(self.engine.action,0)
        self.assertFalse(self.engine.track.confirmed)

    def test_candidate_requires_three_consistent_measured_positions(self):
        self.step(y=420)  # neutral handshake
        self.step(y=445)
        self.assertFalse(self.engine.track.confirmed)
        self.step(y=470)
        self.assertFalse(self.engine.track.confirmed)
        self.assertIsNone(self.engine.prediction)
        self.assertEqual(self.step(y=495).flags,0)
        self.assertTrue(self.engine.track.confirmed)
        self.assertIsNone(self.engine.prediction,'Confirmation is separate from the four-point contact fit')
        self.assertEqual(self.step(y=520).flags,3)

    def test_confirmation_can_finish_outside_the_release_box(self):
        self.settings=dataclasses.replace(self.settings,pitch_box=(.45,.38,.10,.05))
        self.acquire()
        self.assertTrue(self.engine.track.confirmed)
        self.assertEqual(self.engine.action,1)
        self.assertFalse(swing.inside(swing.center(self.engine.track.box),swing.pixel_roi(self.settings.pitch_box,1920,1080)))

    def test_slow_motion_accumulates_across_more_than_three_frames(self):
        track=swing.BallTrack()
        for i in range(7):
            y=420+i*.55
            track.observe(Detection((955,y-4,965,y+4),.9,0),self.now+i*20_000_000)
            track.confirm(1080)
        self.assertTrue(track.confirmed,'Subpixel movement can establish a coherent release before timeout')

    def test_duplicate_positions_do_not_discard_accumulated_motion(self):
        track=swing.BallTrack()
        for i,y in enumerate((420,420.8,420.8,421.6,422.4,422.4,423.2)):
            track.observe(Detection((955,y-4,965,y+4),.9,0),self.now+i*16_000_000)
            track.confirm(1080)
        self.assertTrue(track.confirmed)

    def test_single_box_jump_or_reversing_jitter_cannot_use_slow_confirmation(self):
        for positions in ((420,424,424,424,424,424),(420,420,420,424,424,424),
                          (420,422,419,421,419,422),(420,421,420,419,420,421)):
            track=swing.BallTrack()
            for i,y in enumerate(positions):
                track.observe(Detection((955,y-4,965,y+4),.9,0),self.now+i*20_000_000)
                track.confirm(1080)
            self.assertFalse(track.confirmed,positions)

    def test_recorded_slow_release_confirms_before_60ms_without_invented_samples(self):
        fixture=json.loads((ROOT/'tests/fixtures/swing-slow-release.json').read_text())
        self.settings=swing.Settings(**fixture['settings'])
        self.engine.step([],['ball'],1920,1080,self.now-20_000_000,self.settings)
        confirmed=None
        for row in fixture['rows']:
            stamp=self.now+round(row['ms']*1e6)
            self.engine.step([Detection(**d) for d in row['detections']],['ball'],1920,1080,
                stamp,self.settings)
            if self.engine.track.confirmed:
                confirmed=row['ms'];break
        self.assertIsNotNone(confirmed)
        self.assertLess(confirmed,60,'Original three-frame rule delayed this measured pitch by 435 ms')
        self.assertEqual(len(self.engine.track.samples),4)

    def test_reversing_candidate_does_not_confirm(self):
        self.step(y=420)
        for y in (445,470,445):
            self.assertEqual(self.step(y=y).flags,0)
        self.assertFalse(self.engine.track.confirmed)
        self.assertIsNone(self.engine.prediction)

    def test_missing_candidate_restarts_acquisition_inside_the_box(self):
        self.step(y=420);self.step(y=445);self.step(y=470)
        self.step(present=False)
        self.assertFalse(self.engine.track.samples)
        self.step(x=200,y=495)
        self.assertFalse(self.engine.track.samples,'A lost candidate cannot restart outside the acquisition box')
        self.assertEqual(self.engine.action,0)

    def test_stationary_candidate_expires_for_a_new_release(self):
        self.step(y=420)
        for _ in range(7):
            self.step(y=420)
        self.assertFalse(self.engine.track.confirmed)
        self.step(x=1150,y=420)
        self.assertEqual(len(self.engine.track.samples),1)
        self.assertEqual(swing.center(self.engine.track.box),(1150,420))

    def test_readout_measures_units_and_subtracts_frame_processing_age(self):
        self.acquire()
        first=swing.tracking_readout(self.engine,self.settings,True,self.now)
        later=swing.tracking_readout(self.engine,self.settings,True,self.now+15_000_000)
        self.assertEqual(first['state'],'Tracking - quadratic')
        self.assertEqual(first['center'],(960,520))
        self.assertEqual(first['radius_px'],5)
        self.assertEqual(first['confidence'],.9)
        self.assertAlmostEqual(first['speed_px_s'],1250)
        self.assertAlmostEqual(first['contact_ms']-later['contact_ms'],15)
        self.assertAlmostEqual(first['swing_ms']-later['swing_ms'],15)
        self.assertAlmostEqual(first['contact_ms']-first['swing_ms'],self.settings.lead_ms)
        self.assertEqual(first['contact_x'],self.engine.prediction.x)

    def test_unknown_and_stale_readouts_never_fabricate_a_countdown(self):
        no_model=swing.tracking_readout(self.engine,self.settings,False,self.now)
        self.assertEqual(no_model['state'],'Choose a ball model')
        self.assertTrue(all(v is None for k,v in no_model.items() if k!='state'))
        self.assertIn('Contact in: -- ms', ' '.join(swing.readout_lines(no_model)))
        self.acquire()
        stale=swing.tracking_readout(self.engine,self.settings,True,self.now+75_000_000)
        self.assertIsNone(stale['center'])
        self.assertIsNone(stale['contact_ms'])
        self.step(present=False)
        gap=swing.tracking_readout(self.engine,self.settings,True,self.now)
        self.assertEqual(gap['state'],'Detection gap')
        self.assertIsNone(gap['center'])
        self.assertIsNone(gap['contact_ms'])
        self.assertIsNone(gap['swing_ms'])

    def test_disabled_preview_estimates_contact_without_promising_a_swing(self):
        self.settings=dataclasses.replace(self.settings,enabled=False)
        self.acquire()
        values=swing.tracking_readout(self.engine,self.settings,True,self.now)
        self.assertIsNotNone(values['contact_ms'])
        self.assertIsNone(values['swing_ms'])
        self.assertEqual(self.engine.action,0)

    def test_outside_zone_estimate_has_no_swing_countdown(self):
        self.acquire(x=1200)
        values=swing.tracking_readout(self.engine,self.settings,True,self.now)
        self.assertIsNotNone(values['contact_ms'])
        self.assertIsNone(values['swing_ms'])

    def test_rendering_readouts_never_modifies_tracking_or_capture(self):
        self.acquire()
        before=(self.engine.action,self.engine.pending,list(self.engine.track.samples))
        for height,width in ((480,854),(720,1280),(1080,1920)):
            frame=np.zeros((height,width,3),np.uint8)
            preview=swing.preview_frame(frame,self.engine,self.settings,True,self.now)
            self.assertEqual(preview.shape,frame.shape)
            self.assertFalse(frame.any())
            self.assertTrue(preview.any())
        self.assertEqual(before,(self.engine.action,self.engine.pending,list(self.engine.track.samples)))

    def test_outside_and_boundary_uncertainty_reject_strike(self):
        self.assertNotEqual(self.acquire(x=1200).flags,3)
        self.assertFalse(self.engine.prediction.strike)
        self.engine = swing.SwingEngine()
        self.assertNotEqual(self.acquire(x=.4*1920+1).flags,3)
        self.assertFalse(self.engine.prediction.strike)

    def test_unconfirmed_jump_and_second_ball_do_not_swing(self):
        self.step(y=420); self.step(y=445); self.step(y=470)
        self.assertNotEqual(self.step(x=1200,y=495).flags,3)
        self.assertEqual(self.engine.action,0)
        self.engine = swing.SwingEngine()
        second = Detection((990,415,1000,425),.9,0)
        for _ in range(6):
            self.assertNotEqual(self.step(y=420,extra=[second]).flags,3)
        self.assertFalse(self.engine.track.samples)

    # Stress cancellation beyond the 75-ms observation grace with the legacy
    # longer queue; production now normally reaches its button deadline first.
    @patch.object(swing, 'MAX_SCHEDULE_MS', 150)
    def test_lost_track_cancels_and_pitch_stays_consumed(self):
        self.settings = dataclasses.replace(self.settings, lead_ms=40)
        self.assertEqual(self.acquire().flags,3)
        due = self.engine.pending[0]
        self.assertEqual(self.step(present=False).flags,3)
        self.assertEqual(self.engine.pending[0],due,'A brief miss cannot reschedule the accepted action')
        self.assertEqual(self.step(present=False).flags,3)
        self.assertEqual(self.step(present=False).flags,3)
        self.assertEqual(self.step(present=False).flags,0,'A gap beyond 75 ms cancels')
        self.assertIsNone(self.engine.pending)
        for i in range(160):
            self.assertEqual(self.step(y=420+(i%4)*25).flags,0,
                'Cancellation must stay neutral even if an earlier packet was coalesced')
        self.assertEqual(self.engine.action,1)
        self.assertTrue(self.engine.pitch_spent)

    def test_brief_detection_gap_never_creates_an_action(self):
        self.step(y=420)
        self.step(y=445)
        self.assertEqual(self.step(present=False).flags,0)
        self.assertEqual(self.engine.action,0)
        self.assertIsNone(self.engine.pending)

    @patch.object(swing, 'MAX_SCHEDULE_MS', 150)
    def test_brief_fit_loss_retains_only_the_original_schedule(self):
        self.settings=dataclasses.replace(self.settings,lead_ms=40)
        original=self.acquire()
        due=self.engine.pending[0]
        with patch.object(self.engine.track,'predict',return_value=None):
            for y in (545,570,595):
                command=self.step(y=y)
                self.assertEqual((command.flags,command.action),(3,original.action))
                self.assertEqual(self.engine.pending[0],due)
                self.assertIn('brief trajectory gap',self.engine.message)
            self.assertEqual(self.step(y=620).flags,0)
            self.assertIn('estimate lost',self.engine.message)
        self.assertEqual(self.engine.action,1)
        self.assertIsNone(self.engine.pending)

    def test_changed_valid_prediction_still_cancels_immediately(self):
        for outside,shift in ((True,0),(False,100_000_000)):
            self.engine=swing.SwingEngine()
            self.settings=dataclasses.replace(self.settings,lead_ms=120)
            self.assertEqual(self.acquire().flags,3)
            revised=dataclasses.replace(self.engine.prediction,strike=not outside,
                contact_ns=self.engine.prediction.contact_ns+shift)
            with patch.object(self.engine.track,'predict',return_value=revised):
                self.assertEqual(self.step(y=545).flags,0)
            self.assertIsNone(self.engine.pending)

    def test_cancelled_schedule_keeps_measured_pci_track_after_neutral_interval(self):
        self.settings=dataclasses.replace(self.settings,lead_ms=120,pci_enabled=True)
        self.assertEqual(self.acquire().flags,3)
        revised=dataclasses.replace(self.engine.prediction,strike=False)
        with patch.object(self.engine.track,'predict',return_value=revised):
            self.assertEqual(self.step(y=545).flags,0)
        self.assertIsNone(self.engine.pending)
        self.assertTrue(self.engine.track.confirmed)
        self.assertTrue(self.engine.pitch_spent)
        for y in (560,575,590,605):
            self.assertEqual(self.step(y=y).flags,0)
            self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1920,1080,self.now))
        for y in (620,635,650):
            self.assertEqual(self.step(y=y).flags,0)
            self.assertIsNotNone(self.engine.pci.step(self.engine,self.settings,1920,1080,self.now))
        self.assertEqual(self.engine.action,1,'Tracking after cancellation cannot create another swing')
        self.assertIsNone(self.engine.pending)
        readout=swing.tracking_readout(self.engine,self.settings,True,self.now)
        self.assertIsNotNone(readout['center'])
        self.assertIsNone(readout['swing_ms'],'Cancelled pitches must not advertise a new swing countdown')

    @patch.object(swing, 'MAX_SCHEDULE_MS', 150)
    def test_mixed_fit_and_detection_gaps_share_one_time_limit(self):
        self.settings=dataclasses.replace(self.settings,lead_ms=40)
        self.acquire()
        with patch.object(self.engine.track,'predict',return_value=None):
            for y in (545,570,595): self.assertEqual(self.step(y=y).flags,3)
        self.assertEqual(self.step(present=False).flags,0)
        self.assertIsNone(self.engine.pending)

    def test_ambiguous_candidate_cancels_without_gap_grace(self):
        self.acquire()
        unexpected=Detection((200,200,215,215),.9,0)
        self.assertEqual(self.step(present=False,extra=[unexpected]).flags,0)
        self.assertIsNone(self.engine.pending)

    def test_accelerating_screen_trajectory_can_schedule(self):
        self.settings=dataclasses.replace(self.settings,lead_ms=40)
        issued=[]
        for index in range(6):
            command=self.step(y=420+6*index+7*index*index)
            if command.flags==3:issued.append(command)
        self.assertTrue(issued,'Measured screen acceleration must not reject a clean pitch')
        self.assertEqual({command.action for command in issued},{1})
        self.assertTrue(self.engine.prediction.strike)

    def test_projected_curved_motion_predicts_screen_crossing(self):
        track = swing.BallTrack()
        for t in range(0, 101, 20):
            depth = 1-t/400
            x, y = 960+.1*t/depth, 420+(.2*t+.003*t*t)/depth
            track.observe(Detection((x-5,y-5,x+5,y+5), .9, 0), 1_000_000_000+t*1_000_000)
            track.confirm(1080)
        prediction = track.predict(1920, 1080, self.settings)
        target = (.52+.32/2)*1080-420
        contact = max(np.roots((.003,.2+target/400,-target)))
        self.assertIsNotNone(prediction)
        self.assertEqual(prediction.model, 'perspective')
        self.assertAlmostEqual((prediction.contact_ns-1_000_000_000)/1e6, contact, delta=1)
        self.assertTrue(prediction.strike)

    def test_recorded_retro_pitch_predicts_before_the_measured_line_crossing(self):
        fixture = json.loads((ROOT/'tests/fixtures/mlb_retro_pitch.json').read_text())
        settings = dataclasses.replace(self.settings, zone_box=tuple(fixture['zone_box']),
            pitch_box=tuple(fixture['pitch_box']), lead_ms=120)
        plane = (settings.zone_box[1]+settings.zone_box[3]/2)*fixture['height']
        rows = fixture['samples']
        crossing = None
        for a, b in zip(rows, rows[1:]):
            if a['center'][1] < plane <= b['center'][1]:
                crossing = a['ms']+(b['ms']-a['ms'])*(plane-a['center'][1])/(b['center'][1]-a['center'][1])
                break
        self.assertIsNotNone(crossing)
        track = swing.BallTrack()
        earliest = None
        for row in rows:
            track.observe(Detection(tuple(row['box']), .9, 0), 1_000_000_000+round(row['ms']*1e6))
            track.confirm(fixture['height'])
            prediction = track.predict(fixture['width'], fixture['height'], settings)
            if prediction is not None and earliest is None:
                earliest = (row, prediction)
        self.assertIsNotNone(earliest)
        row, prediction = earliest
        self.assertLess(row['ms'], crossing-150, 'Acquire a usable estimate before the swing lead is exhausted')
        self.assertIn(prediction.model, ('perspective', 'size + motion'))
        self.assertAlmostEqual((prediction.contact_ns-1_000_000_000)/1e6, crossing, delta=45)
        self.assertTrue(prediction.strike)

    def expanding_track(self, size_mode='growing', scale=1):
        track = swing.BallTrack()
        for index, t in enumerate(range(0, 81, 20)):
            depth = 1-t/400
            x, y = scale*(960+.1*t/depth), scale*(600+(-.6*t+.004*t*t)/depth)
            radius = scale*6/depth
            if size_mode == 'constant': radius = scale*6
            if size_mode == 'shrinking': radius = scale*6*depth
            if size_mode == 'jumping' and index == 3: radius *= 1.6
            half_width = radius*2.5 if size_mode == 'elongated' else radius
            track.observe(Detection((x-half_width,y-radius,x+half_width,y+radius), .9, 0),
                1_000_000_000+t*1_000_000)
            track.confirm(round(1080*scale))
        return track

    def test_expansion_constrains_depth_before_position_only_fit(self):
        settings = dataclasses.replace(self.settings, zone_box=(.4, 550/1080, .2, 200/1080))
        for scale in (1, 2/3, 4/9):
            with self.subTest(scale=scale):
                track = self.expanding_track(scale=scale)
                prediction = track.predict(round(1920*scale), round(1080*scale), settings)
                crossing = max(np.roots((.004, -.6+50/400, -50)))
                self.assertEqual(len(track.samples), 5)
                self.assertIsNotNone(prediction)
                self.assertEqual(prediction.model, 'size + motion')
                self.assertLess(prediction.velocity[1], 0, 'Predict while the ball is still rising')
                self.assertAlmostEqual((prediction.contact_ns-1_000_000_000)/1e6, crossing, delta=1)
                self.assertAlmostEqual(prediction.radius_rate, scale*6/400/(1-80/400)**2*1000)

    def test_unreliable_box_sizes_do_not_supply_approach_estimate(self):
        settings = dataclasses.replace(self.settings, zone_box=(.4, 550/1080, .2, 200/1080))
        for mode in ('constant', 'shrinking', 'jumping', 'elongated'):
            with self.subTest(mode=mode):
                prediction = self.expanding_track(mode).predict(1920, 1080, settings)
                self.assertTrue(prediction is None or prediction.model != 'size + motion')
                if prediction is not None:
                    self.assertIsNone(prediction.radius_rate)

    def test_growing_stationary_box_cannot_trigger_a_swing(self):
        for index in range(30):
            self.now += 20_000_000
            radius = 5+index*.3
            detection = Detection((960-radius,420-radius,960+radius,420+radius), .9, 0)
            command = self.engine.step([detection], ['ball'], 1920, 1080, self.now, self.settings)
            self.assertEqual(command.flags, 0)
        self.assertEqual(self.engine.action, 0)

    def test_size_history_expires_and_clears_with_positions(self):
        track = self.expanding_track()
        for t in range(100, 501, 20):
            track.observe(Detection((955,595,965,605), .9, 0), 1_000_000_000+t*1_000_000)
        self.assertEqual(len(track.samples), len(track.sizes))
        self.assertLessEqual(track.samples[-1][0]-track.samples[0][0], 240_000_000)
        track.clear()
        self.assertFalse(track.samples)
        self.assertFalse(track.sizes)

    def test_approach_readout_is_blank_during_detection_gap(self):
        self.engine.track = self.expanding_track()
        self.settings = dataclasses.replace(self.settings, zone_box=(.4, 550/1080, .2, 200/1080))
        self.engine.prediction = self.engine.track.predict(1920,1080,self.settings)
        self.engine.measured_this_frame = True
        now = self.engine.track.last_ns
        visible = swing.tracking_readout(self.engine,self.settings,True,now)
        self.assertGreater(visible['radius_rate_px_s'],0)
        self.assertEqual(visible['state'],'Tracking - size + motion')
        self.engine.measured_this_frame = False
        missing = swing.tracking_readout(self.engine,self.settings,True,now+20_000_000)
        self.assertIsNone(missing['radius_rate_px_s'])
        self.assertIn('Growth: -- px/s',' '.join(swing.readout_lines(missing)))

    def test_recorded_expanding_pitch_schedules_before_deadline(self):
        fixture = json.loads((ROOT/'tests/fixtures/mlb_retro_expanding_pitch.json').read_text())
        engine = swing.SwingEngine()
        settings = swing.Settings(**fixture['settings'])
        first = None
        for row in fixture['frames']:
            now = 1_000_000_000+round(row['ms']*1e6)
            command = engine.step([Detection(tuple(d['box']),d['confidence'],d['label'])
                for d in row['detections']], ['ball'],1920,1080,now,settings,
                fresh=row['age_ms']<75,decision_ns=now+round(row['age_ms']*1e6))
            if command.flags == 3 and first is None:
                first = (row['ms'], engine.prediction)
            self.assertFalse(engine.message.startswith('Swing cancelled'))
        self.assertIsNotNone(first, 'Size growth must recover this previously skipped pitch')
        self.assertLess(first[0], 250)
        self.assertEqual(first[1].model, 'size + motion')
        self.assertGreater(first[1].radius_rate, 0)
        self.assertEqual(engine.action, 1, 'Exactly one action per measured pitch')

    def test_rising_curve_predicts_its_later_descending_crossing(self):
        settings = dataclasses.replace(self.settings, zone_box=(.4, 550/1080, .2, 200/1080))
        track = swing.BallTrack()
        for t in range(0, 61, 20):
            x, y = 960+.5*t, 600-.4*t+.003*t*t
            track.observe(Detection((x-5,y-5,x+5,y+5), .9, 0), 1_000_000_000+t*1_000_000)
            track.confirm(1080)
        prediction = track.predict(1920, 1080, settings)
        crossing = max(np.roots((.003, -.4, -50)))
        self.assertIsNotNone(prediction, 'A rising arc can predict its later descent before its apex')
        self.assertLess(prediction.velocity[1], 0)
        self.assertEqual(prediction.model, 'quadratic')
        self.assertAlmostEqual((prediction.contact_ns-1_000_000_000)/1e6, crossing, delta=1)
        self.assertTrue(prediction.strike)

    def test_rising_perspective_curve_predicts_before_apex(self):
        settings = dataclasses.replace(self.settings, zone_box=(.4, 550/1080, .2, 200/1080))
        track = swing.BallTrack()
        for t in range(0, 81, 16):
            depth = 1-t/400
            x, y = 960+.08*t/depth, 600+(-.6*t+.004*t*t)/depth
            track.observe(Detection((x-5,y-5,x+5,y+5), .9, 0), 1_000_000_000+t*1_000_000)
            track.confirm(1080)
        prediction = track.predict(1920, 1080, settings)
        crossing = max(np.roots((.004, -.6+50/400, -50)))
        self.assertIsNotNone(prediction)
        self.assertLess(prediction.velocity[1], 0)
        self.assertEqual(prediction.model, 'perspective')
        self.assertAlmostEqual((prediction.contact_ns-1_000_000_000)/1e6, crossing, delta=1)

    def test_horizontal_motion_without_vertical_crossing_has_no_estimate(self):
        track = swing.BallTrack()
        for t in range(0, 81, 20):
            x, y = 960+.5*t, 600
            track.observe(Detection((x-5,y-5,x+5,y+5), .9, 0), 1_000_000_000+t*1_000_000)
            track.confirm(1080)
        with np.errstate(divide='raise', invalid='raise'):
            self.assertIsNone(track.predict(1920, 1080, self.settings))

    def test_recorded_rising_pitch_keeps_early_measurements_through_gaps(self):
        fixture = json.loads((ROOT/'tests/fixtures/mlb_retro_rising_pitch.json').read_text())
        settings = swing.Settings(**fixture['settings'])
        engine = swing.SwingEngine()
        queued_at = None
        retained_span = None
        for row in fixture['frames']:
            now = 1_000_000_000+round(row['ms']*1e6)
            command = engine.step([Detection(tuple(d['box']), d['confidence'], d['label'])
                for d in row['detections']], ['ball'],fixture['width'],fixture['height'],
                now,settings,fresh=row['age_ms']<75,decision_ns=now+round(row['age_ms']*1e6))
            if command.flags == 3 and queued_at is None:
                queued_at = row['ms']
                retained_span = (engine.track.samples[-1][0]-engine.track.samples[0][0])/1e6
            self.assertFalse(engine.message.startswith('Swing cancelled'))
        self.assertIsNotNone(queued_at, 'This measured curve was previously rejected until its deadline passed')
        self.assertLess(queued_at, 550)
        self.assertGreater(retained_span, 180, 'Brief detection gaps must not discard all early arc measurements')
        self.assertLessEqual(retained_span, 240)
        self.assertEqual(engine.action, 1)

    def test_curved_path_projected_outside_zone_is_rejected(self):
        self.settings=dataclasses.replace(self.settings,lead_ms=40)
        for index in range(6):
            self.assertEqual(self.step(x=1000+8*index*index,y=420+6*index+7*index*index).flags,0)
        self.assertEqual(self.engine.action,0)

    def test_stale_and_repeated_frame_cancel_pending(self):
        for kwargs in ({'fresh':False}, {'dt':200}, {'dt':0}):
            self.engine = swing.SwingEngine()
            self.acquire()
            self.assertEqual(self.step(y=545,**kwargs).flags,0)
            self.assertIsNone(self.engine.pending)
            self.assertTrue(self.engine.pitch_spent)

    def test_cooldown_and_ball_clear_both_required(self):
        self.settings = dataclasses.replace(self.settings, pitch_window=False)
        self.acquire()
        for i in range(140):
            self.step(y=min(900,545+i*25))
        self.assertEqual(self.engine.action,1)
        self.assertTrue(self.engine.pitch_spent)
        for _ in range(20):
            self.step(present=False)
        self.assertFalse(self.engine.pitch_spent)
        command = self.acquire()
        self.assertEqual((command.flags,command.action),(3,2))

    def test_result_marker_outside_release_box_does_not_block_next_pitch(self):
        self.acquire()
        for _ in range(140):
            self.step(x=300, y=800)
        self.assertFalse(self.engine.pitch_spent)
        self.assertEqual(self.engine.action, 1, 'Outside-ROI markers cannot start a new pitch')
        self.assertEqual(self.acquire().action, 2)

    def test_started_pulse_survives_contact_crossing_and_batter_occlusion(self):
        self.acquire()
        due = self.engine.pending[0]
        while self.now < due:
            self.now += 10_000_000
        self.assertEqual(self.step(y=900).flags, 3, 'A passed contact line must not shorten the button press')
        self.assertEqual(self.step(present=False).flags, 3)
        self.assertEqual(self.engine.action, 1)
        self.now = due+self.settings.pulse_ms*1_000_000
        self.assertEqual(self.step(present=False).flags, 0, 'Pulse remains bounded by its original deadline')

    def test_processing_time_can_put_receiver_past_swing_deadline(self):
        self.acquire()
        due = self.engine.pending[0]
        self.now += 20_000_000
        self.assertLess(self.now, due)
        command = self.engine.step([], ['ball'], 1920, 1080, self.now, self.settings,
            decision_ns=due+5_000_000)
        self.assertEqual(command.flags, 3)
        self.assertIn('pulse sent', self.engine.message)

    def test_immediate_swing_pulse_starts_at_decision_not_old_capture_time(self):
        self.settings = dataclasses.replace(self.settings, lead_ms=180)
        for index in range(4):
            self.step(y=420+index*25)
        self.now += 20_000_000
        command = self.engine.step([Detection((955,515,965,525), .9, 0)], ['ball'],
            1920, 1080, self.now, self.settings, decision_ns=self.now+10_000_000)
        self.assertEqual(command.flags, 3)
        self.assertEqual(self.engine.pending[0], self.now+10_000_000)
        self.assertEqual(command.wait_ms, 10, 'Native router subtracts this frame age once')

    def test_disable_or_stale_frame_still_cancels_started_pulse(self):
        for stale in (False, True):
            self.engine = swing.SwingEngine()
            self.acquire()
            self.now = self.engine.pending[0]
            settings = self.settings if stale else dataclasses.replace(self.settings, enabled=False)
            self.assertEqual(self.step(present=False, fresh=not stale, settings=settings).flags, 0)
            self.assertIsNone(self.engine.pending)

    def test_pending_id_and_first_schedule_remain_constant(self):
        initial = self.acquire()
        due = self.engine.pending[0]
        for y in (545,570):
            command = self.step(y=y)
            self.assertEqual(command.action, initial.action)
            self.assertEqual(self.engine.pending[0],due)
            self.assertLess(command.wait_ms,initial.wait_ms)

    def test_signed_timing_changes_schedule(self):
        waits = []
        for timing in (-20,0,20):
            self.engine = swing.SwingEngine()
            self.settings = dataclasses.replace(self.settings,timing_ms=timing)
            waits.append(self.acquire().wait_ms)
        self.assertEqual([waits[1]-waits[0], waits[2]-waits[1]],[20,20])

    def test_late_detection_grace_is_bounded_and_requires_future_contact(self):
        for overdue, contact_future, grace, expected in ((60,200,75,3),(76,200,75,0),(60,200,0,0),(60,-1,75,0)):
            with self.subTest(overdue=overdue,contact_future=contact_future,grace=grace):
                self.engine=swing.SwingEngine()
                self.settings=dataclasses.replace(swing.Settings(enabled=True), late_grace_ms=grace,
                    lead_ms=contact_future+overdue, timing_ms=0)
                for y in (420,445,470,495): self.step(y=y)
                predicted=swing.Prediction(self.now+20_000_000+contact_future*1_000_000,960,734,3,True,(0,1))
                with patch.object(self.engine.track,'predict',return_value=predicted):
                    command=self.step(y=520)
                self.assertEqual(command.flags,expected)
                if expected==3:
                    self.assertEqual(command.wait_ms,0)
                    self.assertIn('Late-track recovery',self.engine.message)
                else: self.assertIn('after requested swing',self.engine.message)

    def test_full_swing_packet_uses_bounded_duration(self):
        self.assertEqual(struct.unpack_from('>H',swing.encode(1,1,1,3,1),18)[0],350)
        self.assertEqual(struct.unpack_from('>H',swing.encode(1,1,1,3,1,600),18)[0],600)
        self.assertEqual(swing.encode(1,1,1,8)[5],8)

    def test_disable_edit_and_model_absence_neutral(self):
        self.acquire()
        self.assertEqual(self.step(settings=dataclasses.replace(self.settings,enabled=False)).flags,0)
        self.assertTrue(self.engine.pitch_spent)
        self.assertEqual(self.step(settings=dataclasses.replace(self.settings,edit_box=1)).flags,0)
        command = self.engine.step([],[],1920,1080,self.now,self.settings,model_ready=False)
        self.assertEqual(command.flags,0)
        self.assertIn('Setup only',self.engine.message)

    def test_epoch_reset_keeps_consumed_pitch_lockout(self):
        self.acquire()
        self.engine.reset_epoch()
        self.assertEqual(self.engine.action,0)
        self.assertTrue(self.engine.pitch_spent)
        for i in range(20):
            self.assertNotEqual(self.step(y=420+(i%4)*25).flags,3)

    def test_detection_preview_tracks_without_enabling_output(self):
        self.settings = dataclasses.replace(self.settings,enabled=False)
        for i in range(5):
            command = self.step(y=420+i*25)
            self.assertEqual(command.flags,0)
        self.assertIsNotNone(self.engine.prediction)
        self.assertEqual(self.engine.action,0)
        self.assertFalse(self.engine.pitch_spent)

    def test_missing_interval_does_not_include_stale_time(self):
        self.acquire()
        self.step(present=False)
        for _ in range(10):
            self.step(present=False)
        self.step(present=False,dt=3000,fresh=False)
        self.step(present=False)
        self.step(present=False)
        self.assertTrue(self.engine.pitch_spent)
        for _ in range(20):
            self.step(present=False)
        self.assertFalse(self.engine.pitch_spent)


class PciTests(unittest.TestCase):
    def setUp(self):
        self.engine = swing.SwingEngine()
        self.settings = swing.Settings(enabled=True, pci_enabled=True,
            zone_box=(.25,.25,.5,.5), pci_lead_ms=0, pci_smoothing_ms=0,
            pci_x_range=70, pci_y_range=70)  # Preserve the legacy calibration exercised below.
        self.now = 1_000_000_000

    def test_recorded_breaking_pitches_do_not_freeze_pci_before_the_break(self):
        fixture=json.loads((ROOT/'tests/fixtures/swing-breaking-pitches.json').read_text())
        for flight in fixture['flights']:
            engine=swing.SwingEngine()
            settings=swing.Settings(**flight['settings'])
            issued=[];early_pci=False;held=None
            for row in flight['frames']:
                before=engine.action
                engine.step([Detection(**d) for d in row['detections']],['ball'],fixture['width'],fixture['height'],
                    row['captured_ns'],settings,row['age_ms']<75,decision_ns=row['processed_ns'])
                axes=engine.pci.step(engine,settings,fixture['width'],fixture['height'],row['processed_ns'],row['age_ms']<75)
                elapsed=(row['captured_ns']-flight['first_ball_ns'])/1e6
                if axes is not None and elapsed<150:early_pci=True
                if before!=engine.action:issued.append(elapsed)
                if held is None and engine.pci.holding:held=engine.pci.target
            self.assertTrue(early_pci,'Swing validation must not disable earlier PCI tracking')
            if flight['index']==0:
                self.assertEqual(issued,[],'The later measured trajectory stays outside the zone')
            else:
                self.assertEqual(len(issued),1,'Only one action per measured pitch')
                if flight['index'] in (4,5,8):
                    self.assertGreater(issued[0],250,'Reject the original 62–109 ms release-frame commitments')
                    self.assertGreater(held[1],700,'Follow the measured downward break instead of holding the early high point')

    def test_rising_ball_needs_stable_independent_depth_before_commit(self):
        track=swing.BallTrack()
        base=1_000_000_000
        predicted=swing.Prediction(base+600_000_000,500,700,3,True,(0,-.1))
        for t in range(0,61,20):
            track.observe(Detection((495,615-t*.1,505,625-t*.1),.9,0),base+t*1_000_000)
        self.assertFalse(track.ready_to_swing(predicted),'An extrapolated reversal is not observed ball drop')
        depth=dataclasses.replace(predicted,model='size + motion')
        self.assertFalse(track.ready_to_swing(depth))
        track.observe(Detection((495,607,505,617),.9,0),base+80_000_000)
        self.assertFalse(track.ready_to_swing(depth))
        track.observe(Detection((495,605,505,615),.9,0),base+100_000_000)
        self.assertTrue(track.ready_to_swing(depth),'Coherent size-derived timing can commit before the apex')
        track.observe(Detection((495,603,505,613),.9,0),base+120_000_000)
        self.assertFalse(track.ready_to_swing(dataclasses.replace(depth,contact_ns=depth.contact_ns+100_000_000)))
        self.assertFalse(track.ready_to_swing(None))
        self.assertEqual(len(track.contact_evidence),0)

    def target(self, x=500, y=500, vx=0, vy=0, settings=None, age_ms=0):
        self.engine.last_frame_ns = self.now
        self.engine.measured_this_frame = True
        self.engine.track.confirmed = True
        self.engine.track.samples.append((self.now, x, y))
        self.engine.track.velocity = (vx, vy)
        return self.engine.pci.step(self.engine, settings or self.settings,
                                   1000, 1000, self.now+age_ms*1_000_000)

    def test_center_edges_and_y_sign(self):
        for defaults in (swing.Settings(), swing.Settings.read({})):
            self.assertEqual(map_stick(750,500,500,500,250,250,defaults), (85,0))
            self.assertEqual(map_stick(500,750,500,500,250,250,defaults), (0,86))
        self.assertEqual(self.target(), (0,0))
        self.assertEqual(self.target(250,500), (-70,0))
        self.assertEqual(self.target(750,500), (70,0))
        self.assertEqual(self.target(500,250), (0,-70))
        self.assertEqual(self.target(500,750), (0,70))
        self.assertEqual(self.target(500,250,settings=dataclasses.replace(self.settings,pci_invert_y=True)), (0,70))

    def test_snap_only_publishes_axes_around_an_actual_swing(self):
        settings=dataclasses.replace(self.settings,pci_snap=True)
        self.assertIsNone(self.target(750,500,settings=settings))
        due=self.now+100_000_000
        self.engine.pending=(due,due+100_000_000)
        self.assertIsNone(self.target(750,500,settings=settings))
        self.now=due-50_000_001
        self.assertIsNone(self.target(750,500,settings=settings))
        self.now=due-50_000_000
        self.assertEqual(self.target(750,500,settings=settings),(70,0))
        self.now=due+349_000_000
        self.assertEqual(self.target(750,500,settings=settings),(70,0))
        self.assertEqual(self.engine.pci.lease_ms,1)
        self.now=due+350_000_000
        self.assertIsNone(self.target(750,500,settings=settings))
        self.assertEqual(self.engine.pending,(due,due+100_000_000),
                         'PCI mode must not reschedule the swing')

    def test_snap_respects_short_pulses_and_caps_long_ones(self):
        for pulse in (40,80,350,600):
            with self.subTest(pulse=pulse):
                self.setUp()
                settings=dataclasses.replace(self.settings,pci_snap=True,pulse_ms=pulse)
                due=self.now
                self.engine.pending=(due,due+100_000_000)
                self.assertIsNotNone(self.target(settings=settings))
                self.now=due+min(pulse,350)*1_000_000
                self.assertIsNone(self.target(settings=settings))

    def test_snap_does_not_bypass_tracking_or_output_guards(self):
        settings=dataclasses.replace(self.settings,pci_snap=True)
        self.engine.pending=(self.now,self.now+100_000_000)
        self.assertIsNotNone(self.target(settings=settings))
        for changes in ({'enabled':False},{'pci_enabled':False},{'edit_box':1}):
            self.assertIsNone(self.target(settings=dataclasses.replace(settings,**changes)))
        self.assertIsNone(self.target(settings=settings,age_ms=75))
        self.assertIsNotNone(self.target(settings=settings))
        self.engine.pending=None
        self.assertIsNone(self.target(settings=settings))

    def test_snap_jumps_directly_despite_follow_smoothing(self):
        settings=dataclasses.replace(self.settings,pci_snap=True,pci_smoothing_ms=100)
        self.engine.pending=(self.now+40_000_000,self.now+100_000_000)
        self.assertEqual(self.target(250,500,settings=settings),(-70,0))
        self.now+=10_000_000
        self.assertEqual(self.target(750,500,settings=settings),(70,0))
        self.assertEqual(self.engine.pci.response_ms,0)

    def test_snap_packet_requires_action_and_axes(self):
        self.assertFalse(swing.Settings.read({}).pci_snap)
        self.assertTrue(swing.Settings.read({'swing_pci_snap':True}).pci_snap)
        packet=swing.encode(1,2,3,3,action=1,pci=(70,-20),pci_snap=True)
        self.assertEqual(packet[30:34],bytes((3,170,80,75)))
        for fields in ({'flags':1,'pci':(0,0)}, {'flags':3,'action':1},
                       {'flags':0}, {'flags':8}):
            with self.assertRaises(ValueError):
                swing.encode(1,2,3,**fields,pci_snap=True)

    def test_both_dimensions_tracked_independently_of_fixed_contact_line(self):
        self.engine.prediction = swing.Prediction(self.now+100_000_000,500,500,5,True,(0,0))
        self.assertEqual(self.target(500,300),(0,-56))
        self.assertEqual(self.target(500,700),(0,56))

    def test_pci_calibration_corrects_neutral_without_changing_ball_or_swing(self):
        settings=dataclasses.replace(self.settings,pci_x_offset=-4,pci_y_offset=8)
        self.assertEqual(self.target(settings=settings),(-3,6))
        self.assertEqual(self.engine.pci.target,(500,500))
        self.assertIsNone(self.engine.pending)
        self.assertEqual(self.engine.action,0)
        self.assertEqual(self.target(500,750,settings=settings),(-3,76))
        self.assertEqual(self.target(settings=dataclasses.replace(settings,pci_invert_y=True)),(-3,-6))
        # A measured contact-view offset can exceed the old 30% limit.
        # It changes only placement, leaving the observation and swing idle.
        parsed=swing.Settings.read({'swing_pci_y_offset':65})
        settings=dataclasses.replace(settings,pci_x_offset=0,pci_y_offset=parsed.pci_y_offset)
        axes=self.target(settings=settings)
        self.assertEqual(axes[0],0)
        self.assertLessEqual(abs(axes[1]-45.5),.5)
        self.assertEqual(self.engine.pci.target,(500,500))
        self.assertIsNone(self.engine.pending)
        self.assertEqual(self.engine.action,0)
        # Calibration remains resolution independent and never bypasses the
        # circle limit, disabled state, or stale-frame checks.
        settings=dataclasses.replace(settings,pci_x_range=150,pci_y_range=150)
        self.assertLessEqual(np.hypot(*self.target(750,750,settings=settings)),101)
        self.assertIsNone(self.target(settings=dataclasses.replace(settings,enabled=False)))
        self.assertIsNone(self.target(settings=settings,age_ms=75))

    def test_measured_mlb_response_reaches_cardinal_and_diagonal_targets(self):
        fixture=json.loads((ROOT/'tests/fixtures/swing-pci-static.json').read_text())
        width,height=fixture['resolution']
        x,y,w,h=fixture['zone_box']
        cx,cy,hx,hy=(x+w/2)*width,(y+h/2)*height,w*width/2,h*height/2
        settings=dataclasses.replace(self.settings,**fixture['settings'])
        for row in fixture['samples']:
            axes=map_stick(*row['center'],cx,cy,hx,hy,settings)
            for actual,expected in zip(axes,row['axes']):
                self.assertAlmostEqual(actual,expected,delta=2,
                    msg=f"Held-out measured cursor position {row['center']}")
            # Normalized calibration remains valid when preview/capture scale
            # changes; it does not depend on hard-coded 1080p pixel offsets.
            scaled=map_stick(*(v/2 for v in row['center']),cx/2,cy/2,hx/2,hy/2,settings)
            np.testing.assert_allclose(axes,scaled)

    def test_radial_mapping_zero_limits_and_override_guards(self):
        settings=dataclasses.replace(self.settings,pci_squared_response=True)
        self.assertEqual(map_stick(500,500,500,500,250,250,settings),(0,0))
        self.assertEqual(map_stick(750,500,500,500,250,250,settings),(70,0))
        axes=map_stick(5000,-5000,500,500,250,250,settings)
        self.assertAlmostEqual(np.hypot(*axes),100)
        self.assertIsNone(self.target(settings=dataclasses.replace(settings,enabled=False)))
        self.assertIsNone(self.target(settings=settings,age_ms=75))

    def test_measured_curve_projects_ball_drop_at_queued_bat_contact(self):
        start=self.now
        for t in range(0,121,20):
            self.engine.track.samples.append((start+t*1_000_000,500,400+.001*t*t))
        self.now=start+120_000_000
        self.engine.last_frame_ns=self.now
        self.engine.measured_this_frame=True
        self.engine.track.confirmed=True
        self.engine.track.velocity=(0,.22)
        self.engine.pending=(self.now+40_000_000,self.now+300_000_000)
        settings=dataclasses.replace(self.settings,lead_ms=80)
        self.engine.pci.step(self.engine,settings,1000,1000,self.now)
        self.assertTrue(self.engine.pci.projected_contact)
        self.assertAlmostEqual(self.engine.pci.target[1],457.6,places=4)
        self.assertGreater(self.engine.pci.target[1],440.8,'Downward acceleration must beat a straight-line projection')
        # Once the estimated contact time passes, do not chase the ball after
        # the bat. Only the existing bounded pulse may retain its target.
        axes=self.engine.pci.axes
        self.now+=121_000_000;self.engine.last_frame_ns=self.now
        self.engine.track.samples.append((self.now,500,800))
        self.assertEqual(self.engine.pci.step(self.engine,settings,1000,1000,self.now),axes)
        self.assertTrue(self.engine.pci.holding)
        self.assertIsNone(self.engine.pci.step(self.engine,settings,1000,1000,self.now,fresh=False))

    def test_trajectory_can_predict_a_drop_after_a_rising_apex(self):
        points=[(self.now+t*1_000_000,500+.1*t,500-.4*t+.002*t*t) for t in range(0,121,20)]
        predicted=project_ball(points,self.now+240_000_000,1000)
        self.assertIsNotNone(predicted)
        self.assertAlmostEqual(predicted[0],524,places=4)
        self.assertAlmostEqual(predicted[1],519.2,places=4)

    def test_trajectory_requires_measured_history_and_bounds_extrapolation(self):
        points=[(self.now+t*1_000_000,500+.1*t,400+.001*t*t) for t in range(0,121,20)]
        self.assertIsNone(project_ball(points[:4],self.now+150_000_000,1000))
        self.assertIsNone(project_ball(points,self.now+400_000_000,1000))
        self.assertIsNone(project_ball(points,self.now+100_000_000,1000))
        self.assertIsNone(project_ball(points[:-1]+[points[-2]],self.now+200_000_000,1000))
        bad=points.copy();bad[2]=(bad[2][0],float('nan'),400)
        self.assertIsNone(project_ball(bad,self.now+200_000_000,1000))

    def test_ball_growth_constrains_longer_perspective_forecast(self):
        points=[];sizes=[]
        for t in range(0,161,20):
            depth=1-.001*t
            points.append((self.now+t*1_000_000,500+.1*t/depth,400+(.1*t+.001*t*t)/depth))
            sizes.append((10/depth,10/depth))
        projected=project_depth(points,sizes,self.now+400_000_000,1000)
        self.assertIsNotNone(projected)
        self.assertAlmostEqual(projected[0],500+40/.6,places=4)
        self.assertAlmostEqual(projected[1],400+200/.6,places=4)
        self.assertIsNone(project_depth(points,[(10,10)]*len(points),self.now+400_000_000,1000))
        self.assertIsNone(project_depth(points,sizes,self.now+900_000_000,1000))
        bad=sizes.copy();bad[2]=(float('nan'),10)
        self.assertIsNone(project_depth(points,bad,self.now+400_000_000,1000))
        self.engine.track.samples.extend(points)
        self.engine.track.sizes.extend(sizes)
        self.engine.track.confirmed=True
        self.engine.measured_this_frame=True
        self.engine.last_frame_ns=self.now+160_000_000
        settings=dataclasses.replace(self.settings,lead_ms=80,pci_capture_delay_ms=160)
        self.engine.pci.step(self.engine,settings,1000,1000,self.engine.last_frame_ns)
        self.assertAlmostEqual(self.engine.pci.target[1],projected[1],places=4)
        self.assertIsNone(self.engine.pending,'PCI capture compensation must not issue a swing')
        self.assertEqual(self.engine.action,0)
        bad=points.copy();bad[3]=(bad[3][0],100,800)
        self.assertIsNone(project_ball(bad,self.now+200_000_000,1000))

    def test_lead_includes_processing_age_and_is_bounded(self):
        s = dataclasses.replace(self.settings,pci_lead_ms=30)
        self.assertEqual(self.target(vx=1,vy=-1,settings=s,age_ms=20), (14,-14))
        extreme = self.target(vx=1000,vy=1000,settings=dataclasses.replace(s,pci_x_range=150,pci_y_range=150))
        self.assertLessEqual(np.hypot(*extreme),101)

    def test_no_output_from_disabled_edit_stale_or_unconfirmed(self):
        for settings in (dataclasses.replace(self.settings,enabled=False),
                dataclasses.replace(self.settings,pci_enabled=False),dataclasses.replace(self.settings,edit_box=1)):
            self.assertIsNone(self.target(600,600,settings=settings))
        self.assertIsNone(self.target(age_ms=75))
        self.target(600,600)
        self.engine.track.confirmed=False
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now))
        self.assertIsNone(self.engine.pci.target)

    def test_unqualified_gap_clears_but_bounded_hold_after_commit(self):
        axes=self.target(600,600)
        self.engine.measured_this_frame=False
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now))
        self.target(600,600)
        self.engine.pending=(self.now,self.now+100_000_000)
        self.engine.measured_this_frame=False
        self.assertEqual(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now),axes)
        self.assertTrue(self.engine.pci.holding)
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now,fresh=False))
        self.target(600,600)
        self.engine.measured_this_frame=False
        self.engine.last_frame_ns=self.now+400_000_000
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now+400_000_000))

    def test_empty_gap_coasts_without_new_measurements_and_lease_cannot_renew(self):
        self.target(600,600,vx=1,vy=0)
        observed=list(self.engine.track.samples)
        self.engine.measured_this_frame=False
        self.engine.track_gap_safe=True
        self.engine.last_frame_ns=self.now+30_000_000
        axes=self.engine.pci.step(self.engine,self.settings,1000,1000,self.now+50_000_000)
        self.assertIsNotNone(axes)
        self.assertGreater(axes[0],28)
        self.assertTrue(self.engine.pci.coasting)
        self.assertEqual(self.engine.pci.lease_ms,45)
        packet=swing.encode(1,2,1,1,pci=axes,pci_ttl_ms=self.engine.pci.lease_ms)
        self.assertEqual(packet[33],45)  # host removes another 20 ms of age
        self.assertEqual(list(self.engine.track.samples),observed)
        self.assertIsNone(self.engine.pending)
        self.engine.last_frame_ns=self.now+60_000_000
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now+75_000_000))

    def test_ambiguous_gap_cancels_pci_instead_of_coasting(self):
        self.target(600,600,vx=1)
        self.engine.measured_this_frame=False
        self.engine.track_gap_safe=False
        self.assertIsNone(self.engine.pci.step(self.engine,self.settings,1000,1000,self.now+20_000_000))

    def test_epoch_and_disarm_clear_pci(self):
        self.target(600,600)
        self.engine.reset_epoch()
        self.assertIsNone(self.engine.pci.axes)
        self.target(600,600)
        self.engine.disarm('test')
        self.assertIsNone(self.engine.pci.axes)

    def test_smoothing_is_time_based_and_increases_response_time(self):
        self.target(500,500)
        self.now+=20_000_000
        result=self.target(750,500,settings=dataclasses.replace(self.settings,pci_smoothing_ms=50))
        self.assertTrue(0 < result[0] < 70)
        self.now+=20_000_000
        result2=self.target(750,500,settings=dataclasses.replace(self.settings,pci_smoothing_ms=50))
        self.assertTrue(result[0] < result2[0] < 70)

    def test_stable_contact_moves_fast_then_smooths_small_corrections(self):
        settings=dataclasses.replace(self.settings,pci_smoothing_ms=100)
        self.target(500,500,settings=settings)
        responses=[]
        with patch('swing_pci.project_ball',return_value=(750,500)):
            for _ in range(3):
                self.now+=16_666_667
                responses.append(self.target(510,500,settings=settings))
        self.assertTrue(self.engine.pci.forecast_ready)
        # Same target under fixed 100 ms smoothing reaches only 28% stick in
        # three 60 Hz frames. A validated large move must reach almost 70%.
        self.assertLess(responses[0][0],20,'One extrapolation cannot trigger fast positioning')
        self.assertGreaterEqual(responses[-1][0],65)
        self.assertLess(self.engine.pci.response_ms,10)
        self.assertEqual(self.engine.pci.response,'positioning')
        self.now+=16_666_667
        with patch('swing_pci.project_ball',return_value=(755,500)):
            axes=self.target(510,500,settings=settings)
        self.assertEqual(self.engine.pci.response,'correcting')
        self.assertEqual(self.engine.pci.response_ms,100)
        self.assertLess(axes[0],71,'Fine correction keeps the selected smoothing')

    def test_unstable_forecasts_and_repeats_do_not_trigger_fast_moves(self):
        settings=dataclasses.replace(self.settings,pci_smoothing_ms=80)
        self.target(500,500,settings=settings)
        for point in ((750,500),(250,500),(750,500),(250,500)):
            self.now+=16_666_667
            with patch('swing_pci.project_ball',return_value=point):
                self.target(510,500,settings=settings)
            self.assertFalse(self.engine.pci.forecast_ready)
            self.assertEqual(self.engine.pci.response_ms,80)
        samples=list(self.engine.pci.forecast.samples)
        self.engine.measured_this_frame=False
        self.engine.track_gap_safe=True
        self.engine.last_frame_ns=self.now+8_000_000
        with patch('swing_pci.project_ball',return_value=(250,500)):
            self.engine.pci.step(self.engine,settings,1000,1000,self.now+8_000_000)
        self.assertEqual(list(self.engine.pci.forecast.samples),samples)
        self.assertEqual(self.engine.pci.response_ms,80)
        self.assertEqual(self.engine.pci.response,'coasting')

    def test_fine_correction_settles_before_queued_swing_without_moving_deadline(self):
        settings=dataclasses.replace(self.settings,pci_smoothing_ms=100)
        self.target(500,500,settings=settings)
        # Establish independent, agreeing forecasts before queuing a swing.
        with patch('swing_pci.project_ball',return_value=(550,500)):
            for _ in range(3):
                self.now+=16_666_667
                self.target(510,500,settings=settings)
        self.assertTrue(self.engine.pci.forecast_ready)
        self.engine.pending=(self.now+50_000_000,self.now+200_000_000)
        pending=self.engine.pending
        self.now+=16_666_667
        # A small last-frame correction must reach the target before the game
        # latches PCI, even with 100 ms selected for normal tracking smoothing.
        with patch('swing_pci.project_ball',return_value=(558,500)):
            result=self.target(510,500,settings=settings)
        self.assertEqual(self.engine.pci.response,'positioning before swing')
        self.assertLessEqual(abs(result[0]-(58/250*70)),1)
        self.assertEqual(self.engine.pending,pending)
        self.assertEqual(self.engine.action,0)
        # Queuing alone must not accelerate a contradictory forecast.
        self.now+=16_666_667
        with patch('swing_pci.project_ball',return_value=(250,500)):
            self.target(510,500,settings=settings)
        self.assertFalse(self.engine.pci.forecast_ready)
        self.assertEqual(self.engine.pci.response_ms,100)
        self.assertIsNone(self.target(settings=settings,age_ms=75))

    def test_fractional_fine_corrections_do_not_get_stuck_from_wire_rounding(self):
        settings=dataclasses.replace(self.settings,pci_smoothing_ms=100)
        self.target(500,500,settings=settings)
        with patch('swing_pci.project_ball',return_value=None):
            for _ in range(30):
                self.now+=16_666_667
                axes=self.target(505,500,settings=settings)
        self.assertEqual(axes[0],1,'A 1.4% correction must accumulate across integer wire packets')
        self.assertGreater(self.engine.pci._filtered_axes[0],1.3)

    def test_response_distance_uses_calibrated_screen_travel(self):
        for squared in (False,True):
            settings=dataclasses.replace(self.settings,pci_squared_response=squared,
                                         pci_x_range=85,pci_y_range=87)
            a=map_stick(500,500,500,500,250,250,settings)
            b=map_stick(625,625,500,500,250,250,settings)
            self.assertAlmostEqual(placement_error(a,b,settings),2**.5/2)

    def test_forecast_confirmation_uses_independent_times_and_zone_scale(self):
        for scale in (1,.5):
            gate=ForecastStability();start=1_000_000_000;target=start+250_000_000
            point=(600*scale,650*scale);hx=100*scale;hy=125*scale
            self.assertFalse(gate.observe(start,target,point,hx,hy))
            self.assertFalse(gate.observe(start,target,point,hx,hy))
            self.assertEqual(len(gate.samples),1)
            self.assertFalse(gate.observe(start+16_666_667,target,point,hx,hy))
            self.assertTrue(gate.observe(start+33_333_334,target,point,hx,hy))
            self.assertFalse(gate.observe(start+120_000_000,target,point,hx,hy),'Gap resets evidence')
            gate.observe(start+136_666_667,target,point,hx,hy)
            self.assertFalse(gate.observe(start+153_333_334,target+100_000_000,point,hx,hy),
                             'A different contact deadline must reconfirm')

    def test_contact_target_uses_expected_swing_then_accepted_deadline(self):
        for t in range(0,121,20):
            self.engine.track.samples.append((self.now+t*1_000_000,500,400+t*.1))
        self.now+=120_000_000
        self.engine.track.confirmed=True;self.engine.measured_this_frame=True
        self.engine.last_frame_ns=self.now
        settings=dataclasses.replace(self.settings,lead_ms=80,timing_ms=-20,pci_lead_ms=10)
        self.engine.prediction=swing.Prediction(self.now+160_000_000,500,500,1,True,(0,.1))
        with patch('swing_pci.project_ball',return_value=(500,450)) as project:
            self.engine.pci.step(self.engine,settings,1000,1000,self.now)
            self.assertEqual(project.call_args.args[1],self.now+150_000_000)
            self.engine.pending=(self.now+25_000_000,self.now+160_000_000)
            self.engine.pci.step(self.engine,settings,1000,1000,self.now)
            self.assertEqual(project.call_args.args[1],self.now+115_000_000)
        self.assertEqual(self.engine.action,0,'Positioning never issues a swing')

    def test_target_keeps_correcting_after_initial_position_on_a_curving_path(self):
        settings=dataclasses.replace(self.settings,lead_ms=80,pci_smoothing_ms=60)
        start=self.now;targets=[];axes=[];ready=[]
        for t in range(0,261,round(1000/60)):
            y=400-.1*t+.001*t*t
            self.engine.track.samples.append((start+t*1_000_000,500+.2*t,y))
            self.engine.track.sizes.append((10,10))
            self.engine.track.velocity=(.2,-.1+.002*t)
            self.engine.last_frame_ns=start+t*1_000_000
            self.engine.measured_this_frame=True;self.engine.track.confirmed=True
            axes.append(self.engine.pci.step(self.engine,settings,1000,1000,self.engine.last_frame_ns))
            targets.append(self.engine.pci.target)
            ready.append(self.engine.pci.forecast_ready)
        self.assertTrue(any(ready))
        self.assertGreater(targets[-1][1],targets[6][1]+40,'Later downward break updates the target')
        self.assertGreater(axes[-1][1],axes[6][1]+8,'PCI must follow later corrections, never lock the first forecast')
        self.assertIsNone(self.engine.pending)

    def test_wire_fields_and_validation(self):
        packet=swing.encode(1,2,1,1,pci=(-100,100))
        self.assertEqual(packet[30:34],bytes((1,0,200,75)))
        self.assertEqual(struct.unpack_from('>H',packet,34)[0],sum(packet[:34]))
        for pci in ((101,0),(0,-101),(float('nan'),0),(True,0),(0,)):
            with self.assertRaises(ValueError): swing.encode(1,1,1,1,pci=pci)
        for flags in (0,8):
            with self.assertRaises(ValueError): swing.encode(1,1,1,flags,pci=(0,0))
        for ttl in (0,76,True,12.5):
            with self.assertRaises(ValueError): swing.encode(1,1,1,1,pci=(0,0),pci_ttl_ms=ttl)
        for value in ({'swing_pci_enabled':1},{'swing_pci_x_range':151},
                {'swing_pci_lead_ms':101},{'swing_pci_y_range':9},{'swing_pci_smoothing_ms':-1},
                {'swing_pci_capture_delay_ms':-1},{'swing_pci_capture_delay_ms':301},
                {'swing_pci_capture_delay_ms':True},{'swing_pci_x_offset':101},
                {'swing_pci_y_offset':-101},{'swing_pci_y_offset':True},
                {'swing_pci_x_offset':.5},{'swing_pci_squared_response':1}):
            with self.assertRaises(ValueError): swing.Settings.read(value)


class FrameCadenceTests(unittest.TestCase):
    def test_exact_comparison_keeps_tiny_motion_and_owns_previous_pixels(self):
        gate=swing.DistinctFrames()
        frame=np.zeros((108,192,3),np.uint8)
        region=(20,20,160,90)
        self.assertTrue(gate.take(frame,region))
        self.assertFalse(gate.take(frame.copy(),region))
        frame[31,33,2]=1
        self.assertTrue(gate.take(frame,region),'A one-level change in one ball pixel must not be suppressed')
        self.assertFalse(gate.take(frame,region))
        frame[0,0,0]=255
        self.assertFalse(gate.take(frame,region),'Pixels outside model input need no new inference')
        self.assertTrue(gate.take(frame,(0,0,192,108)),'Changed detection crop resets comparison')
        self.assertTrue(gate.take(np.zeros((72,128,3),np.uint8),(0,0,128,72)))
        gate.clear()
        self.assertTrue(gate.take(frame,region))

    def test_60hz_measurements_have_same_track_and_schedule_in_120hz_capture(self):
        baseline=swing.SwingEngine();repeated=swing.SwingEngine()
        settings=swing.Settings(enabled=True,pci_enabled=True)
        start=1_000_000_000
        for i in range(12):
            now=start+round(i*1e9/60)
            y=420+i*20
            detection=Detection((955,y-5,965,y+5),.9,0)
            a=baseline.step([detection],['ball'],1920,1080,now,settings)
            b=repeated.step([detection],['ball'],1920,1080,now,settings)
            self.assertEqual(a,b)
            self.assertEqual(list(baseline.track.samples),list(repeated.track.samples))
            self.assertEqual(baseline.track.velocity,repeated.track.velocity)
            self.assertEqual(baseline.prediction,repeated.prediction)
            self.assertEqual(baseline.pending,repeated.pending)
            measured=repeated.track.last_ns
            evidence=list(repeated.track.contact_evidence)
            clear_since=repeated.clear_since
            action=repeated.action
            repeated.step([],['ball'],1920,1080,now+8_333_333,settings,new_frame=False)
            self.assertEqual(repeated.track.last_ns,measured)
            self.assertEqual(list(repeated.track.contact_evidence),evidence)
            self.assertEqual(repeated.clear_since,clear_since)
            self.assertEqual(repeated.action,action,'Repeats cannot create another swing')
            self.assertFalse(repeated.measured_this_frame)
        self.assertEqual(baseline.action,1)

    def test_repeated_frames_never_confirm_a_stationary_candidate(self):
        engine=swing.SwingEngine();settings=swing.Settings(enabled=True)
        now=1_000_000_000
        engine.neutral_frames=0
        engine.step([Detection((955,415,965,425),.9,0)],['ball'],1920,1080,now,settings)
        for ms in range(8,73,8):
            engine.step([],['ball'],1920,1080,now+ms*1_000_000,settings,new_frame=False)
            self.assertEqual(len(engine.track.samples),1)
            self.assertFalse(engine.track.confirmed)
        engine.step([],['ball'],1920,1080,now+80_000_000,settings,new_frame=False)
        self.assertFalse(engine.track.samples)
        self.assertEqual(engine.action,0)

    def test_duplicate_pci_coast_and_overlay_expire_from_original_measurement(self):
        engine=swing.SwingEngine();settings=swing.Settings(enabled=True,pci_enabled=True)
        now=1_000_000_000
        with patch.object(engine.track,'predict',return_value=None):
            for i in range(5):
                stamp=now+i*16_666_667
                y=550+i*5
                engine.step([Detection((955,y-5,965,y+5),.9,0)],['ball'],1920,1080,stamp,settings)
                engine.pci.step(engine,settings,1920,1080,stamp)
        samples=list(engine.track.samples)
        for ms in (8,40,74):
            tick=stamp+ms*1_000_000
            engine.step([],['ball'],1920,1080,tick,settings,new_frame=False)
            self.assertIsNotNone(engine.pci.step(engine,settings,1920,1080,tick))
            self.assertEqual(engine.pci.lease_ms,75-ms)
            self.assertEqual(list(engine.track.samples),samples)
            readout=swing.tracking_readout(engine,settings,True,tick)
            self.assertIsNotNone(readout['center'])
            self.assertIn('Repeated',readout['state'])
        tick=stamp+75_000_000
        engine.step([],['ball'],1920,1080,tick,settings,new_frame=False)
        self.assertIsNone(engine.pci.step(engine,settings,1920,1080,tick))
        self.assertIsNone(swing.tracking_readout(engine,settings,True,tick)['center'])
        self.assertEqual(engine.action,0)

    def test_repeats_preserve_schedule_but_settings_and_stale_frames_cancel(self):
        for mode in ('disabled','editing','stale','old_prediction'):
            engine=swing.SwingEngine();settings=swing.Settings(enabled=True)
            start=1_000_000_000
            for i in range(5):
                now=start+i*20_000_000;y=420+i*25
                engine.step([Detection((955,y-5,965,y+5),.9,0)],['ball'],1920,1080,now,settings)
            self.assertIsNotNone(engine.pending)
            pending=engine.pending;prediction_ns=engine.pending_prediction_ns
            packet=engine.step([],['ball'],1920,1080,now+8_000_000,settings,new_frame=False)
            self.assertEqual(packet.flags,3)
            self.assertEqual(engine.pending,pending)
            self.assertEqual(engine.pending_prediction_ns,prediction_ns)
            if mode=='disabled':settings=dataclasses.replace(settings,enabled=False)
            if mode=='editing':settings=dataclasses.replace(settings,edit_box=1)
            if mode=='old_prediction':engine.pending_prediction_ns=now-70_000_000
            packet=engine.step([],['ball'],1920,1080,now+16_000_000,settings,
                               fresh=mode!='stale',new_frame=False)
            self.assertEqual(packet.flags,0,mode)
            self.assertIsNone(engine.pending,mode)


class CallbackTests(unittest.TestCase):
    def tearDown(self):
        swing.close()

    def test_repeated_images_skip_cuda_without_retiming_ball_observations(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args):self.calls=0
            def detect(self,frame,*args):
                self.calls+=1;y=420+int(frame[0,0,0])*20
                return [Detection((955,y-5,965,y+5),.9,0)]
        config=dict(swing_model='fake.json',swing_enabled=True)
        with patch.object(swing,'Detector',FakeDetector):swing.configure(config)
        frame=np.zeros((1080,1920,3),np.uint8)
        for i in range(12):
            frame[0,0,0]=i//2
            now=1_000_000_000+round(i*1e9/120)
            with patch.object(swing.time,'perf_counter_ns',return_value=now):
                swing.process(frame,Context(i+1,0,{},now,preview_requested=False))
            self.assertEqual(swing._detector.calls,i//2+1)
            self.assertEqual(swing._engine.repeated_this_frame,bool(i%2))
            if i%2 and swing._engine.track.samples:
                self.assertEqual(swing._engine.track.last_ns,1_000_000_000+round((i-1)*1e9/120))
        self.assertEqual(swing._engine.action,1)
        swing.update_settings(dict(config,swing_confidence=.4))
        now+=16_666_667
        with patch.object(swing.time,'perf_counter_ns',return_value=now):
            swing.process(frame,Context(13,0,{},now,preview_requested=False))
        self.assertEqual(swing._detector.calls,7,'Settings changes require a new inference')

    def test_process_sends_pci_after_neutral_and_clears_it_on_disable(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args): self.count=0
            def detect(self,*args):
                self.count+=1
                y=350+self.count*10
                return [Detection((595,y-5,605,y+5),.9,0)]
        config={'swing_model':'fake.json','swing_enabled':True,'swing_pci_enabled':True,
                'swing_pitch_window':False,'swing_zone_box':[.25,.25,.5,.5]}
        with patch.object(swing,'Detector',FakeDetector):
            swing.configure(config)
            frame=np.zeros((1000,1000,3),np.uint8)
            outputs=[]
            for i in range(6):
                frame[0,0,0]=i  # Each detector result represents a distinct camera image.
                now=1_000_000_000+i*20_000_000
                with patch.object(swing.time,'perf_counter_ns',return_value=now):
                    result=swing.process(frame,Context(i+1,0,{},now,preview_requested=False))
                outputs.append(result.feedback)
            self.assertEqual(outputs[0][5],0)
            self.assertEqual(outputs[0][30:34],bytes(4))
            self.assertTrue(any(p[30]==1 for p in outputs))
            self.assertEqual(outputs[-1][31],134)  # 40% of the half-zone maps to 34% stick at the 85% default.
            self.assertEqual(swing._detector.count,6)
            swing.update_settings(dict(config,swing_pci_enabled=False))
            now+=20_000_000
            with patch.object(swing.time,'perf_counter_ns',return_value=now):
                result=swing.process(frame,Context(7,0,{},now,preview_requested=False))
            self.assertEqual(result.feedback[30:34],bytes(4))

    def test_process_snap_packets_are_action_bound_and_disable_cleanly(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args): self.count=0
            def detect(self,*args):
                self.count+=1
                y=350+self.count*10
                return [Detection((595,y-5,605,y+5),.9,0)]
        config={'swing_model':'fake.json','swing_enabled':True,'swing_pci_enabled':True,
                'swing_pci_snap':True,'swing_pitch_window':False,'swing_zone_box':[.25,.25,.5,.5]}
        with patch.object(swing,'Detector',FakeDetector):
            swing.configure(config)
            frame=np.zeros((1000,1000,3),np.uint8)
            outputs=[]
            for i in range(20):
                frame[0,0,0]=i
                now=1_000_000_000+i*20_000_000
                with patch.object(swing.time,'perf_counter_ns',return_value=now):
                    result=swing.process(frame,Context(i+1,0,{},now,preview_requested=False))
                outputs.append(result.feedback)
                if result.feedback[30]:
                    self.assertEqual(result.feedback[30],3)
                    self.assertEqual(result.feedback[5],3)
                    self.assertNotEqual(result.feedback[16:18],bytes(2))
            self.assertTrue(any(p[30]==3 for p in outputs),'Queued swing must actually publish snap axes')
            self.assertTrue(any(p[5]==3 and p[30]==0 for p in outputs),
                            'Scheduling a swing must not seize the stick before the snap window')
            swing.update_settings(dict(config,swing_enabled=False))
            now+=20_000_000
            with patch.object(swing.time,'perf_counter_ns',return_value=now):
                result=swing.process(frame,Context(21,0,{},now,preview_requested=False))
            self.assertEqual(result.feedback[5],0)
            self.assertEqual(result.feedback[30:34],bytes(4))

    def test_preview_hint_skips_only_drawing_not_detection_or_feedback(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args): pass
            def detect(self,*args): return []
        with patch.object(swing,'Detector',FakeDetector):
            swing.configure({'swing_model':'test-only'})
            frame=np.zeros((360,640,3),np.uint8)
            with patch.object(swing._detector,'detect',wraps=swing._detector.detect) as detect, \
                 patch.object(swing,'preview_frame') as draw:
                result=swing.process(frame,Context(1,0,{},time.perf_counter_ns(),preview_requested=False))
            detect.assert_called_once()
            draw.assert_not_called()
            self.assertIsNone(result.preview)
            self.assertEqual(result.feedback[:4],b'APSW')

    def test_no_model_setup_preview_never_constructs_detector(self):
        with patch.object(swing,'Detector') as detector:
            swing.configure({'swing_enabled':True})
            detector.assert_not_called()
            frame = np.zeros((360,640,3),np.uint8)
            result = swing.process(frame,Context(1,0,{},time.perf_counter_ns()))
            self.assertEqual(result.feedback[5],0)
            self.assertTrue(np.any(result.preview))
            self.assertFalse(np.any(frame),'Preview must not mutate capture input')

    def test_live_settings_rotate_session_and_require_new_neutral(self):
        swing.configure({})
        previous = swing._session
        swing.update_settings({'swing_timing_ms':-80})
        self.assertNotEqual(swing._session,previous)
        self.assertEqual(swing._settings.timing_ms,-80)
        self.assertEqual(swing._engine.neutral_frames,1)
        with self.assertRaises(ValueError):
            swing.update_settings({'swing_model':'other.json'})

    def test_post_inference_stale_frame_cannot_swing(self):
        class FakeDetector:
            labels=['ball'];allowed=frozenset([0])
            def __init__(self,*args): pass
            def detect(self,*args):
                return [Detection((940,480,960,500),.9,0)]
        with patch.object(swing,'Detector',FakeDetector):
            swing.configure({'swing_model':'fake.json','swing_enabled':True})
            frame=np.zeros((1080,1920,3),np.uint8)
            with patch.object(swing.time,'perf_counter_ns',side_effect=[1_000_000_000,1_080_000_000]):
                result=swing.process(frame,Context(1,0,{},1_000_000_000))
            self.assertEqual(result.feedback[5],0)
            self.assertIn('Capture delayed',swing._engine.message)

    def test_pitch_window_preserves_model_input_scale(self):
        class FakeDetector:
            def detect(self,frame,settings):
                self.shape=frame.shape
                return [Detection((10,10,20,20),.9,0)]
        detector=FakeDetector()
        frame=np.zeros((1080,1920,3),np.uint8)
        settings=dataclasses.replace(swing.Settings(),pitch_box=(.45,.30,.03,.05))
        track=swing.BallTrack()
        result=swing.detect_frame(detector,frame,settings,track)
        self.assertEqual(detector.shape,frame.shape,'Even a tiny acquisition box retains full-frame training context')
        self.assertEqual(result[0].box,(10,10,20,20))
        self.assertIsNone(track.choose(result,1920,1080,1_000_000_000,settings),'Full-frame detections outside the acquisition box cannot start a track')
        track.observe(result[0],1_000_000_000)
        result=swing.detect_frame(detector,frame,settings,track)
        self.assertEqual(detector.shape,frame.shape)
        self.assertEqual(result[0].box,(10,10,20,20))
        track.clear()
        swing.detect_frame(detector,frame,settings,track,full_frame=True)
        self.assertEqual(detector.shape,frame.shape,'Consumed pitch requires full-frame ball-clear evidence')

    def test_focused_view_is_stable_one_pass_and_restores_frame_coordinates(self):
        class FakeDetector:
            calls=0
            def detect(self,frame,settings):
                self.calls+=1; self.shape=frame.shape
                return [Detection((10,12,24,28),.8,0)]
        detector=FakeDetector();frame=np.zeros((1080,1920,3),np.uint8)
        settings=dataclasses.replace(swing.Settings(),focus_detection=True,
            pitch_box=(.52,.54,.03,.05),zone_box=(.46,.55,.08,.20))
        left,top,right,bottom=swing.detection_region(settings,1920,1080)
        track=swing.BallTrack()
        result=swing.detect_frame(detector,frame,settings,track)
        self.assertEqual(detector.calls,1)
        self.assertEqual(detector.shape,(bottom-top,right-left,3))
        self.assertAlmostEqual(right-left,1920*.36,delta=2)
        self.assertAlmostEqual(bottom-top,1080*.54,delta=2)
        self.assertAlmostEqual((left+right)/2,1920*.505,delta=1)
        self.assertAlmostEqual((top+bottom)/2,1080*.645,delta=1)
        self.assertEqual(result[0].box,(left+10,top+12,left+24,top+28))
        track.observe(Detection((1800,1000,1820,1020),.9,0),1)
        swing.detect_frame(detector,frame,settings,track,full_frame=True)
        self.assertEqual(detector.shape,(bottom-top,right-left,3))
        self.assertEqual(detector.calls,2)

    def test_focus_area_contains_calibration_boxes_at_frame_edges(self):
        for pitch,zone in (((0,0,.03,.03),(.8,.8,.2,.2)),
                           ((.95,.1,.03,.1),(.8,.4,.2,.4)),
                           ((0,0,1,1),(.2,.3,.2,.2))):
            s=dataclasses.replace(swing.Settings(),focus_detection=True,pitch_box=pitch,zone_box=zone)
            left,top,right,bottom=swing.detection_region(s,1920,1080)
            self.assertTrue(0<=left<right<=1920 and 0<=top<bottom<=1080)
            for b in (pitch,zone):
                x,y,r,bottom_box=swing.pixel_roi(b,1920,1080)
                self.assertTrue(left<=x and top<=y and right>=r and bottom>=bottom_box)


if __name__ == '__main__':
    unittest.main()
