"""Opt-in bounded local Auto Swing recording; absent env var means no I/O."""
from dataclasses import asdict
import json
import os
from pathlib import Path
import queue
import threading
import time


class SwingDiagnostics:
    def __init__(self):
        self.path = None
        self.queue = queue.Queue(maxsize=4)
        self.stop = threading.Event()
        self.thread = None
        self.started = time.perf_counter_ns()
        self.dropped = 0
        location = os.environ.get('APOLLO_SWING_DIAGNOSTICS', '')
        if not location:
            return
        self.path = Path(location)/('vision-'+str(self.started))
        try:
            self.path.mkdir(parents=True, exist_ok=False)
        except OSError as error:
            print(f'Auto Swing diagnostic unavailable: {error}')
            self.path = None
            return
        self.thread = threading.Thread(target=self._write, daemon=True, name='SwingDiagnosticWriter')
        self.thread.start()
        print(f'Auto Swing diagnostic: {self.path} (180 seconds, at most 4 GiB of images)')

    def offer(self, frame, context, settings, engine, detections, feedback):
        if self.path is None or self.stop.is_set(): return
        now = time.perf_counter_ns()
        if now-self.started > 180_000_000_000:
            self.stop.set()
            return
        # Avoid constructing the telemetry row and copying a full frame
        # when the background recorder is already at capacity.
        if self.queue.full():
            self.dropped += 1
            return
        row = {'sequence':context.sequence, 'captured_ns':context.captured_ns,
               'width':frame.shape[1], 'height':frame.shape[0],
               'processed_ns':now, 'age_ms':(now-context.captured_ns)/1e6,
               'settings':asdict(settings), 'detections':[asdict(d) for d in detections],
               'samples':list(engine.track.samples), 'sizes':list(engine.track.sizes), 'confirmed':engine.track.confirmed,
               'measured':engine.measured_this_frame, 'message':engine.message,
               'repeated_frame':engine.repeated_this_frame, 'measurement_ns':engine.track.last_ns,
               'prediction':asdict(engine.prediction) if engine.prediction else None,
               'pci':engine.pci.axes, 'feedback':feedback.hex(), 'dropped':self.dropped}
        if engine.track.calibration is not None:
            row['contact_calibration'] = asdict(engine.track.calibration)
        row.update(coasting=engine.pci.coasting, pci_lease_ms=engine.pci.lease_ms,
                   pci_target=engine.pci.target, pci_projected_contact=engine.pci.projected_contact,
                   pci_response=engine.pci.response, pci_response_ms=engine.pci.response_ms,
                   pci_forecast_ready=engine.pci.forecast_ready, pci_projection_ns=engine.pci.projection_ns,
                   pending=engine.pending,
                   wall_time_ns=time.time_ns())
        try: self.queue.put_nowait((frame.copy(), row))
        except queue.Full: self.dropped += 1

    def _write(self):
        import cv2
        total = 0
        try:
            with (self.path/'frames.jsonl').open('x', encoding='utf-8') as log:
                while not self.stop.is_set() or not self.queue.empty():
                    try: frame, row = self.queue.get(timeout=.1)
                    except queue.Empty: continue
                    row['frame_file']=None
                    if total < 4*1024**3:
                        okay, jpg = cv2.imencode('.jpg', frame, [cv2.IMWRITE_JPEG_QUALITY,90])
                        if not okay: raise RuntimeError('Diagnostic image encoding failed')
                        if total+jpg.nbytes <= 4*1024**3:
                            name=f"frame-{row['sequence']:08d}.jpg"
                            (self.path/name).write_bytes(memoryview(jpg))
                            total += jpg.nbytes
                            row['frame_file']=name
                        else:
                            total = 4*1024**3
                    log.write(json.dumps(row,default=lambda x:x.item())+'\n')
                    log.flush()
        except Exception as error:
            print(f'Auto Swing diagnostic stopped: {error}')
        finally: self.stop.set()

    def close(self):
        self.stop.set()
        if self.thread is not None: self.thread.join(timeout=3)
