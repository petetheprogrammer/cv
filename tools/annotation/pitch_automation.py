"""Measured ball recovery and editable pitch ranges. Never interpolate labels."""
from collections import OrderedDict
import hashlib
import json
import math
from pathlib import Path
import time

from project import read_json
from pitch_data import atomic_json, pitches, image_path, range_gaps, center, size
from pitch_suggest import SuggestionModels, candidates_in_window, model_key, FLOOR


def confidence_steps(start, floor=FLOOR):
    start, floor = float(start), float(floor)
    if not FLOOR <= floor <= start <= .95:
        raise ValueError('Confidence must be 1–95%, with retry floor no higher than starting confidence')
    result = [start]
    while result[-1] > floor:
        result.append(round(max(floor, result[-1] - .05), 6))
    return result


def geometry_flags(box, expected, frame):
    if expected is None:
        return ['unbracketed_recovery']
    flags = []
    # Tiny boxes quantize by several pixels; blur need not make a perfect square.
    for a, b in ((box[2]-box[0], expected[2]-expected[0]),
                 (box[3]-box[1], expected[3]-expected[1])):
        if abs(a-b) > 3 and not .5 <= a/max(1., b) <= 2.:
            flags.append('size_jump'); break
    distance = math.dist(center(box), center(expected))
    if distance > max(6., size(expected)*1.5, math.hypot(frame['width'], frame['height'])*.004):
        flags.append('position_jump')
    return flags


def edge_expectation(frames, labels, index):
    """A short one-sided estimate when two trusted neighbors exist near an edge."""
    rows = labels['frames']; t = frames[index]['captured_ns']
    neighbors = [i for i in range(labels['first'], labels['last']+1) if i != index
        and len(rows[i]['boxes']) == 1 and not rows[i].get('flags') and rows[i].get('review') != 'skipped'
        and abs(frames[i]['captured_ns']-t) <= 100_000_000]
    neighbors.sort(key=lambda i: abs(frames[i]['captured_ns']-t))
    if len(neighbors)<2: return None
    a,b = sorted(neighbors[:2])
    span = frames[b]['captured_ns']-frames[a]['captured_ns']
    if span <= 0: return None
    fraction = (t-frames[a]['captured_ns'])/span
    if not -2 <= fraction <= 3: return None
    before, after = rows[a]['boxes'][0], rows[b]['boxes'][0]
    if not .5 <= size(after)/size(before) <= 2: return None
    expected = [x+(y-x)*fraction for x,y in zip(before,after)]
    return expected if expected[2]>expected[0] and expected[3]>expected[1] else None


def choose_recovery(candidates, expected, frame, flight, start, floor):
    """Lower the filter, not rerun GPU inference. Stop only on a unique fit."""
    steps = confidence_steps(start, floor)
    reasons = set()
    for threshold in steps:
        valid = candidates_in_window(candidates, frame, flight, threshold)
        fits = []
        for candidate in valid:
            flags = geometry_flags(candidate['box'], expected, frame)
            if 'size_jump' in flags or 'position_jump' in flags:
                reasons.update(flags)
            else:
                fits.append((candidate, flags))
        if len(fits) == 1:
            candidate, flags = fits[0]
            return candidate, threshold, flags
        if len(fits) > 1:
            reasons.add('ambiguous_box')
            # Lowering the threshold cannot remove this ambiguity.
            return None, threshold, ['ambiguous_box']
    return None, steps[-1], sorted(reasons)


class Predictions:
    """One model load per pass; durable low-floor detections also survive Stop."""
    def __init__(self, root, request, engine, emit, predictor=None):
        self.root, self.request, self.engine, self.emit = Path(root), request, engine, emit
        self.models = SuggestionModels() if predictor is None else None
        self.predictor = predictor or self.models.predict
        self.identity = model_key(request, engine)
        self.recent = OrderedDict()
        (self.root/'automation-cache').mkdir(exist_ok=True)

    def close(self):
        if self.models: self.models.close()

    def get(self, folder, pitch, frame):
        file = image_path(folder, frame)  # Validate even when reusing cached detections.
        key = hashlib.sha256(json.dumps(dict(algorithm=1, engine=self.engine,
            model=self.identity, image=frame['sha256'], width=frame['width'],
            height=frame['height'], flight=pitch['flight'], floor=FLOOR), sort_keys=True).encode()).hexdigest()
        path = self.root/'automation-cache'/f'{key}.json'
        if key in self.recent:
            self.recent.move_to_end(key)
            return self.recent[key]
        if path.exists():
            data = read_json(path)
            candidates = data['candidates']
        else:
            candidates, _ = self.predictor(file, frame, pitch['flight'], self.request, self.engine, self.emit)
            candidates = candidates_in_window(candidates, frame, pitch['flight'], FLOOR)
            atomic_json(path, dict(candidates=candidates, engine=self.engine, model=self.identity))
        self.recent[key] = candidates
        if len(self.recent)>512: self.recent.popitem(last=False)
        return candidates


