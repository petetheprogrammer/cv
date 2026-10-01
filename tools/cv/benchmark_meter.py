"""Offline CPU / CUDA meter-preprocessing benchmark; never opens capture or USB.

CUDA timing includes the host copy, upload, kernel, blocking download, and the
same CPU connected-component postprocessing. This is image-compute latency,
not camera, preview, controller, or end-to-end shot latency. Optional benchmark
dependencies belong in a separate venv; Apollo's runtime does not need CuPy.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import hashlib
import json
from pathlib import Path
import platform
import subprocess
import sys
import time

import cv2
import numpy as np

GREEN_LOW = (35, 100, 90)
GREEN_HIGH = (92, 255, 255)
WHITE_LOW = (0, 0, 165)
WHITE_HIGH = (179, 80, 255)

# Integer HSV arithmetic follows the documented 8-bit OpenCV convention. The
# reciprocal tables preserve OpenCV's rounding, so threshold masks can be
# checked byte-for-byte rather than comparing different detection algorithms.
# Reference: opencv/4.13.0/modules/imgproc/src/color_hsv.simd.hpp (Apache-2.0).
CUDA_SOURCE = r'''
extern "C" __global__ void meter_masks(
    const unsigned char* bgr, unsigned char* masks,
    const int* saturation_divisor, const int* hue_divisor,
    const int pixels, const int mask_mode) {
    const int i = blockDim.x * blockIdx.x + threadIdx.x;
    if (i >= pixels) return;
    const int b = bgr[3*i], g = bgr[3*i+1], r = bgr[3*i+2];
    const int value = max(r, max(g, b));
    const int spread = value - min(r, min(g, b));
    const int saturation = (spread * saturation_divisor[value] + 2048) >> 12;
    int hue = value == r ? g-b : (value == g ? b-r+2*spread : r-g+4*spread);
    hue = (hue * hue_divisor[spread] + 2048) >> 12;
    if (hue < 0) hue += 180;
    const unsigned char green = hue >= 35 && hue <= 92 && saturation >= 100 && value >= 90 ? 255 : 0;
    const unsigned char white = saturation <= 80 && value >= 165 ? 255 : 0;
    masks[i] = mask_mode == 2 ? white : green;
    if (mask_mode == 1) masks[pixels+i] = white;
}
'''


def cpu_masks(frame: np.ndarray, include_white: bool) -> tuple[np.ndarray, ...]:
    hsv = cv2.cvtColor(frame, cv2.COLOR_BGR2HSV)
    green = cv2.inRange(hsv, GREEN_LOW, GREEN_HIGH)
    if include_white:
        return green, cv2.inRange(hsv, WHITE_LOW, WHITE_HIGH)
    return (green,)


class GpuMasks:
    """Reusable pinned buffers and one fused kernel; no avoidable allocations."""

    def __init__(self, cp, shape: tuple[int, ...], include_white: bool, white_only: bool = False):
        self.cp = cp
        self.include_white = include_white
        self.mask_mode = 2 if white_only else (1 if include_white else 0)
        self.pixels = shape[0] * shape[1]
        mask_shape = (2 if include_white else 1, shape[0], shape[1])
        self.input_memory = cp.cuda.alloc_pinned_memory(int(np.prod(shape)))
        self.host_input = np.frombuffer(self.input_memory, np.uint8, count=int(np.prod(shape))).reshape(shape)
        self.output_memory = cp.cuda.alloc_pinned_memory(int(np.prod(mask_shape)))
        self.host_output = np.frombuffer(self.output_memory, np.uint8, count=int(np.prod(mask_shape))).reshape(mask_shape)
        self.device_input = cp.empty(shape, dtype=cp.uint8)
        self.device_output = cp.empty(mask_shape, dtype=cp.uint8)
        indexes = np.arange(1, 256, dtype=np.float64)
        saturation = np.zeros(256, np.int32)
        hue = np.zeros(256, np.int32)
        saturation[1:] = np.rint((255 * 4096) / indexes).astype(np.int32)
        hue[1:] = np.rint((180 * 4096) / (6 * indexes)).astype(np.int32)
        self.saturation_divisor = cp.asarray(saturation)
        self.hue_divisor = cp.asarray(hue)
        self.kernel = cp.RawKernel(CUDA_SOURCE, "meter_masks")
        self.stream = cp.cuda.Stream(non_blocking=True)
        cp.cuda.Stream.null.synchronize()

    def masks(self, frame: np.ndarray) -> tuple[np.ndarray, ...]:
        # OpenCV delivers CPU memory. This copy is deliberately inside timing,
        # including when the tracking ROI is strided within its parent frame.
        np.copyto(self.host_input, frame)
        with self.stream:
            self.device_input.set(self.host_input, stream=self.stream)
            self.kernel(
                ((self.pixels + 255) // 256,), (256,),
                (self.device_input, self.device_output, self.saturation_divisor,
                 self.hue_divisor, np.int32(self.pixels), np.int32(self.mask_mode)),
            )
            # blocking=True waits for the preceding upload and kernel too.
            self.device_output.get(out=self.host_output, stream=self.stream, blocking=True)
        return tuple(self.host_output)


def components(masks: tuple[np.ndarray, ...], method: str = "components") -> tuple[tuple[int, int], ...]:
    """Identical host postprocessing for both backends; not a full shot detector."""
    result = []
    for mask in masks:
        if method == "contours":
            contours, _ = cv2.findContours(mask, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_SIMPLE)
            accepted = 0
            for contour in contours:
                x, y, width, height = cv2.boundingRect(contour)
                if width <= 80 and height <= 300 and cv2.countNonZero(mask[y:y+height, x:x+width]) >= 3:
                    accepted += 1
            result.append((len(contours), accepted))
            continue
        count, _, stats, _ = cv2.connectedComponentsWithStats(mask, connectivity=8)
        # A minimal component geometry/area filter, matching the planned meter
        # detector's inexpensive candidate stage. Full temporal tracking and
        # white/green association are explicitly outside this microbenchmark.
        candidate_stats = stats[1:]
        accepted = candidate_stats[
            (candidate_stats[:, cv2.CC_STAT_AREA] >= 3)
            & (candidate_stats[:, cv2.CC_STAT_WIDTH] <= 80)
            & (candidate_stats[:, cv2.CC_STAT_HEIGHT] <= 300)
        ]
        result.append((count - 1, len(accepted)))
    return tuple(result)


@dataclass
class Case:
    name: str
    image: np.ndarray
    source_path: Path
    include_white: bool
    half_size: bool = False

    def prepare(self):
        if self.half_size:
            return cv2.resize(self.image, None, fx=0.5, fy=0.5, interpolation=cv2.INTER_NEAREST)
        return self.image


def stats(values: list[float]) -> dict[str, float]:
    array = np.asarray(values, np.float64)
    return {"mean_ms": float(array.mean()), "median_ms": float(np.median(array)),
            "p95_ms": float(np.percentile(array, 95)), "p99_ms": float(np.percentile(array, 99)),
            "min_ms": float(array.min()), "max_ms": float(array.max())}


def benchmark_case(case: Case, cp, iterations: int, warmup: int, postprocess: str) -> dict:
    prepared = case.prepare()
    gpu = GpuMasks(cp, prepared.shape, case.include_white)
    expected = cpu_masks(prepared, case.include_white)
    actual = gpu.masks(prepared)
    mismatch = sum(int(np.count_nonzero(a != b)) for a, b in zip(actual, expected))
    if mismatch:
        raise RuntimeError(f"{case.name}: CPU/CUDA mask parity failed: {mismatch} pixels")
    expected_components = components(expected, postprocess)
    if components(actual, postprocess) != expected_components:
        raise RuntimeError(f"{case.name}: connected-component parity failed")
    backends = {"cpu_opencv": lambda frame: cpu_masks(frame, case.include_white),
                "gpu_cuda_with_transfers": gpu.masks}
    samples = {backend: {key: [] for key in ("prepare", "masks", "components", "total")}
               for backend in backends}

    def run(backend: str, record: bool):
        t0 = time.perf_counter_ns()
        frame = case.prepare()
        t1 = time.perf_counter_ns()
        masks = backends[backend](frame)
        t2 = time.perf_counter_ns()
        found = components(masks, postprocess)
        t3 = time.perf_counter_ns()
        if found != expected_components:
            raise RuntimeError(f"{case.name}: result changed while benchmarking {backend}")
        if record:
            for name, elapsed in zip(("prepare", "masks", "components", "total"),
                                     (t1-t0, t2-t1, t3-t2, t3-t0)):
                samples[backend][name].append(elapsed / 1_000_000)

    for _ in range(warmup):
        for backend in backends:
            run(backend, False)
    for index in range(iterations):
        # Alternate order to avoid assigning clock/thermal changes to one side.
        order = tuple(backends) if index % 2 else tuple(reversed(backends))
        for backend in order:
            run(backend, True)
    return {
        "name": case.name, "source": str(case.source_path),
        "source_sha256": hashlib.sha256(case.source_path.read_bytes()).hexdigest(),
        "source_shape": list(case.image.shape), "processed_shape": list(prepared.shape),
        "source_contiguous": bool(case.image.flags.c_contiguous),
        "masks": ["green", "white"] if case.include_white else ["green"],
        "cpu_gpu_mismatched_mask_pixels": mismatch,
        "component_counts_and_candidates": expected_components,
        "backends": {backend: {stage: stats(values) for stage, values in measurements.items()}
                     for backend, measurements in samples.items()},
        "samples_ms": samples,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--capture", type=Path, default=Path("artifacts/cv-optimize/captured.png"))
    parser.add_argument("--samples-dir", type=Path, default=Path("greenbar"))
    parser.add_argument("--output", type=Path, default=Path("artifacts/gpu-meter/benchmark.json"))
    parser.add_argument("--iterations", type=int, default=400)
    parser.add_argument("--warmup", type=int, default=100)
    parser.add_argument("--opencv-threads", type=int, default=1)
    parser.add_argument("--postprocess", choices=("components", "contours"), default="components")
    args = parser.parse_args()
    if not 20 <= args.iterations <= 10000 or not 1 <= args.warmup <= 1000:
        parser.error("iterations must be 20..10000 and warmup 1..1000")
    cv2.setNumThreads(args.opencv_threads)
    import cupy as cp
    image = cv2.imread(str(args.capture), cv2.IMREAD_COLOR)
    if image is None:
        parser.error(f"could not read capture {args.capture}")
    height, width = image.shape[:2]
    cases = [
        Case("capture_full_resolution_search", image, args.capture, False),
        Case("capture_half_resolution_search", image, args.capture, False, True),
        Case("capture_center_tracking_roi_120x300",
             image[max(0, height//2-150):height//2+150, max(0, width//2-60):width//2+60],
             args.capture, True),
    ]
    for path in sorted(args.samples_dir.glob("*.png")):
        sample = cv2.imread(str(path), cv2.IMREAD_COLOR)
        if sample is not None:
            cases.append(Case("reference_" + path.stem, sample, path, True))
    try:
        nvidia = subprocess.check_output(
            ["nvidia-smi", "--query-gpu=name,driver_version,memory.total,pstate,utilization.gpu",
             "--format=csv,noheader"], text=True, timeout=10).strip()
    except (OSError, subprocess.SubprocessError):
        nvidia = None
    properties = cp.cuda.runtime.getDeviceProperties(0)
    results = {
        "schema": 1, "captured_at": time.strftime("%Y-%m-%dT%H:%M:%S%z"),
        "scope": "Offline image-compute replay; no capture, rendering, USB, or shot-timing measurement.",
        "method": "Interleaved CPU/CUDA; steady-state warmup; preallocated pinned CUDA buffers; "
                  "CPU copy, upload, fused HSV+threshold, blocking download and common CPU postprocessing included. "
                  "Half-size search includes CPU nearest-neighbor resize on both backends. "
                  "Tracking ROI is an unmodified central crop of a real capture, not a detected shot meter.",
        "not_included": ["camera capture", "full detector association and temporal logic", "preview encoding",
                         "preview rendering", "IPC", "Titan transport", "controller/console response",
                         "CUDA context creation, JIT and allocation before warmup"],
        "iterations_per_case_per_backend": args.iterations, "warmup_per_case_per_backend": args.warmup,
        "postprocessing": args.postprocess,
        "environment": {"python": sys.version, "platform": platform.platform(),
                        "numpy": np.__version__, "opencv": cv2.__version__,
                        "opencv_threads": cv2.getNumThreads(), "cupy": cp.__version__,
                        "cuda_runtime": cp.cuda.runtime.runtimeGetVersion(),
                        "cuda_driver": cp.cuda.runtime.driverGetVersion(),
                        "gpu": properties["name"].decode(), "nvidia_smi": nvidia},
        "thresholds_hsv": {"green": [GREEN_LOW, GREEN_HIGH], "white": [WHITE_LOW, WHITE_HIGH]},
        "cases": [],
    }
    for case in cases:
        result = benchmark_case(case, cp, args.iterations, args.warmup, args.postprocess)
        results["cases"].append(result)
        print(json.dumps({"case": result["name"], "shape": result["processed_shape"],
                          "cpu": result["backends"]["cpu_opencv"]["total"],
                          "gpu": result["backends"]["gpu_cuda_with_transfers"]["total"]}), flush=True)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    print(f"Saved {args.output}", flush=True)


if __name__ == "__main__":
    main()
