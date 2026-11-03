"""Customer adapters emit measurements only, including when renamed as custom scripts."""
import hashlib
import importlib.util
from pathlib import Path
import struct
import sys
import tempfile
import time
from types import SimpleNamespace
import unittest
from unittest.mock import patch
import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'python'))
from apollo_cv import ControllerState
from apollo_cv.aim_detection import Detection, TeamEvidence
from apollo_cv.meter_detection import Observation


def load(name):
    spec = importlib.util.spec_from_file_location('customer_' + name, ROOT / 'distribution/customer-scripts' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class PaidDetectionTests(unittest.TestCase):
    def test_cap_release_point_never_changes_raw_measurements_or_creates_a_press(self):
        adapter=load('green_meter')
        observation=Observation(80,40,20,150,120.,45.,.9,'green_cap',190.)
        detector=SimpleNamespace(previous=None,detect=lambda *args:observation,close=lambda:None)
        with patch.object(adapter,'MeterDetector',return_value=detector):
            adapter.configure({'target':'green_cap','release_percent':40,'meter_backend':'cpu'})
        try:
            now=time.perf_counter_ns();frame=np.zeros((240,320,3),np.uint8)
            context=SimpleNamespace(preview_requested=True,captured_ns=now,
                controller=ControllerState(received_ns=now,press_ns=now-1,press_generation=1,connected=True,fresh=True,square_held=True))
            result=adapter.process(frame,context)
            self.assertEqual(struct.unpack('>8f',result.feedback[44:]),(80,40,20,150,120,45,190,1))
            adapter.update_settings({'target':'green_cap','release_percent':50,'meter_backend':'cpu'})
            self.assertEqual(adapter._release_percent,40)
            for bad in (0,101,float('nan')):
                with self.assertRaises(ValueError):adapter.update_settings({'target':'green_cap','release_percent':bad,'meter_backend':'cpu'})
            context.controller=ControllerState()
            self.assertEqual(len(adapter.process(frame,context).feedback),44)
        finally:adapter.close()

    def test_aim_raw_packet_identity_revision_count_and_preview(self):
        adapter = load('aim_engine')
        box = Detection((80, 40, 140, 150), .9, 0)
        detector = SimpleNamespace(detect=lambda *args: [box], labels=['player'])
        with tempfile.TemporaryDirectory() as directory:
            manifest = Path(directory) / 'model.json'; manifest.write_text('{}')
            with patch.object(adapter, 'Detector', return_value=detector):
                adapter.configure({'aim_model': str(manifest), 'aim_revision': 7})
            try:
                result = adapter.process(np.zeros((240, 320, 3), np.uint8), SimpleNamespace(preview_requested=True))
                self.assertEqual(struct.unpack('>4sBBHI32s', result.feedback[:44]), (b'APAD', 1, 1, 1, 7, hashlib.sha256(b'{}').digest()))
                self.assertEqual(len(result.feedback), 68)
                self.assertEqual(result.preview.shape, (240, 320, 3))
                self.assertEqual(struct.unpack('>6f', result.feedback[44:])[:4], box.box)
                self.assertFalse(hasattr(adapter, 'Tracker'))
                self.assertFalse(hasattr(adapter, 'encode'))
            finally: adapter.close()

    def test_aim_overflow_and_team_filter_cannot_select_arbitrary_target(self):
        adapter = load('aim_engine')
        box = Detection((80, 40, 140, 150), .9, 0)
        detector = SimpleNamespace(detect=lambda *args: [box] * 9, labels=['player'])
        with tempfile.TemporaryDirectory() as directory:
            manifest = Path(directory) / 'model.json'; manifest.write_text('{}')
            with patch.object(adapter, 'Detector', return_value=detector): adapter.configure({'aim_model': str(manifest)})
            try:
                frame = np.zeros((240, 320, 3), np.uint8); context = SimpleNamespace(preview_requested=False)
                packet = adapter.process(frame, context).feedback
                self.assertEqual((packet[5], len(packet)), (3, 44))
                adapter.update_settings({'aim_model': str(manifest), 'aim_team_filter': 'red_blue'})
                with patch.object(adapter, 'team_evidence', return_value=TeamEvidence('ally')):
                    packet = adapter.process(frame, context).feedback
                self.assertEqual((packet[5], packet[6:8], len(packet)), (1, b'\0\0', 44))
                with self.assertRaises(ValueError): adapter.update_settings({'aim_model': 'different'})
            finally: adapter.close()

    def test_meter_raw_measurements_require_fresh_physical_hint_and_never_release(self):
        adapter = load('green_meter')
        observation = Observation(80, 40, 20, 150, 120., 45., .9, 'bar_top', 190.)
        detector = SimpleNamespace(previous=None, detect=lambda *args: observation, close=lambda: None)
        with patch.object(adapter, 'MeterDetector', return_value=detector): adapter.configure({'meter_backend': 'cpu'})
        try:
            frame = np.zeros((240, 320, 3), np.uint8)
            for held in (False, True):
                now = time.perf_counter_ns()
                context = SimpleNamespace(preview_requested=True, captured_ns=now, controller=ControllerState(received_ns=now, press_ns=now-1, press_generation=1, connected=True, fresh=True, square_held=held))
                result = adapter.process(frame, context)
                self.assertEqual(struct.unpack('>4sBBHI32s', result.feedback[:44]), (b'APGD', 1, 1, int(held), 1, bytes(32)))
                self.assertEqual(len(result.feedback), 76 if held else 44)
                if held: self.assertEqual(struct.unpack('>8f', result.feedback[44:]), (80, 40, 20, 150, 120, 45, 190, 1))
            self.assertFalse(hasattr(adapter, 'ReleasePlanner'))
            self.assertFalse(hasattr(adapter, 'encode'))
            adapter.update_settings({'meter_backend': 'cpu', 'delay_ms': -90})
            with self.assertRaises(ValueError): adapter.update_settings({'meter_backend': 'cpu', 'target': 'green_entry'})
        finally: adapter.close()


if __name__ == '__main__': unittest.main()
