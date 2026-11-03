"""Raw meter measurements. Release timing lives in licensed native code."""
import hashlib
import math
from pathlib import Path
import struct
import time
import cv2
from apollo_cv import ControllerState, Result
from apollo_cv.meter_detection import MeterDetector

_detector=None
_settings={}
_hash=bytes(32)
_threads=None
_press=None
_release_percent=100.

def _percent(settings):
    value=float(settings.get('release_percent',100))
    if not math.isfinite(value) or not 10<=value<=100:raise ValueError('Meter release point must be between 10 and 100 percent')
    return value

def configure(settings):
    global _detector,_settings,_hash,_threads
    close();_settings=dict(settings)
    _percent(settings)
    model=settings.get('meter_model','')
    if model:
        path=Path(model)
        if path.stat().st_size>65536:raise ValueError('Model manifest is too large')
        _hash=hashlib.sha256(path.read_bytes()).digest()
    _threads=cv2.getNumThreads();cv2.setNumThreads(2)
    try:_detector=MeterDetector(target=settings.get('target','bar_top'),backend=settings.get('meter_backend','auto'),model_path=model,model_confidence=settings.get('meter_confidence',.45))
    except Exception:close();raise

def update_settings(settings):
    global _settings
    for key,default in [('target','bar_top'),('meter_backend','auto'),('meter_model',''),('meter_confidence',.45)]:
        if settings.get(key,default)!=_settings.get(key,default):raise ValueError('Stop vision before changing the meter detector')
    _percent(settings);_settings=dict(settings)

def process(frame,context):
    global _press,_release_percent
    if _detector is None:raise RuntimeError('Configure the meter detector first')
    controller=getattr(context,'controller',ControllerState());captured=getattr(context,'captured_ns',0)
    age=time.perf_counter_ns()-controller.received_ns
    held=controller.connected and controller.fresh and controller.square_held and controller.press_generation>0 and controller.press_ns>0 and -1_000_000<=age<75_000_000 and captured>=controller.press_ns
    observation=None
    if held:
        if _press!=controller.press_generation:_detector.previous=None;_press=controller.press_generation;_release_percent=_percent(_settings)
        observation=_detector.detect(frame)
    else:_detector.previous=None;_press=None
    feedback=struct.pack('>4sBBHI32s',b'APGD',1,1,int(observation is not None),1,_hash)
    if observation:
        o=observation;feedback+=struct.pack('>8f',o.x,o.y,o.width,o.height,o.tip_y,o.entry_y,o.bar_bottom_y or 0,int(o.target_kind!='green_entry'))
    preview=None
    if getattr(context,'preview_requested',True):
        preview=frame.copy()
        if observation:
            o=observation;left=max(0,o.x-4);right=min(frame.shape[1]-1,o.x+o.width+3)
            cv2.rectangle(preview,(left,max(0,int(o.y)-4)),(right,min(frame.shape[0]-1,int(math.ceil(o.y+o.height))+3)),(255,255,0),2)
            target=o.entry_y
            if o.target_kind!='green_entry' and o.bar_bottom_y is not None:
                target+=(o.bar_bottom_y-o.entry_y)*(1-_release_percent/100)
            cv2.line(preview,(left,round(target)),(right,round(target)),(22,255,22),2)
        cv2.putText(preview,'Meter detection | release status in Apollo',(18,30),cv2.FONT_HERSHEY_SIMPLEX,.65,(255,255,255),2)
    return Result(preview=preview,feedback=feedback)

def close():
    global _detector,_settings,_hash,_threads,_press
    if _detector is not None:_detector.close()
    _detector=None;_settings={};_hash=bytes(32);_press=None
    if _threads is not None:cv2.setNumThreads(_threads);_threads=None
