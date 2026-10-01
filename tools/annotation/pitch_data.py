"""Pitch review records, temporal checks and reviewed-only YOLO exports."""
import hashlib
import json
import math
from pathlib import Path
import shutil
import uuid
import time
from project import atomic_json as _atomic_json, contained, checked_boxes, now, read_json


def atomic_json(path, value):
    for attempt in range(7):
        try:
            return _atomic_json(path,value)
        except PermissionError:
            if attempt == 6: raise
            time.sleep(.002 * 2**attempt)


def project(root):
    value = read_json(Path(root)/'pitch-project.json')
    if value.get('schema') != 'apollo.pitch-project/1':
        raise ValueError('Choose an Apollo Pitch batches project')
    return value


def pitches(root, cancelled=lambda: False):
    project(root)
    result = []
    groups = {}
    for path in sorted((Path(root)/'pitches').glob('*/pitch.json')):
        value = read_json(path)
        if value.get('schema') != 'apollo.pitch/1' or value.get('id') != path.parent.name:
            raise ValueError('Invalid pitch metadata')
        if value.get('split') not in ('train', 'valid', 'test'):
            raise ValueError('Invalid pitch split')
        group = value['session'].casefold()
        if group in groups and groups[group] != value['split']:
            raise ValueError('A recording session crosses training and validation splits')
        groups[group] = value['split']
        if value['state'] == 'recording':
            # Interrupted collection: recover only complete committed journal lines.
            frames = []
            journal = path.parent/'frames.jsonl'
            if journal.exists():
                for line in journal.read_bytes().splitlines(keepends=True):
                    if not line.endswith(b'\n'): break
                    frames.append(json.loads(line))
            value.update(frames=frames, state='interrupted', end_reason='interrupted_capture')
            atomic_json(path, value)
        if value.get('trim',{}).get('state') == 'pending':
            finish_discard(path.parent,value,cancelled)
        previous = 0
        for frame in value['frames']:
            contained(path.parent, frame['image'])
            if frame['captured_ns'] <= previous:
                raise ValueError('Pitch timestamps must increase')
            previous = frame['captured_ns']
        if value['frames']:
            result.append((path.parent, value))
    return result


def image_path(folder, frame):
    if frame.get('discarded'): raise ValueError('This frame was discarded outside the selected pitch range')
    path = contained(folder, frame['image'])
    if hashlib.sha256(path.read_bytes()).hexdigest() != frame['sha256']:
        raise ValueError('Recorded frame changed since capture')
    return path


def trim_image_path(folder, relative):
    """Deletion is restricted to recorded images inside this pitch's frames directory."""
    path=contained(folder,relative)
    frames=contained(folder,'frames')
    if not path.is_relative_to(frames) or path.suffix.lower() not in ('.jpg','.jpeg','.png'):
        raise ValueError('Discard target is not a recorded frame inside this pitch')
    return path


def finish_discard(folder, pitch, cancelled=lambda: False):
    plan=pitch['trim'];first,last=pitch['retained_range']
    labels=read_json(Path(folder)/'labels.json')
    validate_trim_labels(pitch,labels)
    if labels['signature']!=plan['label_signature'] or not first <= labels['first'] <= labels['last'] <= last:
        raise ValueError('Saved labels changed during trimming; outside frames were kept')
    for frame in pitch['frames'][first:last+1]:image_path(folder,frame)
    protected={trim_image_path(folder,f['image']) for f in pitch['frames'][first:last+1]}
    outside={(f['image'],f['sha256']) for i,f in enumerate(pitch['frames']) if not first<=i<=last}
    # Validate the whole remaining deletion plan before deleting any image.
    paths=[]
    for entry in plan['files']:
        if (entry['image'],entry['sha256']) not in outside:raise ValueError('Discard plan contains an unrecorded image')
        path=trim_image_path(folder,entry['image'])
        if path in protected: raise ValueError('Discard plan overlaps selected frames')
        if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest()!=entry['sha256']:
            raise ValueError('An outside frame changed; it was not deleted')
        paths.append(path)
    for path in paths:
        if cancelled(): raise InterruptedError('Labeling saved. Outside-frame cleanup will finish on the next processing run.')
        # Re-resolve before each unlink, in case a directory changed during work.
        checked=trim_image_path(folder,str(path.relative_to(Path(folder).resolve())))
        for attempt in range(7):
            try: checked.unlink(missing_ok=True);break
            except PermissionError:
                if attempt==6:raise
                time.sleep(.002*2**attempt)
    pitch['trim']=dict(state='complete',discarded_frames=sum(bool(f.get('discarded')) for f in pitch['frames']),
        removed_bytes=plan['removed_bytes'],completed=now())
    atomic_json(Path(folder)/'pitch.json',pitch)
    return pitch['trim']


