"""Hardware-free backend selection/failure tests; CUDA parity is measured separately."""
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

import numpy as np

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'python'), str(ROOT/'scripts/cv')]
import green_meter as meter
from apollo_cv.meter_cuda import CudaBarRails


class FakeCuda:
    device_name = 'unit-test backend, not hardware'

    def __init__(self):
        self.calls = 0
        self.closed = False
        self.frame_shapes = []

    def warmup(self, shape):
        pass

    def bar_rails_mask(self, frame):
        self.calls += 1
        self.frame_shapes.append(frame.shape)
        return np.zeros(frame.shape[:2], np.uint8)

    def close(self):
        self.closed = True


class BackendTests(unittest.TestCase):
    def test_empty_cuda_rail_mask_still_allows_measured_outline_recovery(self):
        from green_meter_tests import outlined_bar_pixels
        for background in (12, 80, 160, 220):
            with self.subTest(background=background), patch('apollo_cv.meter_cuda.CudaBarRails', FakeCuda):
                frame = outlined_bar_pixels()
                frame[np.all(frame == 12, axis=2)] = background
                cpu = meter.MeterDetector(target='bar_top', backend='cpu')
                cuda = meter.MeterDetector(target='bar_top', backend='cuda')
                try:
                    expected = cpu.detect(frame)
                    actual = cuda.detect(frame)
                    self.assertIsNotNone(expected)
                    self.assertIsNotNone(actual)
                    self.assertEqual((actual.entry_y, actual.tip_y, actual.bar_bottom_y),
                                     (expected.entry_y, expected.tip_y, expected.bar_bottom_y))
                    self.assertEqual(cuda.cuda.calls, 1)
                finally:
                    cpu.close()
                    cuda.close()

    def test_cpu_selection_never_initializes_cuda(self):
        with patch('apollo_cv.meter_cuda.CudaBarRails', side_effect=AssertionError('CUDA invoked')):
            detector = meter.MeterDetector(target='bar_top', backend='cpu')
            self.assertIsNone(detector.detect(np.zeros((1080,1920,3), np.uint8)))
            detector.close()

    def test_auto_reports_unavailable_cuda_and_strict_cuda_fails(self):
        with patch('apollo_cv.meter_cuda.CudaBarRails', side_effect=RuntimeError('driver unavailable')):
            automatic = meter.MeterDetector(target='bar_top', backend='auto')
            self.assertIn('CPU fallback', automatic.backend_detail)
            self.assertIsNone(automatic.detect(np.zeros((540,960,3), np.uint8)))
            with self.assertRaisesRegex(RuntimeError, 'driver unavailable'):
                meter.MeterDetector(target='bar_top', backend='cuda')

    def test_wide_search_uses_cuda_but_small_region_avoids_transfer(self):
        with patch('apollo_cv.meter_cuda.CudaBarRails', FakeCuda):
            detector = meter.MeterDetector(target='bar_top', backend='cuda', diagnostics=True)
            backend = detector.cuda
            detector.detect(np.zeros((1080,1920,3), np.uint8))
            self.assertEqual((backend.calls, detector.last_debug['backend']), (1, 'cuda'))
            self.assertEqual(backend.frame_shapes, [(720, 1920, 3)])
            self.assertEqual(detector.last_debug['search_top_y'], 360)
            detector.detect(np.zeros((300,120,3), np.uint8))
            self.assertEqual((backend.calls, detector.last_debug['backend']), (1, 'cpu'))
            detector.close()
            self.assertTrue(backend.closed)

    def test_runtime_failure_and_failed_cleanup_cannot_block_auto_fallback(self):
        with patch('apollo_cv.meter_cuda.CudaBarRails', FakeCuda):
            for mode in ('auto', 'cuda'):
                detector = meter.MeterDetector(target='bar_top', backend=mode)
                with patch.object(detector.cuda, 'bar_rails_mask', side_effect=RuntimeError('device lost')), \
                     patch.object(detector.cuda, 'close', side_effect=RuntimeError('stream lost')):
                    if mode == 'cuda':
                        with self.assertRaisesRegex(RuntimeError, 'device lost'):
                            detector.detect(np.zeros((540,960,3), np.uint8))
                        detector.close()
                    else:
                        self.assertIsNone(detector.detect(np.zeros((540,960,3), np.uint8)))
                        self.assertEqual(detector.last_backend, 'cpu')
                        self.assertIsNone(detector.cuda)

    def test_failed_stream_cleanup_retires_backend(self):
        from contextlib import nullcontext
        from types import SimpleNamespace
        backend = CudaBarRails.__new__(CudaBarRails)
        backend._closed = False
        backend._buffers = object()
        backend._device = nullcontext()
        def failed_sync():
            raise RuntimeError('stream lost')
        backend._stream = SimpleNamespace(synchronize=failed_sync)
        with self.assertRaisesRegex(RuntimeError, 'stream lost'):
            backend.close()
        self.assertTrue(backend._closed)
        self.assertIsNone(backend._buffers)
        backend.close()

    def test_backend_changes_require_stopped_vision_but_timing_stays_live(self):
        meter.configure({'meter_backend':'cpu'})
        try:
            meter.update_settings({'meter_backend':'cpu','delay_ms':-40})
            self.assertEqual(meter._planner.delay_ms, -40)
            with self.assertRaisesRegex(ValueError, 'Stop vision'):
                meter.update_settings({'meter_backend':'cuda','delay_ms':-80})
            self.assertEqual(meter._planner.delay_ms, -40)
        finally:
            meter.close()


