"""Optional, real CUDA preprocessing for wide Green Meter rail searches.

CuPy is imported only when CudaBarRails is constructed. There is no implicit
CPU fallback: callers can catch CudaUnavailable / CudaProcessingError and report
the backend they actually use. This module never opens capture or a controller.
"""
from __future__ import annotations

from dataclasses import dataclass
import os
from pathlib import Path
import sys
import sysconfig

import numpy as np


_dll_directories = []


def _prepare_windows_dlls() -> None:
    """Expose this interpreter's NVIDIA wheels without changing system settings."""
    if sys.platform != "win32" or _dll_directories:
        return
    root = Path(sysconfig.get_path("purelib")) / "nvidia"
    for name in ("cuda_runtime", "cuda_nvrtc", "cublas", "cufft", "curand", "nvjitlink"):
        path = root / name / "bin"
        if path.is_dir():
            _dll_directories.append(os.add_dll_directory(str(path)))


# OpenCV's 8-bit BGR2GRAY integer coefficients / rounding convention:
# https://github.com/opencv/opencv/blob/4.13.0/modules/imgproc/src/color_rgb.simd.hpp
# The second kernel uses the equivalent binary-run definition of vertical
# opening: retain exactly those bright pixels in runs of at least 41 pixels.
# A run touching a frame edge still survives if its observed length is >=41.
_CUDA_SOURCE = r'''
extern "C" __global__ void rail_brightness(
    const unsigned char* bgr, unsigned char* bright, const int pixels) {
    const int i = blockDim.x * blockIdx.x + threadIdx.x;
    if (i >= pixels) return;
    const int gray = (3735 * bgr[3*i] + 19235 * bgr[3*i+1]
                      + 9798 * bgr[3*i+2] + 16384) >> 15;
    bright[i] = gray >= 90 ? 255 : 0;
}

extern "C" __global__ void rail_opening(
    const unsigned char* bright, unsigned char* result,
    const int height, const int width) {
    const int i = blockDim.x * blockIdx.x + threadIdx.x;
    if (i >= height * width) return;
    if (!bright[i]) { result[i] = 0; return; }
    const int y = i / width;
    int span = 1;
    for (int d = 1; d <= 40 && d <= y; ++d) {
        if (!bright[i - d*width]) break;
        ++span;
    }
    for (int d = 1; span < 41 && y+d < height; ++d) {
        if (!bright[i + d*width]) break;
        ++span;
    }
    result[i] = span >= 41 ? 255 : 0;
}
'''


class CudaUnavailable(RuntimeError):
    """Optional CuPy, a CUDA driver/device, or kernel initialization failed."""


class CudaProcessingError(RuntimeError):
    """An initialized CUDA backend could not complete the requested frame."""


@dataclass(slots=True)
class _Buffers:
    shape: tuple[int, int, int]
    input_memory: object
    output_memory: object
    host_input: np.ndarray
    host_output: np.ndarray
    device_input: object
    device_bright: object
    device_output: object


class CudaBarRails:
    """Reusable pinned/device buffers and synchronized uint8 rail masks.

    ``bar_rails_mask(frame)`` matches ``cvtColor(BGR2GRAY)`` followed by
    ``inRange(90,255)`` and a 41x1 opening with constant-zero borders. Input is
    a CPU uint8 BGR array, including noncontiguous crops. The returned CPU mask
    is valid immediately, but aliases reusable storage until the next call;
    copy it if retaining it. Use one instance per worker thread.

    Constructor initializes CUDA and compiles kernels. ``warmup(shape)`` also
    allocates and executes them before a timed/live frame. Each call includes
    a host copy, upload, both kernels, download and a blocking synchronization.
    It is intended for broad searches; small tracked regions are usually faster
    with CPU OpenCV. Only the latest frame shape is retained by this instance.
    """

    def __init__(self, device_id: int = 0):
        self._buffers = None
        self._closed = False
        try:
            _prepare_windows_dlls()
            import cupy as cp

            if not 0 <= device_id < cp.cuda.runtime.getDeviceCount():
                raise RuntimeError(f"CUDA device {device_id} is not available")
            self._cp = cp
            self._device = cp.cuda.Device(device_id)
            with self._device:
                name = cp.cuda.runtime.getDeviceProperties(device_id)["name"]
                self.device_name = name.decode() if isinstance(name, bytes) else str(name)
                self._stream = cp.cuda.Stream(non_blocking=True)
                self._brightness = cp.RawKernel(_CUDA_SOURCE, "rail_brightness")
                self._opening = cp.RawKernel(_CUDA_SOURCE, "rail_opening")
                self._brightness.compile()
                self._opening.compile()
        except Exception as error:
            raise CudaUnavailable(
                f"Green Meter CUDA is unavailable: {type(error).__name__}: {error}. "
                "Use CPU processing or install Apollo's optional CUDA meter dependencies."
            ) from error

    def _allocate(self, shape: tuple[int, int, int]) -> _Buffers:
        cp = self._cp
        height, width, _ = shape
        pixels = height * width
        input_memory = cp.cuda.alloc_pinned_memory(pixels * 3)
        output_memory = cp.cuda.alloc_pinned_memory(pixels)
        return _Buffers(
            shape, input_memory, output_memory,
            np.frombuffer(input_memory, np.uint8, count=pixels * 3).reshape(shape),
            np.frombuffer(output_memory, np.uint8, count=pixels).reshape(height, width),
            cp.empty(shape, dtype=cp.uint8),
            cp.empty((height, width), dtype=cp.uint8),
            cp.empty((height, width), dtype=cp.uint8),
        )

    def warmup(self, shape: tuple[int, int, int]) -> None:
        """Allocate and execute on a blank image, without accessing any device IO."""
        self.bar_rails_mask(np.zeros(shape, dtype=np.uint8))

    def bar_rails_mask(self, frame: np.ndarray) -> np.ndarray:
        if (not isinstance(frame, np.ndarray) or frame.dtype != np.uint8
                or frame.ndim != 3 or frame.shape[2] != 3
                or frame.shape[0] < 1 or frame.shape[1] < 1
                or frame.shape[0] * frame.shape[1] > 715_827_882):
            raise ValueError("CUDA rail input must be a nonempty uint8 HxWx3 BGR array")
        if self._closed:
            raise CudaProcessingError("Green Meter CUDA backend has been closed")
        try:
            with self._device, self._stream:
                if self._buffers is None or self._buffers.shape != frame.shape:
                    self._buffers = self._allocate(frame.shape)
                buffers = self._buffers
                height, width, _ = frame.shape
                pixels = height * width
                np.copyto(buffers.host_input, frame)
                buffers.device_input.set(buffers.host_input, stream=self._stream)
                grid = ((pixels + 255) // 256,)
                self._brightness(grid, (256,),
                                 (buffers.device_input, buffers.device_bright, np.int32(pixels)))
                self._opening(grid, (256,),
                              (buffers.device_bright, buffers.device_output,
                               np.int32(height), np.int32(width)))
                buffers.device_output.get(out=buffers.host_output,
                                          stream=self._stream, blocking=True)
                return buffers.host_output
        except Exception as error:
            # A failed asynchronous operation must not leave old output looking
            # like a successfully processed current frame.
            raise CudaProcessingError(
                f"Green Meter CUDA frame failed: {type(error).__name__}: {error}"
            ) from error

    def close(self) -> None:
        """Finish outstanding work and release this instance's buffer references."""
        if not self._closed:
            try:
                with self._device:
                    self._stream.synchronize()
            finally:
                self._buffers = None
                self._closed = True


__all__ = ["CudaBarRails", "CudaUnavailable", "CudaProcessingError"]