def validate_trim_labels(pitch,labels):
    frames=pitch['frames'];rows=labels.get('frames',[])
    if (labels.get('schema')!='apollo.pitch-labels/1' or labels.get('prelabel') or not labels.get('signature')
            or len(rows)!=len(frames) or any(row.get('sequence')!=frame['sequence'] for row,frame in zip(rows,frames))):
        raise ValueError('Label the selected range successfully before discarding frames')
    first,last=labels['first'],labels['last'];covered=labels.get('sam_range',[-1,-1])
    if not 0<=first<=last<len(frames) or not covered[0]<=first<=last<=covered[1]:
        raise ValueError('Labels do not cover the selected range')


def discard_outside(folder, pitch, labels, cancelled=lambda: False):
    """Commit a durable, bounded deletion plan only after complete labels exist."""
    validate_trim_labels(pitch,labels)
    if read_json(Path(folder)/'labels.json')!=labels:raise ValueError('Complete labels must be saved before discarding frames')
    first,last=labels['first'],labels['last'];frames=pitch['frames']
    if not 0 <= first <= last < len(frames): raise ValueError('Invalid selected range')
    retained=pitch.get('retained_range',[0,len(frames)-1])
    if not retained[0] <= first <= last <= retained[1]:raise ValueError('The selection includes previously discarded frames')
    protected={trim_image_path(folder,f['image']) for f in frames[first:last+1]}
    files={};removed=pitch.get('trim',{}).get('removed_bytes',0)
    for i,frame in enumerate(frames):
        if first <= i <= last: continue
        path=trim_image_path(folder,frame['image'])
        if path in protected or path in files or not path.exists():continue
        if cancelled():raise InterruptedError('Labeling saved; outside frames have not been discarded')
        if hashlib.sha256(path.read_bytes()).hexdigest()!=frame['sha256']:
            raise ValueError('An outside frame changed; it was not deleted')
        files[path]=dict(image=frame['image'],sha256=frame['sha256']);removed+=path.stat().st_size
    value=dict(pitch,frames=[dict(frame,discarded=True) if not first<=i<=last else frame for i,frame in enumerate(frames)],
        retained_range=[first,last],trim=dict(state='pending',files=list(files.values()),removed_bytes=removed,label_signature=labels['signature']))
    atomic_json(Path(folder)/'pitch.json',value)
    result=finish_discard(folder,value,cancelled)
    pitch.update(value)
    return result


def center(box): return ((box[0]+box[2])/2, (box[1]+box[3])/2)
def size(box): return max(2., (box[2]-box[0]+box[3]-box[1])/2)


