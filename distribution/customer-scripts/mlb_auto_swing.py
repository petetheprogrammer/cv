"""Raw ball-detection adapter; swing timing and PCI live in licensed native code.

APBD measurements cannot request button presses, deadlines or controller axes.
No package bytes, run tokens or contact-calibration measurements enter Python.
"""
import hashlib
import math
from pathlib import Path
import struct
import time
from types import SimpleNamespace
import cv2
from apollo_cv import Result
from aim_engine import Detector
from rectangle_detection import find_rectangle
from detection_recording import DetectionRecording

_detector = None
_model = ''
_model_hash = bytes(32)
_settings = None
_previous = None
_previous_region = None
_threads = None
_last_zone_check = 0
_zone = None
_recording = None


def _read(value):
    def numeric(key, default, low, high, integral=False):
        n=value.get(key,default)
        if type(n) not in (int,float) or not math.isfinite(n) or not low<=n<=high or (integral and int(n)!=n):
            raise ValueError(f'Invalid detection setting: {key}')
        return n
    def boolean(key,default=False):
        n=value.get(key,default)
        if type(n) is not bool:raise ValueError(f'Invalid detection setting: {key}')
        return n
    def box(key,default):
        b=value.get(key,default)
        if not isinstance(b,(list,tuple)) or len(b)!=4 or any(type(n) not in (int,float) or not math.isfinite(n) for n in b):
            raise ValueError(f'Invalid detection box: {key}')
        x,y,w,h=b
        if min(x,y)<0 or min(w,h)<.01 or x+w>1.00000001 or y+h>1.00000001:raise ValueError(f'Invalid detection box: {key}')
        return tuple(b)
    return SimpleNamespace(confidence=numeric('swing_confidence',.35,.01,.95),revision=int(numeric('swing_revision',1,1,0xffffffff,True)),
        edit=int(numeric('swing_edit_box',0,0,2,True)),focus=boolean('swing_focus_detection'),auto_zone=boolean('swing_auto_zone'),
        pitch_box=box('swing_pitch_box',(.35,.15,.30,.40)),zone_box=box('swing_zone_box',(.40,.52,.20,.32)),
        aligned_zone=box('swing_detect_zone',None) if 'swing_detect_zone' in value else None,
        detect_zone=box('swing_detect_zone',value.get('swing_zone_box',(.40,.52,.20,.32))))


def _region(settings,width,height):
    if not settings.focus:return (0,0,width,height)
    boxes=[(b[0]*width,b[1]*height,(b[0]+b[2])*width,(b[1]+b[3])*height) for b in (settings.pitch_box,settings.detect_zone)]
    left,top=min(b[0] for b in boxes),min(b[1] for b in boxes)
    right,bottom=max(b[2] for b in boxes),max(b[3] for b in boxes)
    w,h=min(width,max(width*.40,(right-left)*3)),min(height,max(height*.60,(bottom-top)*2))
    x,y=max(0,min(width-w,(left+right-w)/2)),max(0,min(height-h,(top+bottom-h)/2))
    sw,sh=max(w*.90,right-left),max(h*.90,bottom-top)
    x=max(0,min(width-sw,max(right-sw,min(left,x+(w-sw)/2))))
    y=max(0,min(height-sh,max(bottom-sh,min(top,y+(h-sh)/2))))
    return int(x),int(y),min(width,math.ceil(x+sw)),min(height,math.ceil(y+sh))


def configure(settings):
    global _detector,_model,_model_hash,_settings,_threads,_recording
    close();_settings=_read(settings);_model=settings.get('swing_model','')
    if not isinstance(_model,str):raise ValueError('Choose an Apollo ball-model manifest')
    _threads=cv2.getNumThreads();cv2.setNumThreads(2)
    try:
        if _model:
            path=Path(_model)
            if path.stat().st_size>65536:raise ValueError('Ball-model manifest is too large')
            _model_hash=hashlib.sha256(path.read_bytes()).digest();_detector=Detector(_model)
            if not _detector.allowed or any(_detector.labels[i].strip().casefold() not in ('ball','baseball') for i in _detector.allowed):
                raise ValueError('Select only ball/baseball target classes')
    except Exception:
        close();raise
    _recording=DetectionRecording()


def update_settings(settings):
    global _settings,_previous,_previous_region,_last_zone_check,_zone
    if settings.get('swing_model','')!=_model:raise ValueError('Stop vision before changing the ball model')
    updated=_read(settings)
    if updated!=_settings:_previous=_previous_region=None;_last_zone_check=0;_zone=None
    _settings=updated


