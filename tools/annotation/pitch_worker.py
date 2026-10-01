"""Offline pitch labeling, gap recovery and reviewed-batch export."""
import argparse
from collections import OrderedDict
import gc
import hashlib
import json
from pathlib import Path
import sys
import time

# Explicit trusted application resources; never import modules from a dataset.
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from project import read_json, project_lock
from pitch_data import atomic_json, pitches, image_path, select_track, gap_candidates, range_gaps, recovery_detection, export_batch, discard_outside


def emit(**value): print(json.dumps(value, allow_nan=False), flush=True)


def annotation_window(pitch, labels, require_ranges=False):
    frames = pitch['frames']
    if labels:
        if (labels.get('schema') != 'apollo.pitch-labels/1' or len(labels['frames']) != len(frames)
                or any(row.get('sequence') != frame['sequence'] for row,frame in zip(labels['frames'],frames))):
            raise ValueError('Pitch review no longer matches its recording')
        first,last = labels['first'],labels['last']
        if not 0 <= first <= last < len(frames): raise ValueError('Invalid pitch start/end selection')
    ready = bool(labels and (labels.get('range_start_set') and labels.get('range_end_set')
                 or labels.get('range_edited') and not labels.get('prelabel')))
    if require_ranges and not ready: return None
    window = (labels['first'],labels['last']) if labels and labels.get('range_edited') else tuple(pitch.get('retained_range',[0,len(frames)-1]))
    retained=pitch.get('retained_range',[0,len(frames)-1])
    if not retained[0] <= window[0] <= window[1] <= retained[1]:raise ValueError('The selection includes previously discarded frames')
    return window


