"""Opt-in, bounded raw-frame evidence for local measurement review.

No controller logic, credentials or native implementation is recorded. A slow
disk drops diagnostic frames instead of delaying inference or native output.
"""
import json
import os
from pathlib import Path
import queue
import threading
import time
import cv2


class DetectionRecording:
    def __init__(self):
        self.queue=queue.Queue(maxsize=3)
        self.stop=threading.Event()
        self.started=time.monotonic()
        self.thread=None
        location=os.environ.get('APOLLO_SWING_DIAGNOSTICS','')
        if location:
            self.path=Path(location)/f'detection-{os.getpid()}-{time.perf_counter_ns()}'
            self.path.mkdir(parents=True,exist_ok=False)
            self.thread=threading.Thread(target=self._write,name='apollo-detection-recording',daemon=True)
            self.thread.start()

    def offer(self,frame,context):
        if self.thread is None or self.stop.is_set() or time.monotonic()-self.started>240 or self.queue.full():return
        row=dict(sequence=context.sequence,captured_ns=context.captured_ns)
        try:self.queue.put_nowait((frame.copy(),row))
        except queue.Full:pass

    def _write(self):
        total=0
        try:
            with (self.path/'frames.jsonl').open('x',encoding='utf-8') as log:
                while not self.stop.is_set() or not self.queue.empty():
                    try:frame,row=self.queue.get(timeout=.1)
                    except queue.Empty:continue
                    okay,jpeg=cv2.imencode('.jpg',frame,[cv2.IMWRITE_JPEG_QUALITY,90])
                    if not okay:raise RuntimeError('Could not encode calibration frame')
                    if total+jpeg.nbytes>4*1024**3:break
                    name=f"frame-{row['sequence']:08d}.jpg"
                    (self.path/name).write_bytes(memoryview(jpeg));total+=jpeg.nbytes
                    row['frame_file']=name;log.write(json.dumps(row)+'\n');log.flush()
        except Exception as error:
            print(f'Ball-detection recording stopped: {error}')
        finally:self.stop.set()

    def close(self):
        self.stop.set()
        if self.thread is not None:self.thread.join(timeout=3)
