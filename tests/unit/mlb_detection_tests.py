"""Detection adapters cannot compute or encode licensed controller commands."""
import importlib.util
from pathlib import Path
import struct
import sys
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import numpy as np

ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'python'),str(ROOT/'scripts/cv')]
spec=importlib.util.spec_from_file_location('customer_mlb_detector',ROOT/'distribution/customer-scripts/mlb_auto_swing.py')
detector=importlib.util.module_from_spec(spec);spec.loader.exec_module(detector)
from aim_engine import Detection
import mlb_auto_swing as prototype


class DetectorTests(unittest.TestCase):
    def tearDown(self):detector.close()

    def test_exact_raw_measurement_protocol_and_overflow(self):
        packet=detector.encode(4,b'a'*32,[(1,2,3,4,.75)],True,True)
        self.assertEqual(len(packet),80)
        self.assertEqual(struct.unpack('>4sBBBBI',packet[:12]),(b'APBD',1,3,1,0,4))
        self.assertEqual(struct.unpack('>5f',packet[60:]),(1,2,3,4,.75))
        crowded=detector.encode(4,b'a'*32,[(1,2,3,4,.75)]*9,True,True)
        self.assertEqual(crowded[5],11)
        self.assertEqual(len(crowded),60)

    def test_no_model_no_swing_even_with_enabled_settings(self):
        detector.configure(dict(swing_enabled=True,swing_pci_enabled=True))
        result=detector.process(np.zeros((1080,1920,3),np.uint8),SimpleNamespace(sequence=1,captured_ns=time.perf_counter_ns(),preview_requested=False))
        self.assertEqual(result.feedback[:4],b'APBD')
        self.assertFalse(result.feedback[5]&2)
        self.assertIsNone(result.preview)

    def test_repeated_pixels_do_not_repeat_inference_or_observations(self):
        detector.configure({});calls=[]
        def detect(frame,settings):calls.append(1);return [Detection((10,10,20,20),.9,0)]
        detector._detector=SimpleNamespace(detect=detect)
        pixels=np.zeros((240,320,3),np.uint8)
        context=SimpleNamespace(sequence=1,captured_ns=1_000_000_000,preview_requested=False)
        with patch.object(detector.time,'perf_counter_ns',return_value=1_000_000_010):
            first=detector.process(pixels,context);second=detector.process(pixels,context)
        self.assertEqual(len(calls),1)
        self.assertEqual(first.feedback[6],1)
        self.assertEqual(second.feedback[6],0)
        self.assertFalse(second.feedback[5]&1)

    def test_crop_preserves_existing_calibration_mode(self):
        for width,height in [(1920,1080),(1280,720),(640,480)]:
            for zone in [(.4,.52,.2,.32),(.44,.45,.08,.2),(.2,.2,.3,.5)]:
                settings=dict(swing_focus_detection=True,swing_zone_box=zone)
                self.assertEqual(detector._region(detector._read(settings),width,height),
                                 prototype.detection_region(prototype.Settings.read(settings),width,height))

    def test_native_zone_preserves_manual_search_hint_and_detection_crop(self):
        settings=dict(swing_focus_detection=True,swing_detect_zone=(.44,.45,.08,.2))
        parsed=detector._read(settings)
        self.assertEqual(parsed.zone_box,(.4,.52,.2,.32))
        self.assertEqual(detector._region(parsed,1920,1080),prototype.detection_region(prototype.Settings.read(dict(swing_focus_detection=True,swing_zone_box=parsed.detect_zone)),1920,1080))

    def preview_zone(self, settings):
        detector.configure(settings)
        # An unconfirmed raw candidate must never become the displayed zone.
        detector._zone=(.1,.1,.1,.1)
        frame=np.zeros((1000,1000,3),np.uint8)
        context=SimpleNamespace(sequence=1,captured_ns=0,preview_requested=True)
        with patch.object(detector.cv2,'rectangle',wraps=detector.cv2.rectangle) as rectangle, \
             patch.object(detector.cv2,'putText',wraps=detector.cv2.putText) as text:
            result=detector.process(frame,context)
        self.assertFalse(frame.any(), 'Preview drawing must not modify detection input')
        self.assertTrue(result.preview.any())
        box=rectangle.call_args_list[1].args
        labels=[call.args[1] for call in text.call_args_list]
        return box[1:4],labels,result.feedback

    def test_preview_shows_confirmed_native_zone_with_same_edge_allowance(self):
        settings=dict(swing_auto_zone=True,swing_detect_zone=(.5,.4,.2,.3))
        first,labels,feedback=self.preview_zone(settings)
        self.assertEqual(first,((480,370),(720,730),(255,220,0)))
        self.assertIn('Auto strike zone (+20%)',labels)
        second,_,_=self.preview_zone(settings)
        self.assertEqual(second,first, 'Repeated previews must not compound expansion')
        self.assertEqual(struct.unpack('>4f',feedback[44:60]),struct.unpack('>4f',struct.pack('>4f',.1,.1,.1,.1)))

    def test_preview_distinguishes_searching_editing_and_manual_mode(self):
        for settings,label,color in [
            (dict(swing_auto_zone=True),'Searching for game strike zone',(170,170,170)),
            (dict(swing_auto_zone=True,swing_edit_box=2,swing_detect_zone=(.5,.4,.2,.3)),
             'Adjusting strike-zone search guide',(170,170,170)),
            (dict(swing_auto_zone=False,swing_detect_zone=(.5,.4,.2,.3)),
             'Manual strike zone',(255,220,0)),
        ]:
            with self.subTest(settings=settings):
                box,labels,_=self.preview_zone(settings)
                self.assertEqual(box,((400,520),(600,840),color))
                self.assertIn(label,labels)
                self.assertNotIn('Auto strike zone (+20%)',labels)

    def test_pitch_box_edit_keeps_confirmed_zone_visible_without_detection(self):
        box,labels,feedback=self.preview_zone(dict(swing_auto_zone=True,swing_edit_box=1,
                                                 swing_detect_zone=(.5,.4,.2,.3)))
        self.assertEqual(box,((480,370),(720,730),(255,220,0)))
        self.assertIn('Auto strike zone (+20%)',labels)
        self.assertNotIn('Adjusting strike-zone search guide',labels)
        self.assertEqual(feedback[6],0)
        _,labels,_=self.preview_zone(dict(swing_auto_zone=True,swing_edit_box=1))
        self.assertIn('Searching for game strike zone',labels,
                      'Editing must not invent a confirmation when no zone exists')

    def test_clearing_native_confirmation_returns_preview_to_searching(self):
        detector.configure(dict(swing_auto_zone=True,swing_detect_zone=(.5,.4,.2,.3)))
        detector.update_settings(dict(swing_auto_zone=True))
        with patch.object(detector.cv2,'putText',wraps=detector.cv2.putText) as text:
            detector.process(np.zeros((1000,1000,3),np.uint8),SimpleNamespace(sequence=1,captured_ns=0))
        self.assertIn('Searching for game strike zone',[call.args[1] for call in text.call_args_list])

    def test_invalid_settings_cannot_be_coerced(self):
        for key,value in [('swing_revision',0),('swing_confidence',float('nan')),('swing_confidence',.009),('swing_auto_zone',1),('swing_edit_box',1.5)]:
            with self.subTest(key=key),self.assertRaises(ValueError):detector._read({key:value})

    def test_low_confidence_reaches_detector_without_being_clamped(self):
        for confidence in (.01,.02,.03,.04):
            with self.subTest(confidence=confidence):
                detector.configure({'swing_confidence':confidence})
                seen=[]
                def detect(frame,settings):
                    seen.append(settings.confidence)
                    return [Detection((10,10,20,20),confidence,0)]
                detector._detector=SimpleNamespace(detect=detect)
                result=detector.process(np.zeros((100,100,3),np.uint8),SimpleNamespace(sequence=1,captured_ns=time.perf_counter_ns(),preview_requested=False))
                self.assertEqual(seen,[confidence])
                self.assertAlmostEqual(struct.unpack('>5f',result.feedback[60:])[4],confidence)


if __name__=='__main__':unittest.main()
