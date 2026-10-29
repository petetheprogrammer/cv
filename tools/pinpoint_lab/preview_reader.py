"""Read the animated MLB Pinpoint guide. This module never opens a controller.

Coordinates come from the guide's white dot, not a table of pitch gestures.
Two repeatable complete demonstrations are required before emitting a profile.
"""
from __future__ import annotations

import argparse
import base64
import json
import math
from pathlib import Path
import sys
import threading
import queue
import time

import cv2
import numpy as np


class Guide:
    def __init__(self):
        self.circle = None
        self.size = None

    @staticmethod
    def marker(frame, circle):
        cx, cy, radius = circle
        x0, y0 = int(cx-radius-2), int(cy-radius-2)
        x1, y1 = int(cx+radius+3), int(cy+radius+3)
        if x0 < 0 or y0 < 0 or x1 > frame.shape[1] or y1 > frame.shape[0]:
            return None
        roi = frame[y0:y1, x0:x1]
        hsv = cv2.cvtColor(roi, cv2.COLOR_BGR2HSV)
        yy, xx = np.ogrid[:roi.shape[0], :roi.shape[1]]
        inside = (xx+x0-cx)**2+(yy+y0-cy)**2 < (radius*.95)**2
        cyan = cv2.inRange(hsv, (70, 90, 100), (100, 255, 255))
        # The lower teal target must still be present. Menus/scene cuts invalidate
        # observations instead of keeping a stale learned guide alive.
        target = ((xx+x0-cx)**2+(yy+y0-(cy+.86*radius))**2 < (.2*radius)**2)
        if np.count_nonzero((cyan > 0) & target) < max(8, radius*radius*.008):
            return None
        mask = cv2.inRange(hsv, (0, 0, 215), (179, 65, 255))
        mask[~inside] = 0
        dist = cv2.distanceTransform(mask, cv2.DIST_L2, 5)
        _, thickness, _, point = cv2.minMaxLoc(dist)
        if not .045*radius <= thickness <= .14*radius:
            return None
        # A second equally plausible ball is ambiguous; do not choose arbitrarily.
        other = dist.copy()
        cv2.circle(other, point, int(radius*.22), 0, -1)
        if float(other.max()) > thickness*.85:
            return None
        px, py = point[0]+x0, point[1]+y0
        sx, sy = (px-cx)/(.86*radius), (py-cy)/(.86*radius)
        if math.hypot(sx, sy) > 1.13:
            return None
        return [float(np.clip(sx, -1, 1)), float(np.clip(sy, -1, 1))]

    def locate(self, frame):
        h, w = frame.shape[:2]
        # Current MLB pitching HUD: upper middle of the full game frame.
        x0, y0, x1, y1 = int(w*.35), int(h*.10), int(w*.70), int(h*.45)
        roi = frame[y0:y1, x0:x1]
        gray = cv2.cvtColor(roi, cv2.COLOR_BGR2GRAY)
        circles = cv2.HoughCircles(gray, cv2.HOUGH_GRADIENT, 1, h*.05,
                                  param1=100, param2=45,
                                  minRadius=int(h*.045), maxRadius=int(h*.115))
        matches = []
        for x, y, r in [] if circles is None else circles[0]:
            circle = float(x+x0), float(y+y0), float(r)
            cx, cy, radius = circle
            yy, xx = np.ogrid[:h, :w]
            inner = (xx-cx)**2+(yy-cy)**2 < (radius*.75)**2
            if np.median(cv2.cvtColor(frame, cv2.COLOR_BGR2GRAY)[inner]) > 75:
                continue
            if self.marker(frame, circle) is not None:
                matches.append(circle)
        if len(matches) == 1:
            self.circle, self.size = matches[0], frame.shape[:2]
        return self.circle

    def observe(self, frame):
        if self.size != frame.shape[:2]:
            self.circle = None
        if self.circle is None:
            return None
        return self.marker(frame, self.circle)

    def visible(self, frame):
        """Live pitching changes dot/line colours; validate the HUD, not its demo."""
        if self.circle is None or self.size != frame.shape[:2]:
            return False
        cx,cy,r=self.circle
        x0,y0,x1,y1=map(int,(cx-r,cy-r,cx+r+1,cy+r+1))
        if x0<0 or y0<0 or x1>frame.shape[1] or y1>frame.shape[0]:return False
        roi=frame[y0:y1,x0:x1]
        yy,xx=np.ogrid[:roi.shape[0],:roi.shape[1]]
        inner=(xx+x0-cx)**2+(yy+y0-cy)**2 < (.7*r)**2
        if np.median(cv2.cvtColor(roi,cv2.COLOR_BGR2GRAY)[inner])>75:return False
        hsv=cv2.cvtColor(roi,cv2.COLOR_BGR2HSV)
        cyan=cv2.inRange(hsv,(70,90,100),(100,255,255))>0
        target=(xx+x0-cx)**2+(yy+y0-cy-.86*r)**2 < (.28*r)**2
        return bool(np.count_nonzero(cyan&target)>=max(8,r*r*.006))


