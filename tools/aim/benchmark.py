"""Benchmark a trained model on actual local images; never opens capture or USB."""
import argparse
import json
from pathlib import Path
import sys
import time
import cv2
import numpy as np
ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "python"), str(ROOT / "scripts/cv")]
from aim_engine import Detector, Settings

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--model", required=True)
    parser.add_argument("--images", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    detector = Detector(args.model)
    files = sorted(p for p in args.images.iterdir() if p.suffix.lower() in {".png", ".jpg", ".jpeg"})[:100]
    if not files:
        raise ValueError("No real test images were found")
    durations, counts = [], []
    for file in files:
        frame = cv2.imread(str(file))
        if frame is None:
            raise ValueError(f"Could not read {file.name}")
        started = time.perf_counter_ns()
        detections = detector.detect(frame, Settings())
        durations.append((time.perf_counter_ns()-started)/1e6)
        counts.append(len(detections))
    report = {"kind": "local-image-detector-benchmark", "model": str(Path(args.model).resolve()),
              "image_count": len(files), "provider": detector.session.get_providers(),
              "preprocess_inference_postprocess_ms": {"p50": float(np.percentile(durations, 50)),
                  "p95": float(np.percentile(durations, 95)), "max": max(durations)},
              "detections_per_image": counts, "capture_to_console_measured": False}
    args.output.write_text(json.dumps(report, indent=2), encoding="utf-8")
    print(json.dumps(report, indent=2))

if __name__ == "__main__":
    main()