def select_track(frames, proposals):
    """Select one plausible measurement; warnings remain human review items."""
    chosen, last = [], None
    for i, (frame, proposal) in enumerate(zip(frames, proposals)):
        boxes, scores = proposal['candidates'], proposal['scores']
        flags = []
        selection = None
        if boxes:
            if last is not None:
                previous = chosen[last]['boxes'][0]
                selection = min(range(len(boxes)), key=lambda n: math.dist(center(boxes[n]), center(previous)))
                dt = (frame['captured_ns']-frames[last]['captured_ns'])/1e9
                distance = math.dist(center(boxes[selection]), center(previous))
                if distance > max(25, size(previous)*5, dt*1800): flags.append('position_jump')
                if not .25 <= size(boxes[selection])/size(previous) <= 4: flags.append('size_jump')
                if len(boxes) > 1:
                    ranked = sorted(math.dist(center(b), center(previous)) for b in boxes)
                    if ranked[1]-ranked[0] < max(4, size(previous)): flags.append('ambiguous_box')
            else:
                selection = max(range(len(scores)), key=scores.__getitem__)
            box = boxes[selection]
            if (box[2]-box[0])*(box[3]-box[1]) > frame['width']*frame['height']*.015:
                flags.append('large_box')
            last = i
        chosen.append(dict(sequence=frame['sequence'], boxes=[] if selection is None else [boxes[selection]],
            score=None if selection is None else scores[selection], source='sam3', flags=flags, review='pending'))
    occupied = [i for i, item in enumerate(chosen) if item['boxes']]
    if occupied:
        first, end = occupied[0], occupied[-1]
        for i in range(first, end+1):
            if not chosen[i]['boxes']: chosen[i]['flags'].append('missing_box')
            if i and frames[i]['captured_ns']-frames[i-1]['captured_ns'] > 60_000_000:
                chosen[i]['flags'].append('capture_gap')
        # A motionless HUD icon may create a perfectly continuous false streak.
        anchor = first
        for i in occupied[1:]:
            if math.dist(center(chosen[i]['boxes'][0]), center(chosen[anchor]['boxes'][0])) > 3:
                anchor = i
            elif frames[i]['captured_ns']-frames[anchor]['captured_ns'] > 180_000_000:
                if 'stationary_track' not in chosen[anchor]['flags']: chosen[anchor]['flags'].append('stationary_track')
    else:
        first, end = 0, len(chosen)-1
        for item in chosen: item['flags'].append('missing_box')
    return dict(schema='apollo.pitch-labels/1', review='pending', first=first, last=end, frames=chosen)


def gap_candidates(frames, labels, streak=3, gap_ms=40):
    if not 2 <= streak <= 30 or not 15 <= gap_ms <= 150:
        raise ValueError('Gap recovery settings are outside their supported range')
    rows = labels['frames']; result = []
    i = 0
    while i < len(rows):
        if rows[i]['boxes']: i += 1; continue
        start = i
        while i < len(rows) and not rows[i]['boxes']: i += 1
        if start < streak or i+streak > len(rows): continue
        neighbors = rows[start-streak:start]+rows[i:i+streak]
        if any(not row['boxes'] or row['flags'] or row.get('review') == 'skipped' for row in neighbors): continue
        if frames[i]['captured_ns']-frames[start-1]['captured_ns'] > gap_ms*1e6: continue
        before, after = rows[start-1]['boxes'][0], rows[i]['boxes'][0]
        if math.dist(center(before), center(after)) > max(40, size(before)*8): continue
        for n in range(start, i):
            if rows[n]['review'] != 'pending': continue
            fraction = (frames[n]['captured_ns']-frames[start-1]['captured_ns'])/(frames[i]['captured_ns']-frames[start-1]['captured_ns'])
            expected = [a+(b-a)*fraction for a, b in zip(before, after)]
            result.append((n, expected))
    return result


def accept_recovery(candidates, expected, width, height):
    valid = []
    for detection in candidates:
        box = list(detection.box)
        if (math.dist(center(box), center(expected)) <= max(12, size(expected)*4, math.hypot(width, height)*.008)
                and .25 <= size(box)/size(expected) <= 4):
            valid.append(detection)
    if len(valid) != 1: return None
    return valid[0]


def range_gaps(frames, labels):
    """All unreviewed empty frames inside the user's pitch boundaries.

    Short, bracketed gaps get a location hint, never an invented annotation.
    Long gaps and range edges still receive real detector inference.
    """
    rows = labels['frames']; first, last = labels['first'], labels['last']
    if len(rows) != len(frames) or not 0 <= first <= last < len(frames):
        raise ValueError('Pitch review no longer matches its recording')
    for frame, row in zip(frames, rows):
        if frame['sequence'] != row.get('sequence'):
            raise ValueError('Review frame sequence does not match its recording')
    anchors = [i for i in range(first, last+1) if len(rows[i]['boxes']) == 1
               and not rows[i].get('flags') and rows[i].get('review') != 'skipped']
    before, cursor = None, 0
    for i in range(first, last+1):
        while cursor < len(anchors) and anchors[cursor] < i:
            before = anchors[cursor]; cursor += 1
        row = rows[i]
        if row['boxes'] or row.get('review') != 'pending' or row.get('source') == 'manual': continue
        after = anchors[cursor] if cursor < len(anchors) else None
        expected = None
        if before is not None and after is not None:
            span = frames[after]['captured_ns'] - frames[before]['captured_ns']
            if 0 < span <= 250_000_000:
                fraction = (frames[i]['captured_ns']-frames[before]['captured_ns'])/span
                expected = [a+(b-a)*fraction for a,b in zip(rows[before]['boxes'][0],rows[after]['boxes'][0])]
        yield i, expected