def recover_adaptive(root, request, cancelled, emit, engine='model', predictor=None):
    start = float(request.get('recovery_confidence', .15) if engine == 'model' else request.get('threshold', .25))
    floor = min(start, float(request.get('recovery_floor', .01)))
    confidence_steps(start, floor)
    jobs = []
    for folder, pitch in pitches(root, cancelled):
        if request.get('pitch_id') and pitch['id'] != request['pitch_id']: continue
        if not (folder/'labels.json').exists(): continue
        labels = read_json(folder/'labels.json')
        if labels.get('review') != 'pending' or labels.get('prelabel'): continue
        gaps = list(range_gaps(pitch['frames'], labels))
        if gaps: jobs.append((folder, pitch, labels, gaps))
    total = sum(len(gaps) for _, _, _, gaps in jobs)
    if not total:
        return dict(message='No unreviewed missing boxes. Existing annotations and reviewed frames are kept.', checked=0, recovered=0, remaining=0)
    emit(state='recovering', done=0, total=total,
         message=f'{"Ball model" if engine == "model" else "SAM 3 fallback"}: checking {total} missing frames across {len(jobs)} pitches, {start:.0%} down to {floor:.0%}.')
    cache = Predictions(root, request, engine, emit, predictor)
    done = recovered = 0
    started = time.monotonic()
    try:
        for pitch_number, (folder, pitch, labels, gaps) in enumerate(jobs, 1):
            for i, expected in gaps:
                if cancelled(): raise InterruptedError('Recovery stopped; saved suggestions and detections are retained')
                frame = pitch['frames'][i]
                one_sided = expected is None
                if one_sided: expected = edge_expectation(pitch['frames'], labels, i)
                candidates = cache.get(folder, pitch, frame)
                if cancelled(): raise InterruptedError('Recovery stopped; saved suggestions and detections are retained')
                candidate, threshold, warnings = choose_recovery(candidates, expected, frame, pitch['flight'], start, floor)
                if candidate and one_sided and expected is not None: warnings.append('extrapolated_recovery')
                row = labels['frames'][i]
                attempt = dict(engine=engine, model=cache.identity, starting_confidence=start,
                    minimum_confidence=floor, used_confidence=threshold, checked=time.time(),
                    result='found' if candidate else 'missing_or_misaligned', reasons=warnings)
                row.setdefault('adaptive_attempts', {})[engine] = attempt
                flags = [f for f in row.get('flags', []) if f not in
                         ('missing_box','position_jump','size_jump','ambiguous_box','unbracketed_recovery')]
                if candidate:
                    flags += ['recovered_box_check', *warnings]
                    if candidate['score'] < start: flags.append('low_confidence_recovery')
                    row.update(boxes=[candidate['box']], score=candidate['score'],
                               source='current_model' if engine=='model' else 'sam3_recovery')
                    recovered += 1
                else:
                    flags += ['missing_box', *warnings]
                row['flags'] = list(dict.fromkeys(flags))
                atomic_json(folder/'labels.json', labels)
                done += 1
                emit(state='recovering', done=done, total=total,
                    pitch_number=pitch_number, pitch_total=len(jobs),
                    message=f'{"Ball model" if engine == "model" else "SAM 3 fallback"}: pitch {pitch_number}/{len(jobs)} | {done}/{total} frames | {recovered} suggestions to review | {done-recovered} unresolved',
                    remaining_seconds=(time.monotonic()-started)/done*(total-done))
    finally:
        cache.close()
    return dict(message=f'{"Ball model" if engine == "model" else "SAM 3 fallback"} complete across {len(jobs)} pitches: {recovered} suggestions to review; {total-recovered} still missing or inconsistent.',
                checked=total, recovered=recovered, remaining=total-recovered, pitches_checked=len(jobs))


def zone_return(frames, first, last):
    """First frame of a sustained return AFTER a sustained absence, in capture time."""
    absent_start = return_start = None
    absent = False
    previous = None
    for i in range(first, last+1):
        frame = frames[i]; t = frame['captured_ns']; score = frame.get('zone_score')
        if previous is not None and t-previous > 100_000_000:
            absent_start = return_start = None
            absent = False
        previous = t
        if not isinstance(score, (float,int)) or not math.isfinite(score):
            absent_start = return_start = None
            absent = False
            continue
        if score <= .38:
            return_start = None
            if absent_start is None: absent_start = t
            if t-absent_start >= 100_000_000: absent = True
        else:
            absent_start = None
            if not absent or score < .65:
                return_start = None; continue
            if return_start is None: return_start = i
            if t-frames[return_start]['captured_ns'] >= 150_000_000:
                return return_start
    return None


def audit_alignment(frames, labels):
    """Flag measured outliers without rewriting boxes or any human decisions."""
    rows = labels['frames']
    anchors = [i for i in range(labels['first'], labels['last']+1)
               if len(rows[i]['boxes']) == 1 and not rows[i].get('flags') and rows[i].get('review') != 'skipped']
    for before, index, after in zip(anchors, anchors[1:], anchors[2:]):
        row = rows[index]
        if row.get('review') != 'pending' or row.get('source') == 'manual': continue
        span = frames[after]['captured_ns']-frames[before]['captured_ns']
        if not 0 < span <= 100_000_000: continue
        fraction = (frames[index]['captured_ns']-frames[before]['captured_ns'])/span
        expected = [a+(b-a)*fraction for a,b in zip(rows[before]['boxes'][0],rows[after]['boxes'][0])]
        row['flags'] = list(dict.fromkeys([*row.get('flags',[]), *geometry_flags(row['boxes'][0],expected,frames[index])]))


