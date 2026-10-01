"""Load the pinned Windows NVIDIA wheels in this interpreter only."""
import os
from pathlib import Path
import sys
import sysconfig

_directories = []

def prepare_cuda():
    if sys.platform == "win32" and not _directories:
        root = Path(sysconfig.get_path("purelib")) / "nvidia"
        paths = [root / name / "bin" for name in
                 ("cuda_runtime", "cuda_nvrtc", "cublas", "cudnn", "cufft", "curand", "nvjitlink")]
        paths = [path for path in paths if path.is_dir()]
        for path in paths:
            _directories.append(os.add_dll_directory(str(path)))
        # cuDNN also loads sublibraries via LoadLibraryA, which searches PATH.
        # Keep these changes local to the Python worker, never system settings.
        os.environ["PATH"] = os.pathsep.join(map(str, paths)) + os.pathsep + os.environ.get("PATH", "")
    import onnxruntime as ort
    ort.preload_dlls(directory="")
    return ort