def recovery_detection(candidates, expected, frame, flight, confidence):
    """Require a unique measured ball inside the recorded flight window."""
    width, height = frame['width'], frame['height']
    valid = []
    for detection in candidates:
        box = list(detection.box)
        if len(box) != 4 or not all(math.isfinite(v) for v in box): continue
        x1,y1,x2,y2 = box
        if (not math.isfinite(detection.confidence) or detection.confidence < confidence
                or getattr(detection,'label',0) != 0 or not 0 <= x1 < x2 <= width
                or not 0 <= y1 < y2 <= height or (x2-x1)*(y2-y1) > width*height*.015): continue
        x,y = center(box)
        if not flight[0]*width <= x <= flight[2]*width or not flight[1]*height <= y <= flight[3]*height: continue
        valid.append(detection)
    if expected is not None: return accept_recovery(valid, expected, width, height)
    return valid[0] if len(valid) == 1 else None


def compatible_duplicate_labels(left, right):
    """Tolerate small hand-drawn box differences on identical decoded pixels only.

    Keep an original reviewed box, never average boxes or infer a missing label.
    Automatic-label disagreements and positive/negative conflicts need review.
    """
    if left['boxes'] == right['boxes']: return True
    if (left.get('source') != 'manual' or right.get('source') != 'manual'
            or len(left['boxes']) != 1 or len(right['boxes']) != 1): return False
    a, b = left['boxes'][0], right['boxes'][0]
    if max(abs(x-y) for x,y in zip(a,b)) > 4: return False
    intersection = max(0, min(a[2],b[2])-max(a[0],b[0])) * max(0, min(a[3],b[3])-max(a[1],b[1]))
    union = (a[2]-a[0])*(a[3]-a[1]) + (b[2]-b[0])*(b[3]-b[1]) - intersection
    return union > 0 and intersection / union >= .5