class CpuThreadBudgetTests(unittest.TestCase):
    def setUp(self):
        meter.close()
        self.threads = 16
        def set_threads(count):
            self.threads = count
        self.getter = patch.object(meter.cv2, 'getNumThreads', side_effect=lambda: self.threads)
        self.setter = patch.object(meter.cv2, 'setNumThreads', side_effect=set_threads)
        self.getter.start()
        self.setter.start()

    def tearDown(self):
        meter.close()
        self.setter.stop()
        self.getter.stop()

    def test_cpu_budget_is_scoped_to_green_meter_and_close_is_idempotent(self):
        meter.configure({'meter_backend': 'cpu', 'delay_ms': -276})
        self.assertEqual(self.threads, 2)
        meter.update_settings({'delay_ms': -220})
        self.assertEqual(self.threads, 2)
        self.assertEqual(meter._planner.delay_ms, -220)
        meter.close()
        self.assertEqual(self.threads, 16)
        meter.close()
        self.assertEqual(self.threads, 16)

    def test_reconfigure_restores_the_original_worker_budget(self):
        meter.configure({'meter_backend': 'cpu'})
        meter.configure({'meter_backend': 'cpu'})
        self.assertEqual(self.threads, 2)
        meter.close()
        self.assertEqual(self.threads, 16)

    def test_failed_cuda_configuration_restores_threads_and_closes_trace(self):
        from unittest.mock import Mock
        trace = Mock()
        with patch.object(meter, 'BoundedTrace', return_value=trace), \
             patch('apollo_cv.meter_cuda.CudaBarRails', side_effect=RuntimeError('device unavailable')):
            with self.assertRaisesRegex(RuntimeError, 'device unavailable'):
                meter.configure({'meter_backend': 'cuda', 'trace_path': 'unused'})
        self.assertEqual(self.threads, 16)
        trace.close.assert_called_once()
        self.assertIsNone(meter._trace)

    def test_cleanup_error_still_restores_worker_threads(self):
        meter.configure({'meter_backend': 'cpu'})
        with patch.object(meter._detector, 'close', side_effect=RuntimeError('cleanup failed')):
            with self.assertRaisesRegex(RuntimeError, 'cleanup failed'):
                meter.close()
        self.assertEqual(self.threads, 16)


if __name__ == '__main__':
    unittest.main()
