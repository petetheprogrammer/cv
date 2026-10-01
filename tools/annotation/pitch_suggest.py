"""Explicit single-frame ball suggestions with confidence-independent caches."""
import hashlib
import json
import math
import gc
from pathlib import Path
import sys
import time

from project import contained, read_json
from pitch_data import atomic_json, image_path, project

FLOOR = .01


def model_key(request, engine):
    if engine == 'sam3':
        from sam3_backend import model_identity
        folder = Path(request['model']).resolve(strict=True)
        identity = model_identity(folder)
        files = sorted([*folder.glob('*.json'), *folder.glob('*.safetensors')])
        return dict(identity=identity, files=[(p.name, p.stat().st_size, p.stat().st_mtime_ns) for p in files])
    path = Path(request['parent']).resolve(strict=True)
    manifest = read_json(path)
    if manifest.get('classes') != ['ball']:
        raise ValueError('Choose a completed ball-only model')
    weights = (path.parent / manifest['model']).resolve(strict=True)
    return dict(path=str(path), manifest_sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                weights=(str(weights), weights.stat().st_size, weights.stat().st_mtime_ns))


class SuggestionModels:
    """One resident model, reused across frames; changed weights force a reload."""
    def __init__(self):
        self.model = None
        self.key = None
        self.torch_ready = False
        self.loads = 0

    def close(self):
        self.model = None
        self.key = None
        gc.collect()
        if self.torch_ready:
            import torch
            torch.cuda.empty_cache()

    def predict(self, image_file, frame, flight, request, engine, emit):
        key = (engine, json.dumps(model_key(request,engine),sort_keys=True))
        if key != self.key:
            self.close()
        if engine == 'sam3':
            import torch
            from PIL import Image
            from sam3_backend import Sam3Annotator
            from worker import detection_rectangle, restore_detection_boxes
            if not self.torch_ready:
                torch.set_num_threads(2)
                torch.set_num_interop_threads(2)
                self.torch_ready = True
            with Image.open(image_file) as source:
                image = source.convert('RGB')
            if image.size != (frame['width'], frame['height']):
                raise ValueError('Recorded image dimensions changed')
            bounds = detection_rectangle(*image.size, flight)
            if self.model is None:
                self.model = Sam3Annotator(request['model'],emit)
                self.key = key; self.loads += 1
            else:
                emit(state='suggesting',message='SAM 3 is already loaded. Processing this frame...')
            boxes,scores = self.model.predict(image.crop(bounds),'baseball in flight',FLOOR)
            return [dict(box=b,score=s,label=0) for b,s in zip(restore_detection_boxes(boxes,bounds),scores)],self.model.identity
        here = Path(__file__).resolve().parent
        for base in (here.parent,here.parent.parent):
            if (base/'scripts/cv/aim_engine.py').exists():
                sys.path[:0] = [str(base/'scripts/cv'),str(base/'python')];break
        import cv2
        from aim_engine import Detector,Settings
        image = cv2.imread(str(image_file))
        if image is None or image.shape[:2] != (frame['height'],frame['width']):
            raise ValueError('Cannot decode recorded image at its original dimensions')
        if self.model is None:
            emit(state='loading',message='Loading ball model for this review session...')
            self.model = Detector(request['parent'])
            self.key = key; self.loads += 1
        detections = self.model.detect(image,Settings(confidence=FLOOR))
        return [dict(box=[float(v) for v in d.box],score=float(d.confidence),label=int(getattr(d,'label',0))) for d in detections],dict(path=request['parent'])


def predict(image_file, frame, flight, request, engine, emit):
    models = SuggestionModels()
    try:return models.predict(image_file,frame,flight,request,engine,emit)
    finally:models.close()


def candidates_in_window(candidates, frame, flight, confidence):
    result = []
    width, height = frame['width'], frame['height']
    for candidate in candidates:
        box = candidate.get('box', [])
        score = candidate.get('score', 0)
        if len(box) != 4 or not all(isinstance(v,(int,float)) and math.isfinite(v) for v in [*box,score]): continue
        x1,y1,x2,y2 = box
        if (candidate.get('label',0) != 0 or not confidence <= score <= 1
                or not 0 <= x1 < x2 <= width or not 0 <= y1 < y2 <= height
                or (x2-x1)*(y2-y1) > width*height*.015): continue
        x,y = (x1+x2)/2,(y1+y2)/2
        if flight[0]*width <= x <= flight[2]*width and flight[1]*height <= y <= flight[3]*height:
            result.append(dict(box=box, score=score, label=0))
    return sorted(result, key=lambda d:d['score'], reverse=True)


