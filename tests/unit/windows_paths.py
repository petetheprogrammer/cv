"""Real Windows alias fixtures, never hardware or production paths."""
import ctypes
from pathlib import Path


def short_path(path):
    from ctypes import wintypes
    api = ctypes.WinDLL('kernel32', use_last_error=True).GetShortPathNameW
    api.argtypes = (wintypes.LPCWSTR, wintypes.LPWSTR, wintypes.DWORD)
    api.restype = wintypes.DWORD
    size = api(str(path), None, 0)
    if not size:
        raise ctypes.WinError(ctypes.get_last_error())
    buffer = ctypes.create_unicode_buffer(size)
    if not api(str(path), buffer, size):
        raise ctypes.WinError(ctypes.get_last_error())
    return Path(buffer.value)
