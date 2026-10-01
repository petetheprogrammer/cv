# Meter detection: CPU or GPU?

The September 12, 2026 implementation uses **CUDA for broad full-bar searches
and CPU for small tracking regions**. On this PC's RTX 3070, the initial integrated
replay reduced median full-script discovery from **5.866 ms to 3.290 ms** while
steady visible-bar processing stayed around **1.6 ms** on either setting. Use
**Auto (recommended)** in Green Meter's Processing control.

These measurements are **offline image-compute tests**, not live shot timing or
capture latency. They do not establish a 1.6 ms camera-to-controller latency.
The reference pictures establish appearance; they do not establish how fast the
white fill moves, exposure timing, or the required release offset.

## Current implementation: September 12, 2026

The production sender is [green_meter.py](../scripts/cv/green_meter.py), with the
optional CUDA helper in [meter_cuda.py](../python/apollo_cv/meter_cuda.py).
For a broad search image of at least **300,000 pixels**, CUDA performs BGR to
gray conversion, the 90..255 threshold and the 41 x 1 vertical morphological
opening used to find bar rails. The output is downloaded and synchronized
before the same CPU contour and geometric validation run. The backend reuses
pinned host and device buffers; it does not return a previous frame after an
execution error.

Small tracking regions remain on CPU, along with inner-top/bottom/white-tip
measurement, normalized progress, motion fitting, release planning and packet
encoding. This split follows measured work size: putting a small fit or crop
on the GPU would add transfer/dispatch overhead without improving the result.
The current endpoint is the full bar's inner top and does not require green
pixels. CUDA preserves the CPU detector's geometry and decisions rather than
adding a separate detector model.

**Auto** uses CUDA when available and reports a CPU fallback if initialization
or execution fails. **CPU** requires no optional GPU packages. Explicit
**CUDA** requires a working backend and reports failure instead of silently
changing to CPU; small local tracking still stays on CPU. CUDA is supported
for `bar_top`; the legacy `green_entry` path remains CPU. Change Processing
with vision stopped. Live Timing remains available for the next shot.

Setup, context creation, compilation and a 1080p buffer warmup happen when
vision starts, outside shot processing. A new capture size may resize buffers.
The Advanced Script log reports the active backend and fallback reason.

### Integrated measurements before live calibration

The processing benchmark report is
[`integrated-final-verification.json`](../artifacts/meter-cuda-v2/integrated-final-verification.json),
recorded at **2026-09-12 16:39:28 -04:00**. It used the actual Apollo runtime
on the Ryzen 7 5800X / RTX 3070: Python 3.12.10, NumPy 2.3.5, OpenCV 4.13.0
with 16 threads and CuPy 14.2.0. The report includes exact environment and
source hashes; source files were unchanged during the run.

Live calibration subsequently exposed quadratic overfitting of pixel rounding.
The current predictor additionally requires more than one pixel of linear-fit
error and at least half a pixel of RMS improvement before accepting curvature.
Two recorded-trajectory regression tests verify the correction, alongside the
supported acceleration, deceleration and actual-stall tests. The table below
predates that predictor correction; it measures the unchanged search/tracking
backend and must not be treated as a new live or final-source timing run.
An intermediate replay is retained in
[`integrated-calibration-verification.json`](../artifacts/meter-cuda-v2/integrated-calibration-verification.json);
it ran while Apollo capture/vision was active and records that contention.

All 12 existing gameplay trace JPEGs and the saved busy-background PNG were
read from disk. Nine have validated bars; four have none. Each source/backend
had 10 warmups and 50 measured calls, interleaving CPU and CUDA. Global
discovery clears the previous location each call; steady tracking retains it.
These are pooled **median milliseconds** across the indicated cases:

| Actual workload | Source cases | CPU mode | CUDA mode |
| --- | ---: | ---: | ---: |
| Complete detector, global discovery | 13 | 4.580 | 2.114 |
| Complete detector, local tracking | 9 visible bars | 0.596 | 0.609 |
| Complete script, global discovery | 13 | 5.866 | 3.290 |
| Complete script, steady visible-bar tracking | 9 visible bars | 1.637 | 1.623 |