def first_ball_run(samples):
    """Three nearby measured detections with motion; reject isolated/HUD boxes."""
    paths = []
    for index, frame, candidates in samples:
        next_paths = []
        for candidate in candidates[:16]:
            box = candidate['box']
            matches = []
            for path in paths:
                dt = (frame['captured_ns']-path[-1][1]['captured_ns'])/1e9
                previous = path[-1][2]['box']
                if (0 < dt <= .1 and .4 <= size(box)/size(previous) <= 2.5
                        and math.dist(center(box),center(previous)) <= max(12, size(previous)*3, dt*1000)):
                    matches.append(path)
            path = (min(matches,key=lambda p:math.dist(center(box),center(p[-1][2]['box']))) if matches else [])
            path = [*path[-5:], (index, frame, candidate)]
            if len(path)>=3 and math.dist(center(box),center(path[0][2]['box'])) >= max(3, size(path[0][2]['box'])*.6):
                return path[0][0]
            next_paths.append(path)
        paths = next_paths
    return None


def find_ranges(root, request, cancelled, emit, predictor=None):
    from pitch_worker import annotation_window
    confidence = float(request.get('recovery_confidence', .15))
    confidence_steps(confidence)
    preroll = int(request.get('range_preroll', 4))
    if not 0 <= preroll <= 12: raise ValueError('Start padding must be 0–12 frames')
    jobs = []
    for folder, pitch in pitches(root, cancelled):
        if request.get('pitch_id') and pitch['id'] != request['pitch_id']: continue
        labels = read_json(folder/'labels.json') if (folder/'labels.json').exists() else {}
        if labels.get('review') in ('approved','skipped'): continue
        if labels:
            annotation_window(pitch, labels)  # Validate sequence and retained boundaries.
            if not labels.get('prelabel'): continue  # Existing labeled work is never ranged again.
            if labels.get('range_start_set') and labels.get('range_end_set'): continue
        jobs.append((folder, pitch, labels))
    cache = None
    completed = partial = 0
    try:
        for number, (folder, pitch, labels) in enumerate(jobs, 1):
            if cancelled(): raise InterruptedError('Range finding stopped; completed ranges are saved')
            frames = pitch['frames']; first, last = pitch.get('retained_range', [0,len(frames)-1])
            end = labels.get('last') if labels.get('range_end_set') else zone_return(frames, first, last)
            start = labels.get('first') if labels.get('range_start_set') else None
            detection = None
            scan_end = end if end is not None else last
            if start is None:
                if cache is None: cache = Predictions(root, request, 'model', emit, predictor)
                def samples():
                    for i in range(first, scan_end+1):
                        if cancelled(): raise InterruptedError('Range finding stopped; completed ranges are saved')
                        frame = frames[i]
                        candidates = candidates_in_window(cache.get(folder,pitch,frame),frame,pitch['flight'],confidence)
                        if i==first or (i-first)%12==0:
                            emit(state='ranging', done=number-1, total=len(jobs),
                                 message=f'Finding range {number}/{len(jobs)}: frame {i+1}/{scan_end+1}')
                        yield i,frame,candidates
                detection = first_ball_run(samples())
                if detection is not None: start = max(first, detection-preroll)
            if cancelled(): raise InterruptedError('Range finding stopped; completed ranges are saved')
            if not labels:
                labels = dict(schema='apollo.pitch-labels/1',review='pending',prelabel=True,
                    first=first,last=last,frames=[dict(sequence=f['sequence'],boxes=[],flags=[],source='unlabeled',review='pending') for f in frames])
            valid = start is not None and end is not None and start <= end
            # Preserve independently set boundaries; conflicting guesses stay suggestions only.
            conflict = start is not None and end is not None and start > end
            if not conflict:
                if start is not None: labels.update(first=start,range_start_set=True,range_edited=True)
                if end is not None: labels.update(last=end,range_end_set=True,range_edited=True)
            labels['automatic_range'] = dict(version=1, start=start, end=end, first_detection=detection,
                preroll=preroll, confidence=confidence, checked=time.time(), complete=valid,
                reason='ready' if valid else 'conflicting_boundaries' if conflict else 'ball_not_found' if start is None else 'zone_return_not_found')
            atomic_json(folder/'labels.json', labels)
            completed += int(valid); partial += int(not valid)
            emit(state='ranging', done=number, total=len(jobs),
                 message=f'Ranges: {completed} ready, {partial} need a manual boundary. Existing ranges kept.')
    finally:
        if cache: cache.close()
    return dict(message=f'{completed} automatic ranges ready; {partial} need a manual boundary. Check ranges, then Label queued ranges. No frames deleted.',
                ranges_ready=completed, needs_manual=partial)
