"""Raw aim measurements. Tracking and controller decisions run in licensed native code."""
import hashlib
from pathlib import Path
import struct
import time
import cv2
from apollo_cv import Result
from apollo_cv.aim_detection import Detector, Settings, TeamEvidence, team_evidence

_detector=None
_settings=None
_model=''
_hash=bytes(32)
_threads=None

def configure(settings):
    global _detector,_settings,_model,_hash,_threads
    close();_settings=Settings.read(settings);_model=settings.get('aim_model','')
    path=Path(_model)
    if not _model or path.stat().st_size>65536:raise ValueError('Choose an Apollo detection model')
    _hash=hashlib.sha256(path.read_bytes()).digest()
    _threads=cv2.getNumThreads();cv2.setNumThreads(2)
    try:_detector=Detector(_model)
    except Exception:close();raise

def update_settings(settings):
    global _settings
    if settings.get('aim_model','')!=_model:raise ValueError('Stop vision before changing the model')
    _settings=Settings.read(settings)

def process(frame,context):
    if _detector is None:raise RuntimeError('Configure the detector first')
    detections=_detector.detect(frame,_settings)
    evidence=[team_evidence(frame,d) if _settings.team_filter=='red_blue' else TeamEvidence('model') for d in detections]
    eligible=[d for d,t in zip(detections,evidence) if t.team in ('model','enemy')]
    overflow=len(eligible)>8
    if overflow:eligible=[]
    feedback=struct.pack('>4sBBHI32s',b'APAD',1,3 if overflow else 1,len(eligible),_settings.revision,_hash)
    feedback+=b''.join(struct.pack('>6f',*d.box,d.confidence,d.label) for d in eligible)
    preview=None
    if getattr(context,'preview_requested',True):
        preview=frame.copy();h,w=frame.shape[:2]
        cv2.circle(preview,(w//2,h//2),round(_settings.radius),(100,100,100),1)
        for d,t in zip(detections,evidence):
            color=(255,160,70) if t.team=='ally' else (70,220,120) if t.team in ('model','enemy') else (150,150,150)
            x1,y1,x2,y2=map(round,d.box);cv2.rectangle(preview,(x1,y1),(x2,y2),color,2)
            cv2.putText(preview,f'{t.team} {_detector.labels[d.label]} {d.confidence:.2f}',(x1,max(16,y1-5)),cv2.FONT_HERSHEY_SIMPLEX,.5,color,1)
        cv2.putText(preview,'Aim detection | output status in Apollo',(18,30),cv2.FONT_HERSHEY_SIMPLEX,.65,(255,255,255),2)
    return Result(preview=preview,feedback=feedback)

def close():
    global _detector,_settings,_model,_hash,_threads
    _detector=None;_settings=None;_model='';_hash=bytes(32)
    if _threads is not None:cv2.setNumThreads(_threads);_threads=None
