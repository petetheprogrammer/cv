"""Real worker and OpenCV encoder with a synthetic, hardware-free source."""
import os
from pathlib import Path
import sys
import time

import cv2
import numpy as np


class SyntheticCapture:
    def __init__(self, index, backend):
        self.pixels = np.full((1080, 1920, 3), (18, 75, 220), dtype=np.uint8)

    def read(self):
        time.sleep(0.04)
        return True, self.pixels

    def isOpened(self):
        return True

    def getBackendName(self):
        return "OFFLINE_TEST"

    def get(self, prop):
        return {cv2.CAP_PROP_FRAME_WIDTH: 1920, cv2.CAP_PROP_FRAME_HEIGHT: 1080,
                cv2.CAP_PROP_FPS: 25}.get(prop, 0)

    def set(self, prop, value):
        return True

    def release(self):
        pass


def process(frame, context):
    from apollo_cv import Result
    return Result(preview=frame, feedback=b"shown" if context.preview_requested else b"hidden")


if __name__ == "__main__":
    sys.dont_write_bytecode = True
    sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/cv"))
    import worker

    cv2.VideoCapture = SyntheticCapture
    if os.environ.get("APOLLO_CV_PREVIEW_TRANSPORT") != worker.PREVIEW_TRANSPORT:
        raise RuntimeError("The desktop did not advertise binary preview support")
    sys.exit(worker.main())