def annotate(root, request, cancelled):
    from PIL import Image
    from sam3_backend import Sam3Annotator, model_identity
    from worker import detection_rectangle, restore_detection_boxes
    from project import checked_boxes
    threshold = float(request.get('threshold', .25))
    if not .05 <= threshold <= .95: raise ValueError('SAM confidence must be between 5% and 95%')
    jobs = []; waiting = 0
    for folder,pitch in pitches(root,cancelled):
        old = read_json(folder/'labels.json') if (folder/'labels.json').exists() else {}
        if old.get('review') in ('approved','skipped'): continue
        window = annotation_window(pitch,old,request.get('require_ranges',False))
        if window is None: waiting += 1; continue
        jobs.append((folder,pitch,old,window))
    if not jobs: return dict(message=f'No selected ranges to label. Set both pitch start and end first. {waiting} pitches still need a range.', labeled_pitches=0)
    identity = model_identity(request['model'])
    identity['files'] = [(p.name,p.stat().st_size,p.stat().st_mtime_ns) for p in sorted(Path(request['model']).glob('*.safetensors'))]
    pending = []; removed_bytes=0; discarded_frames=0; covered_pitches=0
    for folder,pitch,old,window in jobs:
        signature = hashlib.sha256(json.dumps(dict(model=identity, threshold=threshold,
            prompt=request.get('prompt','baseball in flight'), flight=pitch['flight'], algorithm=3), sort_keys=True).encode()).hexdigest()
        covered = old.get('sam_range',[-1,-1])
        if old.get('signature')==signature and covered[0]<=window[0] and covered[1]>=window[1] and not old.get('prelabel'):
            covered_pitches+=1
            # Also retry cleanup when SAM was saved but a stop occurred before the deletion plan.
            if request.get('discard_outside') and pitch.get('retained_range')!=list(window):
                prior_bytes=pitch.get('trim',{}).get('removed_bytes',0)
                result=discard_outside(folder,pitch,old,cancelled)
                removed_bytes+=result['removed_bytes']-prior_bytes;discarded_frames+=result['discarded_frames']
            continue
        pending.append((folder,pitch,old,window,signature))
    if not pending: return dict(message=f'Selected ranges are already labeled. {removed_bytes/1048576:.1f} MB freed. {waiting} pitches still need a range.',
        labeled_pitches=covered_pitches,removed_bytes=removed_bytes,discarded_frames=discarded_frames)
    import torch
    torch.set_num_threads(2)
    torch.set_num_interop_threads(2)
    model = Sam3Annotator(request['model'], emit)
    identical = OrderedDict()
    total = sum(last-first+1 for _,_,_,(first,last),_ in pending); done = 0; started = time.monotonic()
    for folder, pitch, old, (first,last), signature in pending:
        proposals = []
        journal = folder/'sam-progress.jsonl'
        cached = {}
        if journal.exists():
            for line in journal.read_bytes().splitlines(keepends=True):
                if not line.endswith(b'\n'): break
                entry = json.loads(line)
                if entry.get('signature') == signature: cached[entry['sequence']] = entry
        with journal.open('w', encoding='utf-8') as stream:
            for i in range(first,last+1):
                frame = pitch['frames'][i]
                if cancelled(): raise InterruptedError('Labeling stopped; completed suggestions are saved')
                image_file = image_path(folder,frame)
                key = (frame['sha256'],frame['width'],frame['height'],tuple(pitch['flight']))
                prior = cached.get(frame['sequence'],{})
                row = old['frames'][i] if old else {}
                if row and (row.get('review')!='pending' or row.get('source')=='manual'):
                    proposal = dict(sequence=frame['sequence'],candidates=[],scores=[],signature=signature,preserved_review=True)
                elif prior.get('image_sha256')==frame['sha256'] and not prior.get('preserved_review'):
                    proposal = prior
                elif key in identical:
                    proposal = dict(identical[key], sequence=frame['sequence'])
                    identical.move_to_end(key)
                else:
                    with Image.open(image_file) as source:
                        image = source.convert('RGB')
                    bounds = detection_rectangle(*image.size, pitch['flight'])
                    boxes, scores = model.predict(image.crop(bounds), request.get('prompt','baseball in flight'), threshold)
                    boxes = checked_boxes(restore_detection_boxes(boxes, bounds), frame['width'], frame['height'])
                    order = sorted(range(len(scores)), key=lambda j:scores[j], reverse=True)[:16]
                    proposal = dict(sequence=frame['sequence'], candidates=[boxes[j] for j in order], scores=[scores[j] for j in order], signature=signature)
                proposal['image_sha256']=frame['sha256']
                if not proposal.get('preserved_review'):
                    identical[key] = proposal
                    if len(identical)>512: identical.popitem(last=False)
                proposals.append(proposal); stream.write(json.dumps(proposal)+'\n'); stream.flush()
                done += 1
                emit(state='annotating', done=done, total=total, message=f'Labeling selected ranges: {done}/{total} frames',
                     remaining_seconds=(time.monotonic()-started)/max(1,done)*(total-done))
        selected = select_track(pitch['frames'][first:last+1], proposals)
        rows = list(old['frames']) if old else [dict(sequence=f['sequence'],boxes=[],flags=[],source='unlabeled',review='pending') for f in pitch['frames']]
        for offset,row in enumerate(selected['frames']):
            previous = rows[first+offset]
            if previous.get('review')=='pending' and previous.get('source')!='manual': rows[first+offset]=row
        labels = dict(old) if old else dict(schema='apollo.pitch-labels/1',review='pending')
        labels.update(frames=rows,first=first+selected['first'],last=first+selected['last'])
        if old.get('range_edited'):
            labels.update(first=old['first'],last=old['last'],range_edited=True)
        if pitch['state'] != 'ready' or pitch.get('dropped_frames',0):
            row=labels['frames'][labels['first']]
            if row.get('review')=='pending' and row.get('source')!='manual' and 'recording_interrupted_or_dropped' not in row['flags']:
                row['flags'].append('recording_interrupted_or_dropped')
        labels.update(signature=signature, sam_model=model.identity, generated=time.time(), proposals=proposals,
            proposal_range=[first,last],sam_range=[first,last],prelabel=False)
        from pitch_automation import audit_alignment
        audit_alignment(pitch['frames'], labels)
        atomic_json(folder/'labels.json', labels)
        if request.get('discard_outside'):
            emit(state='trimming',message='Labels saved. Removing frames outside the selected range...')
            prior_bytes=pitch.get('trim',{}).get('removed_bytes',0)
            result=discard_outside(folder,pitch,labels,cancelled)
            removed_bytes+=result['removed_bytes']-prior_bytes;discarded_frames+=result['discarded_frames']
    del model; gc.collect()
    return dict(message=f'SAM labeled {total} selected frames. {removed_bytes/1048576:.1f} MB freed. {waiting} pitches still need a range.',
                labeled_pitches=len(pending),frames=total,waiting_for_range=waiting,removed_bytes=removed_bytes,discarded_frames=discarded_frames)