def export_batch(root, destination, cancelled=lambda: False, emit=lambda **_: None):
    import cv2
    from pitch_history import submitted_pitches
    destination = Path(destination).resolve()
    if destination.exists(): raise ValueError('Choose a new export folder')
    records, seen, sessions, selected_pitches = [], {}, {}, []
    submitted = submitted_pitches(root)
    for folder, pitch in pitches(root):
        if pitch['id'] in submitted: continue
        path = folder/'labels.json'
        if not path.exists(): continue
        labels_bytes = path.read_bytes();labels = json.loads(labels_bytes)
        pitch_bytes = (folder/'pitch.json').read_bytes()
        if json.loads(pitch_bytes) != pitch: raise ValueError('Pitch metadata changed during export')
        if labels['review'] != 'approved': continue
        if (labels.get('schema') != 'apollo.pitch-labels/1' or len(labels['frames']) != len(pitch['frames'])
                or not 0 <= labels['first'] <= labels['last'] < len(pitch['frames'])):
            raise ValueError('Pitch review no longer matches its recording')
        sessions[pitch['session']] = pitch['split']
        if any(row.get('review')!='skipped' for row in labels['frames'][labels['first']:labels['last']+1]):
            selected_pitches.append(dict(id=pitch['id'], first=labels['first'], last=labels['last'],
                labels_sha256=hashlib.sha256(labels_bytes).hexdigest(),
                pitch_sha256=hashlib.sha256(pitch_bytes).hexdigest()))
        for index, (frame, label) in enumerate(zip(pitch['frames'], labels['frames'])):
            if label.get('sequence') != frame['sequence']:
                raise ValueError('Review frame sequence does not match its recording')
            if cancelled(): raise InterruptedError('Export stopped')
            if not labels['first'] <= index <= labels['last'] or label['review'] == 'skipped': continue
            if label.get('flags') or label['review'] != 'approved' or len(label['boxes']) > 1:
                raise ValueError('An approved pitch still has unresolved frames')
            image = image_path(folder, frame)
            pixels = cv2.imread(str(image))
            if pixels is None: raise ValueError('Cannot decode recorded image')
            if pixels.shape[:2] != (frame['height'], frame['width']):
                raise ValueError('Recorded frame dimensions changed')
            boxes = checked_boxes(label['boxes'], frame['width'], frame['height'])
            digest = hashlib.sha256(str(pixels.shape).encode()+pixels.tobytes()).hexdigest()
            label = dict(label, boxes=boxes)
            record = (image, frame, label, pitch, digest, index+1)
            if digest in seen:
                # Check every review in this group, so small changes cannot chain
                # together into a large unreviewed displacement.
                for previous in seen[digest]:
                    location = f"pitch {previous[3]['id']} frame {previous[5]} and pitch {pitch['id']} frame {index+1}"
                    if previous[3]['split'] != pitch['split']:
                        raise ValueError(f'Duplicate image crosses splits: {location}. Keep identical images in one split.')
                    if not compatible_duplicate_labels(previous[2], label):
                        raise ValueError(f'Duplicate image has conflicting labels: {location}. Match the boxes or exclude one frame before training.')
                seen[digest].append(record)
                continue
            seen[digest] = [record]
            records.append(record)
    if not records: raise ValueError('No new approved pitches to train. Previously submitted batches are kept in history.')
    staging = destination.with_name(destination.name+'.partial-'+uuid.uuid4().hex[:8])
    for split in ('train', 'valid', 'test'):
        (staging/split/'images').mkdir(parents=True)
        (staging/split/'labels').mkdir()
    counts = dict(train=0, valid=0, test=0); receipt = []
    duplicate_count = sum(len(group)-1 for group in seen.values())
    adjusted_duplicates = 0
    for i, (image, frame, label, pitch, digest, number) in enumerate(records):
        if cancelled(): raise InterruptedError('Export stopped; partial export is retained')
        split = pitch['split']; stem = pitch['id']+'-'+str(frame['sequence'])
        shutil.copyfile(image, staging/split/'images'/(stem+'.jpg'))
        width, height = frame['width'], frame['height']
        lines = [f'0 {(x1+x2)/2/width:.8f} {(y1+y2)/2/height:.8f} {(x2-x1)/width:.8f} {(y2-y1)/height:.8f}' for x1,y1,x2,y2 in label['boxes']]
        (staging/split/'labels'/(stem+'.txt')).write_text('\n'.join(lines)+ ('\n' if lines else ''))
        duplicates = []
        for _, other_frame, other_label, other_pitch, _, other_number in seen[digest][1:]:
            reason = 'identical_label' if label['boxes'] == other_label['boxes'] else 'manual_box_jitter'
            adjusted_duplicates += reason == 'manual_box_jitter'
            duplicates.append(dict(pitch=other_pitch['id'], session=other_pitch['session'], frame_number=other_number,
                frame=other_frame, annotation=other_label, reason=reason))
        receipt.append(dict(pitch=pitch['id'], session=pitch['session'], split=split, frame_number=number,
            frame=frame, annotation=label, pixels_sha256=digest, duplicates=duplicates))
        counts[split] += 1
        if i % 50 == 0: emit(state='exporting', done=i+1, total=len(records), message='Exporting approved pitch frames')
    config = dict(path=str(destination), train='train/images', names=['ball'], nc=1,
                  apollo_sources=[dict(type='reviewed_pitch_batches', project=str(Path(root).resolve()), sessions=sessions, classes=['ball'], preprocessing='letterbox')])
    if counts['valid']: config['val'] = 'valid/images'
    if counts['test']: config['test'] = 'test/images'
    # JSON is valid YAML; keep the capture/test runtime free of an extra parser dependency.
    (staging/'data.yaml').write_text(json.dumps(config, indent=2), encoding='utf-8')
    summary = dict(reviewed_frames=len(records)+duplicate_count, unique_frames=len(records),
        duplicate_frames=duplicate_count, compatible_box_duplicates=adjusted_duplicates)
    atomic_json(staging/'pitch-export.json', dict(schema='apollo.pitch-export/1', created=now(), counts=counts,
        project=str(Path(root).resolve()), pitches=selected_pitches,
        duplicate_summary=summary, duplicate_policy='Keep the first reviewed frame in stable pitch/frame order; manual boxes must have IoU >= 0.5 and every edge within 4 pixels across the entire identical-image group.', frames=receipt))
    staging.rename(destination)
    return dict(data=str(destination/'data.yaml'), counts=counts, duplicate_summary=summary)
