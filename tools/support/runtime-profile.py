"""Read ONLY named dependency metadata; never import CUDA or load model weights."""
import importlib.metadata
import json
import platform

ALLOWLIST = ("numpy", "opencv-python", "onnxruntime", "onnxruntime-gpu", "torch",
             "ultralytics", "nvidia-cuda-runtime-cu12", "nvidia-cudnn-cu12", "cupy-cuda12x")


def collect(version=importlib.metadata.version):
    result = {"python": platform.python_version()}
    for name in ALLOWLIST:
        try:
            result[name] = str(version(name))[:64]
        except importlib.metadata.PackageNotFoundError:
            result[name] = "unknown"
    return result


def main():
    print(json.dumps(collect(), separators=(",", ":")))

if __name__ == "__main__": main()