def suggest(root, request, cancelled=lambda:False, emit=lambda **kw:None, predictor=None):
    project(root)
    engine = request.get('suggestion_engine','model')
    if engine not in ('model','sam3'): raise ValueError('Choose Latest ball model or SAM 3')
    confidence = float(request.get('suggestion_confidence', .15))
    if not FLOOR <= confidence <= .95: raise ValueError('Confidence must be between 1% and 95%')
    ident = request.get('pitch_id','')
    if not ident or Path(ident).name != ident or '/' in ident or '\\' in ident:
        raise ValueError('Invalid selected pitch')
    folder = contained(Path(root)/'pitches',ident)
    metadata_path, labels_path = folder/'pitch.json', folder/'labels.json'
    metadata_bytes, labels_bytes = metadata_path.read_bytes(), labels_path.read_bytes()
    pitch, labels = read_json(metadata_path), read_json(labels_path)
    frames, rows = pitch['frames'], labels['frames']
    if (pitch.get('schema') != 'apollo.pitch/1' or pitch.get('id') != ident
            or labels.get('schema') != 'apollo.pitch-labels/1' or len(frames) != len(rows)
            or any(f['sequence'] != r.get('sequence') for f,r in zip(frames,rows))):
        raise ValueError('Pitch review no longer matches its recording')
    index = request.get('frame_index')
    if (type(index) is not int or not 0 <= labels['first'] <= index <= labels['last'] < len(frames)
            or frames[index]['sequence'] != request.get('sequence')):
        raise ValueError('Select a frame inside the retained pitch range')
    row, frame = rows[index], frames[index]
    retry = row.get('source') == 'frame_suggestion'
    if labels.get('prelabel') or labels.get('review') != 'pending' or row.get('review') != 'pending' or (row.get('boxes') and not retry):
        raise ValueError('Choose a missing, unreviewed frame. Existing edits and accepted frames are kept.')
    if cancelled(): raise InterruptedError('Frame suggestion cancelled')
    image_file = image_path(folder,frame)
    flight = pitch['flight']
    if (len(flight)!=4 or not all(isinstance(v,(int,float)) and math.isfinite(v) for v in flight)
            or not 0<=flight[0]<flight[2]<=1 or not 0<=flight[1]<flight[3]<=1):
        raise ValueError('Invalid recorded detection window')
    identity = model_key(request,engine)
    key = hashlib.sha256(json.dumps(dict(engine=engine,identity=identity,image=frame['sha256'],
        width=frame['width'],height=frame['height'],flight=flight,algorithm=1,floor=FLOOR),sort_keys=True).encode()).hexdigest()
    cache_dir = contained(root,'frame-suggestions')
    cache_path = contained(cache_dir,key+'.json')
    cached = False; cache = None
    if cache_path.exists():
        try:
            value = read_json(cache_path)
            if value.get('key') == key and isinstance(value.get('candidates'),list):cache=value;cached=True
        except (OSError,ValueError): pass
    if cache is None:
        candidates, backend = (predictor or predict)(image_file,frame,flight,request,engine,emit)
        if cancelled(): raise InterruptedError('Frame suggestion cancelled; review unchanged')
        # Store only measured, plausible ball candidates. Confidence retries do
        # not need GPU/model imports, including a miss followed by a lower threshold.
        cache = dict(key=key,candidates=candidates_in_window(candidates,frame,flight,FLOOR),backend=backend)
        cache_dir.mkdir(exist_ok=True)
        atomic_json(cache_path,cache)
    else:
        emit(state='suggesting',message='Reusing this frame\'s detections at the new confidence...')
    candidates = candidates_in_window(cache['candidates'],frame,flight,confidence)
    attempt = dict(engine=engine,model=identity,threshold=confidence,checked=time.time(),cached=cached,
        result='found' if candidates else 'no_detection',candidates=len(candidates))
    row['suggestion_attempt'] = attempt
    if candidates:
        candidate=candidates[0]
        flags=[flag for flag in row.get('flags',[]) if flag not in ('missing_box','single_frame_box_check','recovered_box_check')]
        flags.append('single_frame_box_check')
        row.update(boxes=[candidate['box']],score=candidate['score'],source='frame_suggestion',flags=flags,review='pending',suggestion=attempt)
    elif not row.get('boxes') and 'missing_box' not in row.setdefault('flags',[]):
        row['flags'].append('missing_box')
    if cancelled(): raise InterruptedError('Frame suggestion cancelled; review unchanged')
    if metadata_path.read_bytes()!=metadata_bytes or labels_path.read_bytes()!=labels_bytes:
        raise ValueError('This pitch was edited while processing; no review was overwritten. Retry this frame.')
    image_path(folder,frame)
    atomic_json(labels_path,labels)
    name='SAM 3' if engine=='sam3' else 'Ball model'
    message=(f'{name}: suggested frame {index+1} at {candidates[0]["score"]:.0%}. Check the box, then Accept & next check.' if candidates
        else f'{name}: no ball found above {confidence:.0%}. Lower confidence, switch engine, or draw the box.' + (' Previous suggestion kept.' if row.get('boxes') else ''))
    return dict(message=message,found=bool(candidates),frame_index=index,sequence=frame['sequence'],cached=cached,engine=engine,
        candidate_count=len(candidates),score=candidates[0]['score'] if candidates else None)