CUDA mode intentionally uses CPU on the local-tracking rows; these nearly
equal timings describe the same small-region algorithm. Cases without a bar
keep searching globally and are excluded from the visible-bar tracking rows.
For representative saved shot 481, full-script discovery medians were
5.259 ms CPU and 3.072 ms CUDA; steady processing was 1.516 and 1.507 ms.

Detector timing includes broad preprocessing, GPU transfers and synchronization,
CPU components, refinement and shape checks. Complete-script timing additionally
includes the input gate, planner, feedback encoding and source-detail 1080p
preview copy. File decode, context construction, assertions, initial CUDA/JIT
setup and report writing are outside the timed call. JPEG preview encoding,
worker IPC, rendering, capture, USB and console response are not measured.

CPU/CUDA observations, decisions, encoded feedback and preview pixels matched
exactly. Input arrays were read-only and remained unchanged. The original
[`integrated-verification.json`](../artifacts/meter-cuda-v2/integrated-verification.json)
is retained separately; it records the earlier source revision and mean
timings, so its values should not be mixed with this final median table.

The lower-level
[`backend-verification.json`](../artifacts/meter-cuda-v2/backend-verification.json)
contains 63 synthetic/reference mask cases, all benchmark cases and the
brightness threshold comparison for all 16,777,216 possible 8-bit BGR values.
It covers border runs, exact length/threshold boundaries, strided and reversed
input, changing sizes and invalid input. Its source hash identifies that
earlier backend revision; final integrated parity is recorded above.
A separate same-process
[`cuda-onnx-coexistence.json`](../artifacts/meter-cuda-v2/cuda-onnx-coexistence.json)
verifies a real CuPy operation, closing that backend and then running the
current Hero ONNX model through ONNX Runtime CUDA.

This remains **static replay with explicitly synthetic held input**. It opens
no camera or Titan and sends no feedback. Repeated saved pixels exercise active
code and backend parity, not moving-fill accuracy or successful shots.
Use **1080p** with the supplied straight meter. Its fixed rail and endpoint
geometry was calibrated and replay-tested at that resolution; 720p and 480p
are not established as supported equivalents. CUDA cannot restore a hidden
endpoint or thin outlines lost by reducing resolution. These fixtures do not
establish 100% gameplay detection.

### Setup and reproduction

The optional [setup helper](../tools/setup-meter-cuda.ps1) installs exact,
hash-verified Windows x64 CPython 3.11-3.13 wheels into an existing Apollo CV
virtual environment, runs `pip check`, then executes a real CUDA/CPU rail-mask
comparison. It adds CuPy and CUDA runtime dependencies without replacing
OpenCV. Default interpreter: `.deps/ApolloPython/Scripts/python.exe`.

```powershell
./tools/setup-meter-cuda.ps1
& .deps/ApolloPython/Scripts/python.exe artifacts/meter-cuda-v2/verify_integrated.py --output artifacts/meter-cuda-v2/integrated-local-replay.json
```

`-PythonPath` selects a different existing Apollo virtual environment. The
Use a new report filename to preserve earlier evidence. The integrated replay
helper uses local fixtures and synthetic controller metadata;
it must remain separate from live capture or output. Inspect the final report's
source hashes when comparing results with later code changes. The standalone
`verify_backend.py` helper in the same artifact directory measures masks and
contours in the isolated `.deps/ApolloGpuBenchmark` environment.

At 60 fps, new capture observations are still approximately **16.67 ms apart**.
Faster broad searches do not change that cadence. The full-bar planner now
forecasts for every timing sign and uses recent normalized motion plus bounded
acceleration when supported; that is separate from GPU image preprocessing.
The chosen calibration baseline is **0 ms**. See the
[vision guide](green-meter.md) for the prediction and cancellation rules.

## Historical green-entry comparison: September 7, 2026