def recover(root, request, cancelled):
    if request.get('adaptive_recovery'):
        from pitch_automation import recover_adaptive
        return recover_adaptive(root, request, cancelled, emit)
    for base in (HERE.parent, HERE.parent.parent):
        if (base/'scripts/cv/aim_engine.py').exists():
            sys.path[:0] = [str(base/'scripts/cv'), str(base/'python')]; break
    import cv2
    from aim_engine import Detector, Settings
    manifest = request.get('parent', '')
    if not manifest: return dict(message='No recovery model selected; gaps remain flagged.')
    if read_json(manifest).get('classes') != ['ball']:
        raise ValueError('Gap recovery requires a ball-only model')
    mode = request.get('recovery_mode', 'short')
    if mode not in ('short', 'range'): raise ValueError('Unknown recovery mode')
    confidence = float(request.get('recovery_confidence', .15))
    if not .01 <= confidence <= .95: raise ValueError('Gap-fill confidence must be between 1% and 95%')
    manifest = str(Path(manifest).resolve())
    manifest_hash = hashlib.sha256(Path(manifest).read_bytes()).hexdigest()
    selected = request.get('pitch_id')
    jobs = []
    for folder,pitch in pitches(root,cancelled):
        if selected and pitch['id'] != selected: continue
        path = folder/'labels.json'
        if not path.exists(): continue
        labels = read_json(path)
        if labels['review'] != 'pending' or labels.get('prelabel'): continue
        # Validate the review and use its chosen boundaries in either mode.
        missing = dict(range_gaps(pitch['frames'], labels))
        gaps = list(missing.items()) if mode == 'range' else [(i,expected) for i,expected in
            gap_candidates(pitch['frames'], labels, int(request.get('streak',3)), float(request.get('gap_ms',40))) if i in missing]
        if gaps: jobs.append((folder,pitch,labels,gaps))
    total = sum(len(gaps) for _,_,_,gaps in jobs)
    if not total: return dict(message='No unreviewed missing boxes in the selected range. Manual edits and reviewed frames are kept.', checked=0, recovered=0, remaining=0)
    detector = None; recovered = 0; done = 0; identical = OrderedDict(); started = time.monotonic()
    emit(state='recovering', done=0, total=total, message=f'Loading ball model for {total} missing frames: {Path(manifest).stem}')
    for folder,pitch,labels,gaps in jobs:
        path = folder/'labels.json'
        for i,expected in gaps:
            if cancelled(): raise InterruptedError('Recovery stopped; completed suggestions are saved')
            if detector is None: detector = Detector(manifest)
            if cancelled(): raise InterruptedError('Recovery stopped; completed suggestions are saved')
            frame = pitch['frames'][i]
            image_file = image_path(folder,frame)
            key = (frame['sha256'], frame['width'], frame['height'])
            if key in identical:
                detections = identical[key]; identical.move_to_end(key)
            else:
                image = cv2.imread(str(image_file))
                if image is None or image.shape[:2] != (frame['height'],frame['width']):
                    raise ValueError('Cannot decode recorded image at its original dimensions')
                detections = detector.detect(image, Settings(confidence=confidence))
                identical[key] = detections
                if len(identical)>512: identical.popitem(last=False)
            candidate = recovery_detection(detections, expected, frame, pitch['flight'], confidence)
            row = labels['frames'][i]
            row['recovery_attempt'] = dict(model=manifest, manifest_sha256=manifest_hash,
                confidence=confidence, checked=time.time(), result='found' if candidate is not None else 'missing_or_ambiguous')
            if candidate is not None:
                flags = [flag for flag in row.get('flags',[]) if flag != 'missing_box']
                if 'recovered_box_check' not in flags: flags.append('recovered_box_check')
                row.update(boxes=[list(candidate.box)], score=float(candidate.confidence),
                    source='current_model', flags=flags, recovery_model=manifest,
                    recovery_manifest_sha256=manifest_hash)
                recovered += 1
            elif 'missing_box' not in row.setdefault('flags',[]): row['flags'].append('missing_box')
            atomic_json(path, labels)
            done += 1
            emit(state='recovering', done=done, total=total,
                message=f'Checking missing frames: {done}/{total} | {recovered} model suggestions | {done-recovered} still missing',
                remaining_seconds=(time.monotonic()-started)/done*(total-done))
    return dict(message=f'Gap check complete: {recovered} model suggestions; {total-recovered} still missing. Review suggestions and correct remaining misses.',
                checked=total, recovered=recovered, remaining=total-recovered, recovery_model=manifest)


def suggestion_commands(stream, idle_seconds):
    """Read a bounded pipe without blocking a CRT stdin lock during DLL imports.

    Windows numerical libraries can deadlock loading alongside a thread blocked
    in TextIOWrapper.readline(). Poll available bytes on the main thread instead.
    """
    import os
    try:fd=stream.fileno()
    except (AttributeError,OSError):
        for line in stream:
            if len(line)>65536:raise ValueError('Suggestion command is too large')
            yield json.loads(line)
        return
    if os.name=='nt':
        import ctypes
        import msvcrt
        from ctypes import wintypes
        peek=ctypes.WinDLL('kernel32',use_last_error=True).PeekNamedPipe
        peek.argtypes=[wintypes.HANDLE,wintypes.LPVOID,wintypes.DWORD,wintypes.LPVOID,ctypes.POINTER(wintypes.DWORD),wintypes.LPVOID]
        peek.restype=wintypes.BOOL;handle=msvcrt.get_osfhandle(fd)
    else:
        import select
    pending=b'';deadline=time.monotonic()+idle_seconds
    while True:
        if b'\n' in pending:
            line,pending=pending.split(b'\n',1)
            yield json.loads(line)
            deadline=time.monotonic()+idle_seconds
            continue
        if len(pending)>65536:raise ValueError('Suggestion command is too large')
        if time.monotonic()>=deadline:return
        if os.name=='nt':
            available=wintypes.DWORD()
            if not peek(handle,None,0,None,ctypes.byref(available),None):return
            size=available.value
        else:
            size=4096 if select.select([fd],[],[],0)[0] else 0
        if not size:
            time.sleep(.01);continue
        chunk=os.read(fd,min(size,65537-len(pending)))
        if not chunk:return
        pending+=chunk