class Learner:
    def __init__(self):
        self.previous = None
        self.neutral_since = None
        self.ready_to_start = False
        self.path = []
        self.candidates = []
        self.profile = None
        self.status = 'Waiting for two complete preview loops.'

    def invalidate(self, reason):
        self.previous = None
        self.neutral_since = None
        self.ready_to_start = False
        self.path = []
        self.candidates = []
        self.profile = None
        self.status = reason

    @staticmethod
    def similar(a, b):
        if abs(a[-1][0]-b[-1][0]) > .12:
            return False
        sample = np.linspace(0, min(a[-1][0], b[-1][0]), 100)
        a, b = np.asarray(a), np.asarray(b)
        error = np.column_stack([np.interp(sample, a[:, 0], a[:, k])-
                                 np.interp(sample, b[:, 0], b[:, k]) for k in (1, 2)])
        return float(np.sqrt(np.mean(error**2))) < .12

    def offer(self, at, point):
        if not math.isfinite(at) or point is None or len(point) != 2 or not all(math.isfinite(v) and abs(v) <= 1 for v in point):
            self.invalidate('Guide lost or ambiguous. Learn the preview again.')
            return
        previous = self.previous
        if previous and (at <= previous[0] or at-previous[0] > .10):
            self.invalidate('Capture gap. Waiting for fresh complete loops.')
            previous = None
        self.previous = at, point
        neutral = math.hypot(*point) < .12
        if neutral:
            if self.neutral_since is None:
                self.neutral_since = at
            if self.path:
                # A brief crossing through centre is part of the path. A sustained
                # centre hold is the reset between demonstrations.
                if at-self.neutral_since >= .22:
                    path = [p for p in self.path if p[0] < self.neutral_since-self.path_start]
                    if 1 <= (path[-1][0] if path else 0) <= 5 and len(path) >= 30:
                        # Remove the presentation dwell at the release target;
                        # retain 100 ms of the observed final stick position.
                        endpoint = np.array(path[-1][1:])
                        end = len(path)-1
                        while end > 1 and np.linalg.norm(np.array(path[end-1][1:])-endpoint) < .06:
                            end -= 1
                        limit = min(path[-1][0], path[end][0]+.10)
                        path = [p for p in path if p[0] <= limit]
                        if self.candidates and self.similar(self.candidates[-1], path):
                            self.profile = {'schema': 1, 'points': [[round(t*1000), round(x, 4), round(y, 4)] for t,x,y in path],
                                            'loops': 2, 'source': 'observed-preview'}
                            self.status = 'Two matching loops learned. Ready for one practice pitch.'
                        else:
                            self.profile = None
                            self.status = 'One complete loop read. Checking the next demonstration.'
                        self.candidates = [path]
                    self.path = []
                else:
                    self.path.append([at-self.path_start, *point])
            if at-self.neutral_since >= .22:
                self.ready_to_start = True
        else:
            self.neutral_since = None
            if self.ready_to_start and not self.path and previous:
                self.path_start = previous[0]
                self.path = [[0, 0, 0]]
                self.ready_to_start = False
            if self.path:
                self.path.append([at-self.path_start, *point])
                if at-self.path_start > 5 or len(self.path) > 600:
                    self.invalidate('Preview did not reset within five seconds.')


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--video', type=Path)
    p.add_argument('--timestamps', type=Path)
    p.add_argument('--device', default='Elgato 4K S')
    p.add_argument('--seconds', type=int, default=120)
    p.add_argument('--report-dir', type=Path, required=True)
    p.add_argument('--record-test', action='store_true', help='Save at most 30 seconds of the local test feed')
    args = p.parse_args()
    if not 5 <= args.seconds <= 600:
        p.error('Recording duration must be 5..600 seconds')
    args.report_dir.mkdir(parents=True, exist_ok=True)
    clock = json.loads(args.timestamps.read_text())['frameTimesSeconds'] if args.timestamps else None
    if args.video:
        cap = cv2.VideoCapture(str(args.video))
    else:
        from pygrabber.dshow_graph import FilterGraph
        devices = FilterGraph().get_input_devices()
        matches = [i for i, name in enumerate(devices) if name == args.device]
        if len(matches) != 1:
            raise RuntimeError('Expected exactly one selected capture device')
        cap = cv2.VideoCapture(matches[0], cv2.CAP_DSHOW)
        cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*'MJPG'))
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, 1920); cap.set(cv2.CAP_PROP_FRAME_HEIGHT, 1080)
        cap.set(cv2.CAP_PROP_FPS, 60)
    if not cap.isOpened():
        raise RuntimeError('Capture is busy. Stop capture in the main Apollo window first.')
    guide, learner = Guide(), Learner()
    replay = False
    commands = queue.Queue()
    def read_commands():
        for line in sys.stdin:
            commands.put(line.strip())
    if not args.video:
        threading.Thread(target=read_commands, daemon=True).start()
    start = time.perf_counter(); located_at = -1.; presented_at = -1.; sequence = 0; saved = None
    recording = None
    recording_times = []
    try:
        while time.perf_counter()-start < args.seconds:
            quit_requested = False
            while not commands.empty():
                command = commands.get_nowait()
                if command == 'quit':
                    quit_requested = True
                elif command == 'reset':
                    guide, learner = Guide(), Learner()
                    saved = None; replay = False
                elif command == 'replay' and learner.profile is not None:
                    replay = True
            if quit_requested:
                break
            ok, frame = cap.read(); captured = time.perf_counter_ns()
            if not ok:
                break
            at = clock[sequence] if clock else sequence/60. if args.video else captured/1e9
            sequence += 1
            if args.record_test and len(recording_times) < 1800:
                if recording is None:
                    recording=cv2.VideoWriter(str(args.report_dir/'practice.avi'),cv2.VideoWriter_fourcc(*'MJPG'),60,(960,540))
                    if not recording.isOpened():raise RuntimeError('Could not record the local practice test')
                recording.write(cv2.resize(frame,(960,540)))
                recording_times.append(captured)
            if guide.circle is None and at-located_at >= 1:
                guide.locate(frame); located_at = at
            point = guide.observe(frame)
            if not replay:
                learner.offer(at, point)
            valid = guide.visible(frame) if replay else point is not None
            if point is None and not replay:
                guide.circle = None
            if learner.profile and saved != learner.profile:
                saved = learner.profile
                (args.report_dir/'learned-preview.json').write_text(json.dumps(saved, indent=2))
            message = {'schema': 1, 'sequence': sequence, 'capturedNs': captured, 'valid': valid,
                       'point': point, 'status': 'Tracking the live pitching guide; learning frozen.' if replay else learner.status, 'profile': learner.profile,
                       'circle': guide.circle}
            if at-presented_at >= .25:
                presented_at = at
                if guide.circle:
                    cx,cy,r=guide.circle
                    cv2.circle(frame,(round(cx),round(cy)),round(r),(0,220,220),2)
                    if point:cv2.circle(frame,(round(cx+point[0]*r*.86),round(cy+point[1]*r*.86)),9,(0,0,255),2)
                image=cv2.resize(frame,(960,540))
                _, jpeg=cv2.imencode('.jpg',image,[cv2.IMWRITE_JPEG_QUALITY,80])
                message['jpeg']=base64.b64encode(jpeg).decode('ascii')
                cv2.imwrite(str(args.report_dir/'latest.jpg'),image)
            print(json.dumps(message,separators=(',',':')),flush=True)
        (args.report_dir/'result.json').write_text(json.dumps({'frames':sequence,'status':learner.status,'ready':learner.profile is not None,'controllerOutput':False}))
    finally:
        cap.release()
        if recording is not None:
            recording.release()
            (args.report_dir/'practice-times.json').write_text(json.dumps(recording_times))


if __name__ == '__main__':
    main()