The earlier color-mask prototype favored CPU for the then-current green-entry
detector. It accelerated a large image's mask, but small tracking areas were
slower after transfers and refinement. The production Python environment had
not yet been changed to add CUDA. The following original measurements are kept
as dated evidence for that different algorithm; they do not override the
September 12 full-bar results above.

### Historical hardware and method

Measured September 7, 2026 on an AMD Ryzen 7 5800X, NVIDIA GeForce RTX 3070
(8 GB, driver 610.74), Windows 11, Python 3.12.10, NumPy 2.3.5 and OpenCV
4.13.0. The optional benchmark environment used CuPy 14.2.0 and CUDA runtime
12.9.79. OpenCV's installed runtime has no CUDA devices exposed by its own
`cv2.cuda` interface; the comparison used a separate CuPy kernel.

Inputs were the real 1920 x 1080 frame saved at
`artifacts/cv-optimize/captured.png` and the user's two unchanged `greenbar`
reference images (44 x 110 and 38 x 99). The larger tracking tests explicitly
**composited** a reference crop at x=900, y=500 onto that frame. Those compositions
were benchmark fixtures, not captured gameplay or evidence of working shots.

CPU and GPU runs used the same HSV thresholds: green `(35,100,90)` through
`(92,255,255)`, white `(0,0,165)` through `(179,80,255)`. The fused CUDA kernel
uses the integer rounding of OpenCV's 8-bit HSV conversion. GPU masks matched
CPU masks byte for byte on all five mask-benchmark cases.

GPU timing includes copying the CPU frame/strided crop into a reusable pinned
buffer, uploading it, running HSV conversion and thresholding, downloading the
mask with a blocking synchronization, and common CPU component analysis. Buffers
are reused and CUDA setup/JIT are warmed before timing. CPU and GPU runs
alternate order. Thus neither setup cost nor kernel-only timing determines the
steady-state comparison. Camera capture, JPEG preview, IPC, rendering, USB and
console response are outside the measured interval.