def suggestion_session(root, request_path, cancel_path, stream=None, send=emit, models=None, idle_seconds=300):
    """Local stdin/stdout session. One request at a time, one model in GPU memory."""
    import os
    from project import contained
    from pitch_suggest import suggest, SuggestionModels
    commands=suggestion_commands(stream or sys.stdin,idle_seconds)
    models=models or SuggestionModels()
    try:
        while True:
            started=time.monotonic();request_id=Path(request_path).name
            try:
                request=read_json(request_path)
                request_id=request.get('suggestion_id',request_id)
                if not isinstance(request_id,str) or len(request_id)>200:raise ValueError('Invalid suggestion request ID')
                def progress(**value):send(request_id=request_id,**value)
                status_path=root/'capture-status.json'
                if status_path.exists():
                    status=read_json(status_path)
                    if status.get('state')=='collecting' and time.time()-status.get('updated',0)<3:
                        raise ValueError('Stop pitch collection before processing this project')
                with project_lock(root):
                    result=suggest(root,request,Path(cancel_path).exists,progress,models.predict)
                elapsed=time.monotonic()-started
                result.update(elapsed_seconds=elapsed,session_pid=os.getpid(),model_loads=models.loads)
                progress(state='complete',result=result,message=result['message']+f' ({elapsed:.2f} s)')
            except Exception as exc:
                send(request_id=request_id,state='cancelled' if isinstance(exc,InterruptedError) else 'error',message=str(exc))
                return 2 if isinstance(exc,InterruptedError) else 1
            try:command=next(commands)
            except StopIteration:return 0
            if not isinstance(command,dict) or command.get('command')=='shutdown':return 0
            if command.get('command')!='suggest':return 1
            request_path=contained(root,command['request'])
            cancel_path=contained(root,command['cancel'])
    except (KeyError,ValueError,OSError) as exc:
        send(state='error',request_id='',message=f'Invalid suggestion command: {exc}')
        return 1
    finally:
        models.close()


def main():
    parser=argparse.ArgumentParser(); parser.add_argument('action', choices=['annotate','recover','recover_sam','ranges','suggest','export'])
    parser.add_argument('--project',required=True,type=Path); parser.add_argument('--request',required=True,type=Path)
    parser.add_argument('--cancel',required=True,type=Path);parser.add_argument('--keep-alive',action='store_true'); args=parser.parse_args()
    if args.keep_alive:
        if args.action!='suggest':parser.error('--keep-alive is only supported for frame suggestions')
        return suggestion_session(args.project,args.request,args.cancel)
    request=read_json(args.request); cancelled=args.cancel.exists
    try:
        status_path=args.project/'capture-status.json'
        if status_path.exists():
            status=read_json(status_path)
            if status.get('state')=='collecting' and time.time()-status.get('updated',0)<3:
                raise ValueError('Stop pitch collection before processing this project')
        with project_lock(args.project):
            if args.action=='annotate': result=annotate(args.project,request,cancelled)
            elif args.action=='recover': result=recover(args.project,request,cancelled)
            elif args.action=='recover_sam':
                from pitch_automation import recover_adaptive
                result=recover_adaptive(args.project,request,cancelled,emit,engine='sam3')
            elif args.action=='ranges':
                from pitch_automation import find_ranges
                result=find_ranges(args.project,request,cancelled,emit)
            elif args.action=='suggest':
                from pitch_suggest import suggest
                result=suggest(args.project,request,cancelled,emit)
            else: result=export_batch(args.project, request['destination'], cancelled, emit)
        emit(state='complete',result=result,message=result.get('message','Batch exported')); return 0
    except Exception as exc:
        emit(state='cancelled' if isinstance(exc,InterruptedError) else 'error',message=str(exc)); return 2 if isinstance(exc,InterruptedError) else 1


if __name__=='__main__': raise SystemExit(main())
