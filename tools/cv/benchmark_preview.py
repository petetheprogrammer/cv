"""Offline comparison of worker packet size and serialization, without a camera."""
import argparse
import base64
import json
import statistics
import struct
import time

import cv2
import numpy as np

import worker


def benchmark(pixels, iterations):
    # Share the same encoded bytes. This excludes capture, JPEG compression,
    # pipe delivery, desktop parsing, decoding, display and controller work.
    jpeg = base64.b64decode(worker.make_preview(pixels, cv2))
    fields = dict(version=1, event="frame", sequence=101, visionRevision=1,
                  capturedMs=2251, capturedNs=2251000000, completedMs=2252,
                  processingMs=0.75, width=1920, height=1080, feedbackHex="",
                  previewSequence=100, previewCapturedMs=2235)

    def legacy():
        encoded = base64.b64encode(jpeg).decode("ascii")
        return worker.encode_event(dict(fields, previewJpegBase64=encoded))

    def binary():
        return worker.encode_event(dict(fields, previewJpeg=memoryview(jpeg)))

    samples = {"legacy": [], "binary": []}
    sizes = {}
    paths = (("legacy", legacy), ("binary", binary))
    for i in range(iterations + 5):
        for name, encode in paths[::1 if i % 2 else -1]:
            start = time.perf_counter_ns()
            packet = encode()
            duration = (time.perf_counter_ns() - start) / 1e6
            if i >= 5:
                samples[name].append(duration)
            sizes[name] = len(packet)
            if i == 0:
                assert struct.unpack_from("<I", packet)[0] == len(packet) - 4
                if name == "legacy":
                    metadata = json.loads(packet[4:])
                    image = base64.b64decode(metadata.pop("previewJpegBase64"))
                else:
                    magic, length = struct.unpack_from("<4sI", packet, 4)
                    assert magic == b"APJ1"
                    metadata = json.loads(packet[12:12 + length])
                    image = packet[12 + length:]
                assert metadata == fields and image == jpeg
            del packet
    for name, timings in samples.items():
        p95 = statistics.quantiles(timings, n=100, method="inclusive")[94]
        print(f"  {name:6} {sizes[name]:9,d} bytes   median {statistics.median(timings):.3f} ms"
              f"   p95 {p95:.3f} ms")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--iterations", type=int, default=100)
    args = parser.parse_args()
    if args.iterations < 2:
        parser.error("Use at least two iterations")
    rng = np.random.default_rng(123)
    for scale in (8, 1):
        pixels = rng.integers(0, 256, (1080 // scale, 1920 // scale, 3), dtype=np.uint8)
        if scale != 1:
            pixels = cv2.resize(pixels, (1920, 1080), interpolation=cv2.INTER_LINEAR)
        print("1080p synthetic " + ("smooth" if scale != 1 else "noise"))
        benchmark(pixels, args.iterations)


if __name__ == "__main__":
    main()