def encode(revision,model_hash,detections,new_frame,ready,zone=None,overflow=False):
    if len(detections)>8:overflow=True;detections=[]
    flags=int(new_frame)|(int(ready)<<1)|(int(zone is not None)<<2)|(int(overflow)<<3)
    packet=struct.pack('>4sBBBBI32s4f',b'APBD',1,flags,len(detections),0,revision,model_hash,*(zone or (0,0,0,0)))
    return packet+b''.join(struct.pack('>5f',*d) for d in detections)


def process(frame,context):
    global _previous,_previous_region,_last_zone_check,_zone
    if _settings is None:raise RuntimeError('Configure the ball detector first')
    if _recording is not None:_recording.offer(frame,context)
    height,width=frame.shape[:2];now=time.perf_counter_ns();captured=context.captured_ns
    fresh=captured>0 and 0<=now-captured<75_000_000
    detections=[];new_frame=True;region=_region(_settings,width,height)
    if fresh and not _settings.edit:
        if _settings.auto_zone and captured-_last_zone_check>=100_000_000:
            candidate=find_rectangle(frame,_settings.zone_box);_zone=candidate.box if candidate else None;_last_zone_check=captured
        if _detector is not None:
            left,top,right,bottom=region;pixels=frame[top:bottom,left:right]
            new_frame=not (_previous_region==region and _previous is not None and pixels.shape==_previous.shape and cv2.norm(pixels,_previous,cv2.NORM_INF)==0)
            if new_frame:
                _previous=pixels.copy();_previous_region=region
                detections=[(d.box[0]+left,d.box[1]+top,d.box[2]+left,d.box[3]+top,d.confidence) for d in _detector.detect(pixels,_settings)]
    else:_previous=_previous_region=None
    feedback=encode(_settings.revision,_model_hash,detections,new_frame,_detector is not None,_zone if _settings.auto_zone else None)
    preview=None
    if getattr(context,'preview_requested',True):
        preview=frame.copy()
        zone=_settings.zone_box;zone_color=(255,220,0);zone_label='Manual strike zone'
        if _settings.auto_zone:
            if _settings.edit==2:
                zone_color=(170,170,170);zone_label='Adjusting strike-zone search guide'
            elif _settings.aligned_zone is None:
                zone_color=(170,170,170);zone_label='Searching for game strike zone'
            else:
                # Only the native engine's confirmed, pitch-held zone is authoritative.
                # Match its 20% swing allowance without changing the detection crop.
                x,y,w,h=_settings.aligned_zone;zone=(x-w*.1,y-h*.1,w*1.2,h*1.2)
                zone_label='Auto strike zone (+20%)'
        for box,color in [(_settings.pitch_box,(0,220,255)),(zone,zone_color)]:
            x,y,w,h=box;cv2.rectangle(preview,(round(x*width),round(y*height)),(round((x+w)*width),round((y+h)*height)),color,2)
        label_width,label_height=cv2.getTextSize(zone_label,cv2.FONT_HERSHEY_SIMPLEX,.6,1)[0]
        label_at=(max(4,min(round(zone[0]*width),width-label_width-4)),max(label_height+4,min(round(zone[1]*height)-10,height-4)))
        cv2.putText(preview,zone_label,label_at,cv2.FONT_HERSHEY_SIMPLEX,.6,(0,0,0),3,cv2.LINE_AA)
        cv2.putText(preview,zone_label,label_at,cv2.FONT_HERSHEY_SIMPLEX,.6,zone_color,1,cv2.LINE_AA)
        for x1,y1,x2,y2,confidence in detections:cv2.rectangle(preview,(round(x1),round(y1)),(round(x2),round(y2)),(80,255,100),1)
        cv2.putText(preview,'Ball detection | swing status in Apollo',(18,30),cv2.FONT_HERSHEY_SIMPLEX,.65,(255,255,255),2)
    return Result(preview=preview,feedback=feedback)


def close():
    global _detector,_model,_model_hash,_settings,_previous,_previous_region,_threads,_last_zone_check,_zone,_recording
    if _recording is not None:_recording.close();_recording=None
    _detector=None;_model='';_model_hash=bytes(32);_settings=None;_previous=_previous_region=None;_last_zone_check=0;_zone=None
    if _threads is not None:cv2.setNumThreads(_threads);_threads=None
