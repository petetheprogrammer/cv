"""Progress-file contention must not stop training or hide its terminal result."""
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools/aim'))
from train import write_status


class StatusTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        write_status(self.root, {'state': 'training', 'epoch': 1})

    def test_transient_replace_lock_is_retried(self):
        original = Path.replace
        attempts = []
        def replace(path, target):
            attempts.append(str(target))
            if len(attempts) < 3:
                raise PermissionError('reader temporarily holds status.json')
            return original(path, target)
        with patch.object(Path, 'replace', replace):
            self.assertTrue(write_status(self.root, {'state': 'training', 'epoch': 2}))
        self.assertEqual(json.loads((self.root/'status.json').read_text())['epoch'], 2)
        self.assertEqual(len(attempts), 3)

    def test_long_lock_keeps_previous_json_without_crashing(self):
        before = (self.root/'status.json').read_bytes()
        with patch.object(Path, 'replace', side_effect=PermissionError('locked')):
            self.assertFalse(write_status(self.root, {'state': 'training', 'epoch': 2}))
        self.assertEqual((self.root/'status.json').read_bytes(), before)
        self.assertTrue(write_status(self.root, {'state': 'training', 'epoch': 3}))
        self.assertEqual(json.loads((self.root/'status.json').read_text())['epoch'], 3)

    def test_terminal_result_survives_a_locked_progress_file(self):
        original = Path.replace
        def replace(path, target):
            if Path(target).name == 'status.json':
                raise PermissionError('locked progress')
            return original(path, target)
        for state in ('complete', 'error', 'cancelled'):
            with patch.object(Path, 'replace', replace):
                self.assertTrue(write_status(self.root, {'state': state, 'message': 'saved result'}))
            self.assertEqual(json.loads((self.root/'final-status.json').read_text())['state'], state)
        self.assertEqual(json.loads((self.root/'status.json').read_text())['state'], 'training')

    @unittest.skipUnless(os.name == 'nt', 'Windows file sharing regression')
    def test_real_windows_reader_without_delete_sharing(self):
        import ctypes
        from ctypes import wintypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        create = kernel.CreateFileW
        create.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
        create.restype = wintypes.HANDLE
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        handle = create(str(self.root/'status.json'), 0x80000000, 1|2, None, 3, 0x80, None)
        self.assertNotEqual(handle, ctypes.c_void_p(-1).value)
        try:
            self.assertFalse(write_status(self.root, {'state': 'training', 'epoch': 2}))
            self.assertTrue(write_status(self.root, {'state': 'complete', 'manifest': 'model.json'}))
            self.assertEqual(json.loads((self.root/'final-status.json').read_text())['state'], 'complete')
        finally:
            kernel.CloseHandle(handle)
        self.assertTrue(write_status(self.root, {'state': 'complete', 'manifest': 'model.json'}))


if __name__ == '__main__':
    unittest.main()