CuPy documents that GPU work is asynchronous and requires synchronization for
valid measurements. NVIDIA also recommends accounting for host/device transfer
cost rather than evaluating kernels alone.
[CuPy benchmarking guidance](https://docs.cupy.dev/en/v14.0.0/user_guide/performance.html),
[NVIDIA CUDA best practices](https://docs.nvidia.com/cuda/cuda-c-best-practices-guide/index.html).

### Historical results

The standalone mask/connected-component benchmark used 100 warmup iterations
and 400 measured iterations per backend and image. Mean times:

| Workload | CPU | CUDA including transfers | OpenCV threads |
| --- | ---: | ---: | ---: |
| Half-resolution search from 1080p, including nearest resize | 2.405 ms | 1.931 ms | 16 |
| 120 x 300 tracking crop, green + white masks and components | 0.369 ms | 0.437 ms | 1 |
| 44 x 110 meter reference, green + white masks and components | 0.081 ms | 0.245 ms | 1 |
| 38 x 99 meter reference, green + white masks and components | 0.069 ms | 0.214 ms | 1 |

A second test ran the actual initial `MeterDetector.detect()` implementation,
including candidate refinement, white-fill validation and steady tracking.
It used 40 warmup iterations and 200 measured iterations per variant/case, with
one OpenCV thread. Mean times:

| Actual detector workload | CPU | CUDA including transfers |
| --- | ---: | ---: |
| No meter found in the real 1080p frame | 5.135 ms | 7.675 ms |
| Steady tracking in composition with 44 x 110 reference | 0.209 ms | 0.478 ms |
| Steady tracking in composition with 38 x 99 reference | 0.214 ms | 0.494 ms |

The actual detector issued several small refinements after its initial broad
search. The GPU's per-call transfer and dispatch cost outweighed its faster
broad color-mask operation. All compared variants returned the same
observations on these fixtures. This checks parity on the fixtures; it does not
establish real-game false-positive accuracy or timing calibration.

A CPU contour-filter experiment reduced the two steady tracking means to
0.167/0.173 ms, and the no-meter search to 4.280 ms. That experiment informed
the production optimization but is not a promise that every frame or script
has that processing time. The report records the original detector's SHA-256
because later detector changes must be remeasured.

A subsequent complete-script CPU test included the detector, release planner,
feedback packet and 1080p-to-640x360 preview resize. On the composed tracking
fixtures, the normal 16-thread OpenCV setting averaged 1.87–1.90 ms (95th
percentile 2.29–2.43 ms); forcing one thread averaged 3.01–3.13 ms because the
preview resize dominated. Consequently the final script retains Apollo's normal
thread setting. The one-thread ROI figures above are an algorithm comparison,
not a recommendation to force the entire worker to one thread. Evidence:
`artifacts/gpu-meter/final-script-profile.json`. This remains offline script
compute, without live capture/USB/console timing.

This historical result supported keeping the small moving tracking area on
CPU. The later broad rail search was separately implemented and measured in
the September 12 update above; its benefit must be judged using those newer
full-detector measurements.

### Reproduce and inspect the historical comparison

The benchmark never opens a camera or Titan device. Its optional GPU packages
belong in a separate virtual environment:

`tools/cv/benchmark_meter.py` measures masks and components directly; it does
not call the Green Meter script or depend on controller state. Full-script
replay, such as `artifacts/gpu-meter/profile_final_detector.py`, is different:
the current script searches only while physical Square is held. An offline
full-script benchmark must explicitly supply a synthetic held
`ControllerState`, with fresh `time.perf_counter_ns()` values for
`received_ns` and `Context.captured_ns`, a positive `press_ns`, and a stable
positive `press_generation`. This fixture exercises the held processing path;
it does not represent live Titan input, shot accuracy or hardware latency.
Default/legacy `Context` construction instead measures the idle path, which
skips meter detection. The historical full-script measurements above predate
this input gate and must not be reproduced with a neutral context.

`tools/cv/profile_capture.py` opens a real camera but supplies no Titan
controller updates. When used with the Green Meter script, it therefore
profiles idle preview and neutral feedback. Use its default example diagnostic
script to measure ordinary capture stages; do not interpret a Green Meter
idle callback time as held-shot detector cost. No synthetic held input should
be injected into that live-camera profiler.

```powershell
& .deps\ApolloPython\Scripts\python.exe -m venv .deps\ApolloGpuBenchmark
& .deps\ApolloGpuBenchmark\Scripts\python.exe -m pip install --only-binary=:all: "numpy==2.3.5" "opencv-python==4.13.0.92" "cupy-cuda12x[ctk]==14.2.0"
& .deps\ApolloGpuBenchmark\Scripts\python.exe tools\cv\benchmark_meter.py --opencv-threads 1
& .deps\ApolloGpuBenchmark\Scripts\python.exe tools\cv\benchmark_meter.py --opencv-threads 16 --output artifacts\gpu-meter\benchmark-16threads.json
```

The official CuPy installation guide documents the Windows wheels and `[ctk]`
runtime dependencies. A compatible NVIDIA driver is still required.
[CuPy installation](https://docs.cupy.dev/en/stable/install.html).

Local evidence is under `artifacts/gpu-meter/`:

- `benchmark.json`: one-thread mask test, input hashes, parity, stage timings
  and all raw samples.
- `benchmark-16threads.json`: same mask test with the original OpenCV thread
  count.
- `benchmark-contours-16threads.json`: generic contour microbenchmark; not the
  full detector's specialized contour filter.
- `detector_compare.py` and `detector-comparison.json`: actual detector replay,
  explicitly composed fixtures, baseline source hash, original/vectorized/
  contour variants, observations and raw samples.
- `environment.txt`: exact installed benchmark packages.

The Python benchmark kernel's HSV convention can be checked against
[OpenCV 4.13.0's conversion source](https://github.com/opencv/opencv/blob/4.13.0/modules/imgproc/src/color_hsv.simd.hpp).
The benchmark helper is developer tooling, not an Apollo CV script or a
production CUDA backend. The current production rail backend is the separate
`python/apollo_cv/meter_cuda.py` module described above.
