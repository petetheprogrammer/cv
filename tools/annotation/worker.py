"""JSON event worker for Dataset Studio. Local files and local GPU only."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import sys
import time
import uuid
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from project import (SPLITS, ImportIndex, atomic_json, assign_split, checked_boxes, contained, create,
                     export, load, now, project_lock, read_json, review)

os.environ.setdefault('HF_HUB_DISABLE_TELEMETRY', '1')
os.environ.setdefault('HF_HUB_DISABLE_PROGRESS_BARS', '1')


def emit(**value):
    print(json.dumps(value, allow_nan=False), flush=True)


def import_videos(root, request, cancelled):
    import cv2
    root = Path(root)
    data = load(root)
    interval = float(request.get('interval', 2))
    every_frame = request.get('every_frame', False)
    if not isinstance(every_frame, bool):
        raise ValueError('Every frame must be enabled or disabled')
    sampling = 'every_frame' if every_frame else 'interval'
    match, split = request.get('match', '').strip(), request.get('split', 'train')
    paths = request.get('videos', [])
    if not math.isfinite(interval) or not .01 <= interval <= 60 or not match or len(match) > 128 or split not in SPLITS:
        raise ValueError('Choose a match name, split and sampling interval between 0.01 and 60 seconds')
    if not isinstance(paths, list) or not 1 <= len(paths) <= 100:
        raise ValueError('Choose between 1 and 100 local videos')
    for v in data['videos']:
        if v['match'].casefold() == match.casefold() and v['split'] != split:
            raise ValueError('This match already uses a different split. Assign the entire match together.')
    # Fold in saved records after an interrupted import before deciding which
    # source frames remain. Normal imports leave this journal empty.
    recovery = ImportIndex(root, data)
    recovery.close()
    for video_index, source in enumerate(paths, 1):
        if cancelled():
            raise InterruptedError('Import cancelled; saved frames can be resumed by importing the same video')
        source = Path(source).resolve(strict=True)
        if source.suffix.lower() not in ('.mp4', '.mkv', '.mov', '.avi', '.webm', '.m4v'):
            raise ValueError('Unsupported video extension')
        def progress(phase, message, **values):
            emit(state='importing', phase=phase, message=message, video_index=video_index,
                 video_count=len(paths), filename=source.name, **values)

        file_size = source.stat().st_size
        bytes_read = 0
        last_report = time.monotonic()
        progress('checking', f'Checking video {video_index} of {len(paths)}: {source.name}',
                 done=0, total=1000, bytes_read=0, bytes_total=file_size)
        digest = hashlib.sha256()
        with source.open('rb') as stream:
            while chunk := stream.read(8 * 1024**2):
                if cancelled():
                    raise InterruptedError('Import cancelled')
                digest.update(chunk)
                bytes_read += len(chunk)
                stamp = time.monotonic()
                if stamp - last_report >= .25 or bytes_read >= file_size:
                    progress('checking', f'Checking video {video_index} of {len(paths)}: {source.name}',
                             done=round(1000 * bytes_read / max(1, file_size)), total=1000,
                             bytes_read=bytes_read, bytes_total=file_size)
                    last_report = stamp
        digest = digest.hexdigest()
        video = next((v for v in data['videos'] if v['sha256'] == digest), None)
        if video and (video['match'].casefold() != match.casefold() or video['split'] != split
                      or video.get('sampling', 'interval') != sampling
                      or (not every_frame and video['interval'] != interval)):
            raise ValueError('This video is already imported with different match or sampling settings')
        progress('opening', f'Reading video details: {source.name}')
        cap = cv2.VideoCapture(str(source))
        index_writer = None
        encoder = None
        pending = deque()
        commit_failed = False
        try:
            fps, count = cap.get(cv2.CAP_PROP_FPS), cap.get(cv2.CAP_PROP_FRAME_COUNT)
            if not cap.isOpened() or not math.isfinite(fps) or fps <= 0 or not math.isfinite(count) or count < 1:
                raise ValueError(f'Cannot decode video or read its frame rate: {source.name}')
            count = int(count)
            # Never invent duplicate frames when an interval is shorter than the
            # source frame period. Every-frame mode uses exact source indices.
            step = 1. if every_frame else max(1., fps * interval)
            sample_count = math.ceil(count / step)
            if round((sample_count - 1) * step) >= count:
                sample_count -= 1
            if sample_count > 200000:
                raise ValueError('This import exceeds 200,000 sampled frames. Increase the sample interval or split the recording.')
            if not video:
                video = dict(id=digest[:20], path=str(source), sha256=digest, match=match, split=split,
                             fps=fps, frame_count=count, interval=1/fps if every_frame else interval,
                             sampling=sampling, imported=now(), complete=False)
                data['videos'].append(video)
                atomic_json(root / 'project.json', data)
            if video.get('complete'):
                progress('skipped', f'Video {video_index} of {len(paths)} was already imported: {source.name}',
                         done=sample_count, total=sample_count)
                continue
            existing = {f['source_frame'] for f in data['frames'] if f['video_id'] == video['id']}
            index_writer = ImportIndex(root, data)
            scheduled = set(existing)
            encoder_count = min(4, max(1, (os.cpu_count() or 2) // 2))
            encoder = ThreadPoolExecutor(max_workers=encoder_count, thread_name_prefix='frame-jpeg')
            started = last_report = time.monotonic()
            recent = deque([(started, 0)], maxlen=24)
            written = 0

            def frame_progress(force=False):
                nonlocal last_report
                stamp = time.monotonic()
                if not force and stamp - last_report < .25:
                    return
                done = min(sample_count, len(existing))
                elapsed = stamp - started
                rate = None
                if written >= 3 and elapsed >= .5 and stamp > recent[0][0]:
                    rate = (written - recent[0][1]) / (stamp - recent[0][0])
                remaining = (sample_count - done) / rate if rate and rate > 0 else None
                if done == sample_count:
                    remaining = 0.
                progress('frames', f'Loading frames — video {video_index} of {len(paths)}: {source.name}',
                         done=done, total=sample_count, elapsed_seconds=elapsed,
                         remaining_seconds=remaining, frames_per_second=rate)
                if stamp > last_report:
                    recent.append((stamp, written))
                last_report = stamp

            frame_progress(force=True)

            def save_encoded(actual, width, height, encoded_result):
                nonlocal written
                ok, encoded = encoded_result
                if not ok:
                    raise ValueError('Frame encoding failed')
                frame_id = f'{video["id"]}_{actual:09d}'
                frame = dict(id=frame_id, video_id=video['id'], source_frame=actual, time_seconds=actual/fps,
                             width=width, height=height, image=f'frames/{frame_id}.jpg',
                             image_sha256=hashlib.sha256(encoded).hexdigest(), annotation=f'annotations/{frame_id}.json')
                image_path = contained(root, frame['image'])
                annotation_path = contained(root, frame['annotation'])
                # A crash can leave completed files just before journal append.
                # Reuse matching files and preserve any review made afterwards.
                if image_path.exists():
                    if hashlib.sha256(image_path.read_bytes()).hexdigest() != frame['image_sha256']:
                        raise ValueError('Previously saved frame differs from the source; existing files were kept')
                else:
                    temporary = image_path.with_suffix('.jpg.part')
                    temporary.write_bytes(encoded.tobytes())
                    os.replace(temporary, image_path)
                if not annotation_path.exists():
                    atomic_json(annotation_path, dict(review='pending', boxes=[], edited=False))
                index_writer.append(frame)
                existing.add(actual)
                written += 1
                frame_progress()

            def save_next():
                nonlocal commit_failed
                actual, width, height, future = pending.popleft()
                try:
                    save_encoded(actual, width, height, future.result())
                except BaseException:
                    commit_failed = True
                    raise

            next_frame = 0
            for index in range(sample_count):
                if cancelled():
                    raise InterruptedError('Import cancelled; reimport the same video to resume')
                desired = round(index * step)
                if desired >= count or desired in existing:
                    continue
                # Dense sampling decodes forward instead of repeatedly seeking
                # to keyframes. Sparse sampling and resume gaps still seek.
                gap = desired - next_frame
                if 0 <= gap <= 8:
                    for _ in range(gap):
                        if cancelled():
                            raise InterruptedError('Import cancelled; reimport the same video to resume')
                        if not cap.grab():
                            raise ValueError(f'Video decode failed near frame {desired}; already saved frames are retained')
                else:
                    cap.set(cv2.CAP_PROP_POS_FRAMES, desired)
                ok, image = cap.read()
                if not ok:
                    raise ValueError(f'Video decode failed near frame {desired}; already saved frames are retained')
                actual = round(cap.get(cv2.CAP_PROP_POS_FRAMES)) - 1
                next_frame = actual + 1
                if actual < 0 or abs(actual-desired) > max(2, fps):
                    raise ValueError('Video seeking is unreliable; transcode this recording to MP4 and retry')
                if actual in scheduled:
                    continue
                scheduled.add(actual)
                pending.append((actual, image.shape[1], image.shape[0], encoder.submit(cv2.imencode, '.jpg', image, [cv2.IMWRITE_JPEG_QUALITY, 95])))
                # Bound both memory and queued work. Encoding can use several
                # cores; index and file commits stay in source-frame order.
                if len(pending) >= encoder_count * 2:
                    save_next()
            while pending:
                if cancelled():
                    raise InterruptedError('Import cancelled; reimport the same video to resume')
                save_next()
            video['complete'] = True
            index_writer.checkpoint()
            atomic_json(root / 'project.json', data)
            frame_progress(force=True)
        finally:
            cap.release()
            already_failing = sys.exc_info()[0] is not None
            pending_error = None
            if encoder is not None:
                encoder.shutdown(wait=True, cancel_futures=True)
                # Preserve completed encodes when stopping. Never leave an
                # unbounded queue to run after the user cancels an import.
                while pending and not commit_failed:
                    actual, width, height, future = pending.popleft()
                    if future.cancelled():
                        break
                    try:
                        save_encoded(actual, width, height, future.result())
                    except Exception as exc:
                        pending_error = exc
                        break
                pending.clear()
            if index_writer is not None:
                index_writer.close()
            if pending_error is not None and not already_failing:
                raise pending_error
    return dict(frames=len(data['frames']), videos=len(data['videos']))


def downtime_options(value=None):
    value = {} if value is None else value
    if not isinstance(value, dict):
        raise ValueError('Downtime settings must be an object')
    enabled = value.get('enabled', False)
    if not isinstance(enabled, bool):
        raise ValueError('Skip downtime must be true or false')
    result = dict(enabled=enabled)
    for key, default in [('detected_frames', 30), ('empty_frames', 10), ('skip_frames', 300)]:
        count = value.get(key, default)
        if isinstance(count, bool) or not isinstance(count, int) or not 1 <= count <= 10000:
            raise ValueError(f'Downtime {key} must be a whole number from 1 to 10000')
        result[key] = count
    return result


class DowntimePattern:
    """Counts consecutive imported frames, never boxes or elapsed seconds."""
    def __init__(self, options):
        self.options = options
        self.reset()

    def reset(self):
        self.detected = self.empty = 0
        self.armed = False
        self.previous = None

    def observe(self, position, video_id, has_boxes):
        if self.previous != (position - 1, video_id):
            self.reset()
        self.previous = (position, video_id)
        if has_boxes:
            self.detected += 1
            self.empty = 0
            self.armed |= self.detected >= self.options['detected_frames']
        else:
            self.detected = 0
            self.empty += 1
        if self.armed and self.empty >= self.options['empty_frames']:
            self.reset()
            return True
        return False


def annotation_candidates(root, data, signature, include_skipped=False, cancelled=lambda: False, progress=lambda **_: None, downtime=None):
    downtime = downtime_options(downtime)
    pending = []
    for index, frame in enumerate(data['frames']):
        if index % 128 == 0:
            if cancelled():
                raise InterruptedError('SAM 3 cancelled while checking existing labels')
            progress(state='loading', message=f'Checking existing labels: {index}/{len(data["frames"])} frames',
                     done=index, total=len(data['frames']))
        item = read_json(contained(root, frame['annotation']))
        untouched = item.get('review') == 'pending' and not item.get('edited') and item.get('signature') != signature
        retry_skipped = include_skipped and item.get('review') == 'skipped'
        automatic = item.get('auto_skip', {})
        retry_automatic = (item.get('review') == 'skipped' and not item.get('edited') and
                           automatic.get('reason') == 'pitch_downtime' and
                           (not downtime['enabled'] or automatic.get('signature') != signature or automatic.get('options') != downtime))
        if untouched or retry_skipped or retry_automatic:
            pending.append(frame)
    return pending


def speed_value(value):
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not math.isfinite(value) or not 0 <= value <= 100:
        raise ValueError('Annotation speed must be between 0 and 100')
    return float(value)


def pace_frame(started, speed, cancelled, read_speed=None):
    """100 adds no pause; 50 retains the old 750 ms minimum frame interval.

    Re-read the small, atomically replaced request during a pause so moving the
    slider right takes effect without stopping/reloading the model.
    """
    while True:
        if read_speed is not None:
            speed = speed_value(read_speed())
        remaining = 1.5 * (1 - speed_value(speed) / 100) - (time.monotonic() - started)
        if remaining <= 0 or cancelled():
            return speed
        time.sleep(min(.05, remaining))


DEFAULT_IGNORE_REGION = (2 / 3, 0., 1., 1 / 3)


def checked_ignore_region(region=None, *, name='Ignore area'):
    """Normalized [left, top, right, bottom], independent of frame resolution."""
    if region is None:
        return DEFAULT_IGNORE_REGION
    if not isinstance(region, (list, tuple)) or len(region) != 4:
        raise ValueError(f'{name} requires left, top, right and bottom coordinates')
    if any(isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) for v in region):
        raise ValueError(f'{name} coordinates must be finite numbers')
    left, top, right, bottom = region
    if not 0 <= left < right <= 1 or not 0 <= top < bottom <= 1:
        raise ValueError(f'{name} must be nonempty and within the image')
    if all(abs(a-b) < 1e-12 for a, b in zip(region, DEFAULT_IGNORE_REGION)):
        return DEFAULT_IGNORE_REGION
    result = tuple(round(float(v), 12) for v in region)
    if result[0] >= result[2] or result[1] >= result[3]:
        raise ValueError(f'{name} is too small')
    return result


def ignored_rectangle(width, height, region=None):
    left, top, right, bottom = checked_ignore_region(region)
    # Half-open pixel bounds; epsilon prevents round-trip noise at whole pixels.
    # AnnotationCanvas uses the same rounding for its source-pixel overlay.
    return (max(0, math.floor(left * width + 1e-7)), max(0, math.floor(top * height + 1e-7)),
            min(width, math.ceil(right * width - 1e-7)), min(height, math.ceil(bottom * height - 1e-7)))


def mask_ignored_area(image, enabled, region=None):
    if not enabled:
        return image
    result = image.copy()
    result.paste((0, 0, 0), ignored_rectangle(*image.size, region))
    return result


def detection_rectangle(width, height, region):
    """Crop in source pixels; None retains the complete, original frame."""
    if region is None:
        return (0, 0, width, height)
    bounds = ignored_rectangle(width, height, checked_ignore_region(region, name='Detection window'))
    if bounds[2]-bounds[0] < 2 or bounds[3]-bounds[1] < 2:
        raise ValueError('Detection window must cover at least 2 by 2 source pixels')
    return bounds


def restore_detection_boxes(boxes, bounds):
    """SAM returns crop-local coordinates; stored labels use original pixels."""
    left, top, right, bottom = bounds
    boxes = checked_boxes(boxes, right-left, bottom-top)
    return [[x1+left, y1+top, x2+left, y2+top] for x1, y1, x2, y2 in boxes]


def remove_ignored_boxes(boxes, scores, width, height, enabled, region=None):
    if not enabled:
        return boxes, scores
    left, top, right, bottom = ignored_rectangle(width, height, region)
    kept = [(box, score) for box, score in zip(boxes, scores)
            if not (box[0] < right and box[2] > left and box[1] < bottom and box[3] > top)]
    return [box for box, _ in kept], [score for _, score in kept]


def highest_confidence_box(boxes, scores):
    """Keep box/score paired; equal scores retain the first model candidate."""
    if len(boxes) != len(scores):
        raise ValueError('SAM returned mismatched boxes and scores')
    if any(isinstance(s, bool) or not isinstance(s, (int, float)) or not math.isfinite(s)
           or not 0 <= s <= 1 for s in scores):
        raise ValueError('SAM returned invalid confidence scores')
    if not boxes:
        return [], []
    best = max(range(len(scores)), key=scores.__getitem__)
    return [boxes[best]], [scores[best]]


def annotate(root, request, cancelled, read_speed=None):
    from PIL import Image
    from sam3_backend import Sam3Annotator, model_identity
    emit(state='loading', message='Reading dataset index and checking saved frames...')
    data = load(root)
    prompt = request.get('prompt', '').strip()
    threshold = float(request.get('threshold', .35))
    if not 1 <= len(prompt) <= 200 or not math.isfinite(threshold) or not .05 <= threshold <= .95:
        raise ValueError('Enter a short description and confidence between 0.05 and 0.95')
    ignore_top_right = request.get('ignore_top_right', False)
    if not isinstance(ignore_top_right, bool):
        raise ValueError('Ignore top-right must be true or false')
    # Keep the legacy enable flag for existing callers. The rectangle is now
    # configurable and defaults to the original top-right ninth.
    ignore_region = checked_ignore_region(request.get('ignore_region'))
    detection_region = request.get('detection_region')
    if detection_region is not None:
        detection_region = checked_ignore_region(detection_region, name='Detection window')
    speed = speed_value(request.get('speed', 50))
    downtime = downtime_options(request.get('downtime'))
    highest_only = request.get('highest_confidence_only', False)
    if type(highest_only) is not bool:
        raise ValueError('Highest-confidence box only must be true or false')
    identity = model_identity(request['model'])
    # Pacing never changes prediction identity. Keep the legacy unmasked
    # signature, but queue untouched suggestions again when masking changes.
    signature_fields = [identity, prompt, threshold]
    if detection_region is not None:
        signature_fields.append({'detection_window': 'crop/1', 'region': detection_region})
    if ignore_top_right:
        if ignore_region == DEFAULT_IGNORE_REGION:
            signature_fields.append({'ignore_area': 'top-right-ninth/1', 'overlap_filter': 'any'})
        else:
            signature_fields.append({'ignore_area': 'rectangle/1', 'region': ignore_region, 'overlap_filter': 'any'})
    if highest_only:
        signature_fields.append({'box_selection': 'highest-confidence/1'})
    signature = hashlib.sha256(json.dumps(signature_fields, sort_keys=True).encode()).hexdigest()
    include_skipped = request.get('include_skipped', False)
    if not isinstance(include_skipped, bool):
        raise ValueError('Include skipped must be true or false')
    pending = annotation_candidates(root, data, signature, include_skipped, cancelled, emit, downtime)
    if not pending:
        return dict(annotated=0, message='No frames queued for SAM 3. Select Include previously excluded frames to retry them; approved and edited frames are protected.')
    run_id = uuid.uuid4().hex
    run_root = Path(root) / 'runs' / run_id
    (run_root / 'before').mkdir(parents=True)
    receipt = dict(run_id=run_id, state='loading', started=now(), prompt=prompt, threshold=threshold,
                   include_skipped=include_skipped, ignore_top_right=ignore_top_right, ignore_region=ignore_region, speed=speed,
                   detection_region=detection_region,
                   model=identity, total=len(pending), done=0, boxes=0, ignored_boxes=0, frames_with_boxes=0,
                   inferred=0, auto_skipped=0, downtime=downtime,
                   highest_confidence_only=highest_only, limited_boxes=0)
    def save_run():
        atomic_json(run_root / 'run.json', receipt)
        atomic_json(Path(root) / 'last-sam-run.json', receipt)
    save_run()
    emit(state='loading', message=f'SAM 3 queued {len(pending)} frames. Loading model; estimating time after the first frames...', done=0, total=len(pending))
    started_run = time.monotonic()
    durations = deque(maxlen=10)
    positions = {frame['id']: index for index, frame in enumerate(data['frames'])}
    pattern = DowntimePattern(downtime)
    skip_end = -1
    skip_video = None
    skip_trigger = None
    # Explicit retries must actually run SAM, even with this option enabled.
    skip_enabled = downtime['enabled'] and not include_skipped
    try:
        if cancelled():
            raise InterruptedError('SAM 3 cancelled before loading')
        model = Sam3Annotator(request['model'], emit)
        def prepare_frame(frame):
            with Image.open(contained(root, frame['image'])) as source:
                image = source.convert('RGB')
            if image.size != (frame['width'], frame['height']):
                raise ValueError('Frame dimensions changed; reimport the recording')
            masked = mask_ignored_area(image, ignore_top_right, ignore_region)
            bounds = detection_rectangle(*image.size, detection_region)
            cropped = masked.crop(bounds) if detection_region is not None else masked
            return (model.prepare(cropped) if hasattr(model, 'prepare') else cropped), bounds

        # Prepare just one frame ahead on the CPU while CUDA handles the current
        # frame. GPU inference and annotation commits remain on this thread.
        with ThreadPoolExecutor(max_workers=1, thread_name_prefix='sam-image') as prefetch:
            next_image = prefetch.submit(prepare_frame, pending[0])
            prepared_index = 0
            for index, frame in enumerate(pending):
                if cancelled():
                    raise InterruptedError('SAM 3 cancelled; completed frames are saved')
                started = time.monotonic()
                position = positions[frame['id']]
                if skip_enabled and frame['video_id'] == skip_video and position < skip_end:
                    # The immediately following image may already be preparing;
                    # discard that one future and never decode the rest of the gap.
                    if next_image is not None:
                        next_image.cancel()
                        next_image = None
                    path = contained(root, frame['annotation'])
                    atomic_json(run_root / 'before' / (frame['id']+'.json'), read_json(path))
                    atomic_json(path, dict(review='skipped', boxes=[], edited=False, skipped_at=now(), run_id=run_id,
                        auto_skip=dict(reason='pitch_downtime', signature=signature, options=downtime, trigger_frame=skip_trigger)))
                    receipt.update(done=index+1, auto_skipped=receipt['auto_skipped']+1,
                                   elapsed_seconds=time.monotonic()-started_run)
                    # Keep stop/progress responsive without flooding the UI with
                    # hundreds of disk-only frames or counting them as inference.
                    if receipt['auto_skipped'] % 25 == 0 or index+1 == len(pending):
                        save_run()
                        emit(state='skipping', done=index+1, total=len(pending), inferred=receipt['inferred'],
                             auto_skipped=receipt['auto_skipped'],
                             message=f'SAM 3: {receipt["inferred"]} analyzed | {receipt["auto_skipped"]} auto-skipped for downtime | {index+1}/{len(pending)} handled')
                    continue
                if next_image is None or prepared_index != index:
                    next_image = prefetch.submit(prepare_frame, frame)
                prepared, bounds = next_image.result()
                next_image = None
                if index + 1 < len(pending):
                    next_image = prefetch.submit(prepare_frame, pending[index + 1])
                    prepared_index = index + 1
                if hasattr(model, 'predict_prepared'):
                    boxes, scores = model.predict_prepared(prepared, prompt, threshold)
                else:
                    boxes, scores = model.predict(prepared, prompt, threshold)
                boxes = restore_detection_boxes(boxes, bounds)
                if len(scores) != len(boxes):
                    raise ValueError('SAM returned mismatched boxes and scores')
                original_count = len(boxes)
                boxes, scores = remove_ignored_boxes(boxes, scores, frame['width'], frame['height'], ignore_top_right, ignore_region)
                ignored_count = original_count-len(boxes)
                before_limit = len(boxes)
                if highest_only:
                    boxes, scores = highest_confidence_box(boxes, scores)
                limited_count = before_limit-len(boxes)
                if skip_enabled and pattern.observe(position, frame['video_id'], bool(boxes)):
                    skip_video, skip_trigger = frame['video_id'], frame['id']
                    skip_end = position + 1
                    limit = min(len(data['frames']), skip_end + downtime['skip_frames'])
                    while skip_end < limit and data['frames'][skip_end]['video_id'] == skip_video:
                        skip_end += 1
                seconds = time.monotonic()-started
                # Back up immediately before replacing this frame, without copying
                # an entire large dataset before the first inference can start.
                atomic_json(run_root / 'before' / (frame['id']+'.json'), read_json(contained(root, frame['annotation'])))
                atomic_json(contained(root, frame['annotation']), dict(review='pending', boxes=boxes,
                            scores=scores, prompt=prompt, threshold=threshold, signature=signature, model=model.identity,
                            ignore_top_right=ignore_top_right, ignore_region=ignore_region, ignored_boxes=ignored_count,
                            detection_region=detection_region,
                            highest_confidence_only=highest_only, limited_boxes=limited_count,
                            generated_at=now(), seconds=seconds, edited=False, run_id=run_id))
                previous_speed = speed
                speed = pace_frame(started, speed, cancelled, read_speed)
                if speed != previous_speed:
                    durations.clear()  # Do not carry the old pace into the new ETA.
                durations.append(time.monotonic()-started)
                remaining = (len(pending)-index-1) * sum(durations)/len(durations)
                receipt.update(state='annotating', done=index+1, inferred=receipt['inferred']+1, boxes=receipt['boxes']+len(boxes),
                               frames_with_boxes=receipt['frames_with_boxes']+bool(boxes), elapsed_seconds=time.monotonic()-started_run,
                               speed=speed, ignored_boxes=receipt['ignored_boxes']+ignored_count,
                               limited_boxes=receipt['limited_boxes']+limited_count)
                save_run()
                message=f'SAM 3: {index+1}/{len(pending)} handled | {receipt["inferred"]} analyzed | {receipt["auto_skipped"]} auto-skipped | {receipt["boxes"]} boxes | about {math.ceil(remaining)} s remaining'
                emit(state='annotating', message=message, done=index+1, total=len(pending), frame_id=frame['id'],
                     inference_seconds=seconds, elapsed_seconds=receipt['elapsed_seconds'], remaining_seconds=remaining, speed=speed,
                     inferred=receipt['inferred'], auto_skipped=receipt['auto_skipped'])
        message=f'SAM 3 finished: {receipt["inferred"]} frames analyzed, {receipt["auto_skipped"]} auto-skipped for downtime, {receipt["boxes"]} proposed boxes in {receipt["frames_with_boxes"]} frames. Review before export.'
        receipt.update(state='complete', finished=now(), message=message)
        save_run()
        return dict(annotated=receipt['inferred'], auto_skipped=receipt['auto_skipped'], boxes=receipt['boxes'], frames_with_boxes=receipt['frames_with_boxes'], message=message)
    except Exception as exc:
        receipt.update(state='cancelled' if isinstance(exc,InterruptedError) else 'error', message=str(exc), finished=now())
        save_run()
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['create', 'import', 'annotate', 'review', 'split', 'export', 'check', 'download'])
    parser.add_argument('--project', type=Path)
    parser.add_argument('--request', type=Path)
    parser.add_argument('--cancel', type=Path)
    parser.add_argument('--model', type=Path)
    args = parser.parse_args()
    request = read_json(args.request) if args.request else {}
    cancelled = lambda: bool(args.cancel and args.cancel.exists())
    try:
        if args.action == 'create':
            result = create(args.project)
        elif args.action == 'check':
            import torch
            from transformers import Sam3Model, Sam3Processor
            from sam3_backend import model_identity
            model = args.model or request.get('model')
            result = dict(cuda=torch.cuda.is_available(), torch=torch.__version__,
                          gpu=torch.cuda.get_device_name(0) if torch.cuda.is_available() else None,
                          model=model_identity(model))
        elif args.action == 'download':
            from download_model import download
            result = download(args.model or request['model'], emit)
        else:
            with project_lock(args.project):
                if args.action == 'import':
                    result = import_videos(args.project, request, cancelled)
                elif args.action == 'annotate':
                    result = annotate(args.project, request, cancelled,
                                      lambda: read_json(args.request).get('speed', 50))
                elif args.action == 'review':
                    result = review(args.project, request['frame_id'], request['boxes'], request['review'])
                elif args.action == 'split':
                    result = assign_split(args.project, request['match'], request['split'])
                elif args.action == 'export':
                    result = export(args.project, request['destination'], emit, cancelled)
                    result = {k: v for k, v in result.items() if k != 'frames'}
        emit(state='complete', message=(result.get('message') if isinstance(result, dict) else None) or 'Complete', result=result)
    except InterruptedError as exc:
        emit(state='cancelled', message=str(exc))
        return 2
    except Exception as exc:
        message = str(exc)
        if 'out of memory' in message.lower():
            message = 'SAM 3 ran out of GPU memory. Stop live vision or training and retry; saved annotations are retained.'
        emit(state='error', message=f'{type(exc).__name__}: {message}')
        return 1
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
