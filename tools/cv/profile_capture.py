"""Bounded, opt-in timings of the real Apollo capture/worker path.

Stop Apollo's CV panel before using this tool. Output is discarded instead of
delivered to a desktop; these measurements exclude USB/HDMI hardware latency,
pipe delivery, JPEG decoding and painting. No Titan interface is opened.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import threading
import time


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--device", type=int, required=True)
    parser.add_argument("--seconds", type=int, default=12)
    parser.add_argument("--worker", type=Path, default=Path(__file__).with_name("worker.py"))
    parser.add_argument("--script", type=Path, required=True)
    parser.add_argument("--api-path", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--save-frame", type=Path)
    parser.add_argument("--settings", type=Path, help="Local script settings JSON; feedback is discarded")
    parser.add_argument("--width", type=int, default=1920)
    parser.add_argument("--height", type=int, default=1080)
    parser.add_argument("--fps", type=int, default=60)
    args = parser.parse_args()
    if not 0 <= args.device <= 31 or not 5 <= args.seconds <= 30:
        parser.error("Device must be 0..31; duration must be 5..30 seconds")
    if args.output.exists() or (args.save_frame and args.save_frame.exists()):
        parser.error("Output paths must be new")

    import cv2
    import numpy as np

    spec = importlib.util.spec_from_file_location("apollo_profile_worker", args.worker.resolve())
    worker = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(worker)
    stopped, finished = threading.Event(), threading.Event()

    def watchdog():
        if not finished.wait(65):
            os._exit(124)  # Bound a blocked driver open/read or local callback.

    threading.Thread(target=watchdog, daemon=True).start()
    records, rows = {}, []
    capture_state = {"returned": 0, "frame": None}
    capture_times = []
    preview_ms = 0.0
    preview_durations = []
    processing_thread = threading.current_thread()
    actual_size = None
    ready_ns = 0
    metadata = {}
    timer = None
    real_capture = cv2.VideoCapture

    class Capture:
        def __init__(self, *values):
            self.inner = real_capture(*values)

        def __getattr__(self, name):
            return getattr(self.inner, name)

        def read(self):
            value = self.inner.read()
            capture_state["returned"] = time.perf_counter_ns()
            capture_state["frame"] = value[1]
            if value[0] and ready_ns and capture_state["returned"]-ready_ns >= 2_000_000_000:
                capture_times.append(capture_state["returned"])
            return value

    original_latest = worker.Latest

    class ProfileLatest(original_latest):
        def put(self, value):
            if isinstance(value, tuple) and len(value) in (3, 4) and type(value[0]) is int:
                sequence = value[0]
                returned = capture_state["returned"]
                records[sequence] = {"returned": returned,
                                     "copyMs": (time.perf_counter_ns() - returned) / 1e6}
                # Replaced frames cannot grow instrumentation state indefinitely.
                records.pop(sequence - 256, None)
            return super().put(value)

        def take(self, *values, **options):
            nonlocal preview_ms
            value = super().take(*values, **options)
            if isinstance(value, tuple) and len(value) in (3, 4) and type(value[0]) is int:
                preview_ms = 0.0
                row = records.get(value[0])
                if row is not None:
                    row["handoffMs"] = (time.perf_counter_ns() - row["returned"]) / 1e6
            return value

    original_preview = worker.make_preview

    def timed_preview(*values):
        nonlocal preview_ms
        started = time.perf_counter_ns()
        result = original_preview(*values)
        duration = (time.perf_counter_ns() - started) / 1e6
        if threading.current_thread() is processing_thread:
            preview_ms = duration
        if ready_ns and started-ready_ns >= 2_000_000_000:
            preview_durations.append(duration)
        return result

    class ProfileWriter(worker.EventWriter):
        def send(self, event, *, frame=False):
            nonlocal ready_ns, metadata, timer, actual_size
            if event["event"] == "ready":
                ready_ns = time.perf_counter_ns()
                metadata = event.copy()
                timer = threading.Timer(args.seconds, stopped.set)
                timer.start()
            started = time.perf_counter_ns()
            super().send(event, frame=frame)
            enqueued_ns = time.perf_counter_ns()
            encoded_ms = (enqueued_ns - started) / 1e6
            if frame:
                actual_size = [event["width"], event["height"]]
                row = records.pop(event["sequence"], None)
                if row and started - ready_ns >= 2_000_000_000 and len(rows) < 7200:
                    row.update(sequence=event["sequence"], processingMs=event["processingMs"],
                               previewMs=preview_ms, encodeEnqueueMs=encoded_ms,
                               workerMs=(enqueued_ns - row["returned"]) / 1e6)
                    rows.append(row)

    class Commands:
        def readline(self, limit):
            stopped.wait()
            return b""

    descriptor = os.open(os.devnull, os.O_WRONLY | getattr(os, "O_BINARY", 0))
    writer = ProfileWriter(descriptor)
    if hasattr(writer, "binary_previews"):
        writer.binary_previews = True
    start = {"version": 1, "command": "start", "deviceIndex": args.device,
             "scriptPath": str(args.script.resolve()),
             "settings": json.loads(args.settings.read_text(encoding="utf-8-sig")) if args.settings else {},
             "width": args.width, "height": args.height, "fps": args.fps}
    error = None
    try:
        worker.Latest = ProfileLatest
        worker.make_preview = timed_preview
        cv2.VideoCapture = Capture
        worker.execute(worker.validate_start(start), writer, Commands(), stopped,
                       str(args.api_path.resolve()))
    except Exception as exception:
        error = str(exception)
    finally:
        stopped.set()
        if timer:
            timer.cancel()
        writer.close()
        os.close(descriptor)
        cv2.VideoCapture = real_capture
        finished.set()

    def stats(key):
        values = np.array([row[key] for row in rows], dtype=float)
        return {"mean": float(values.mean()), "p50": float(np.percentile(values, 50)),
                "p95": float(np.percentile(values, 95)), "max": float(values.max())}

    report = {"actualCapture": True, "hardwareLatencyMeasured": False,
              "previewTransport": getattr(worker, "PREVIEW_TRANSPORT", "base64"),
              "desktopDeliveryMeasured": False, "warmupSeconds": 2,
              "source": metadata, "actualFrameSize": actual_size,
              "opencvThreads": cv2.getNumThreads(),
              "worker": str(args.worker.resolve()), "script": str(args.script.resolve()),
              "sha256": {name: hashlib.sha256(path.read_bytes()).hexdigest() for name, path in
                         (("worker", args.worker), ("script", args.script),
                          ("profiler", Path(__file__)))},
              "samples": len(rows), "error": error,
              "observedCaptureReadHz": ((len(capture_times)-1)*1e9/(capture_times[-1]-capture_times[0])) if len(capture_times)>1 else 0,
              "captureReadSamples": len(capture_times),
              "previewEncodingMs": {"p50": float(np.percentile(preview_durations, 50)),
                                    "p95": float(np.percentile(preview_durations, 95))} if preview_durations else {},
              "timingsMs": {key: stats(key) for key in
                            ("copyMs", "handoffMs", "processingMs", "previewMs",
                             "encodeEnqueueMs", "workerMs")} if rows else {},
              "observedResultHz": ((len(rows) - 1) * 1e9 /
                                   (rows[-1]["returned"] - rows[0]["returned"])) if len(rows) > 1 else 0,
              "rows": rows}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    if args.save_frame and capture_state["frame"] is not None:
        args.save_frame.parent.mkdir(parents=True, exist_ok=True)
        if not cv2.imwrite(str(args.save_frame), capture_state["frame"]):
            raise RuntimeError("Could not save captured frame")
    print(json.dumps({key: value for key, value in report.items() if key != "rows"}, indent=2))
    return 0 if rows and not error else 1


if __name__ == "__main__":
    raise SystemExit(main())
