"""Read the animated MLB Pinpoint guide. This module never opens a controller.

Coordinates come from the guide's white dot, not a table of pitch gestures.
Two repeatable complete demonstrations are required before emitting a profile.
"""
from __future__ import annotations

import argparse
import base64
import json
import math
import hashlib
import copy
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
        self.target_missing_since = None

    @staticmethod
    def target(frame, circle):
        """Find the movable cyan release ring, independently of the white dot."""
        cx, cy, radius = circle
        x0, y0 = int(cx-radius*1.3), int(cy-radius*1.3)
        x1, y1 = int(cx+radius*1.3+1), int(cy+radius*1.3+1)
        if x0 < 0 or y0 < 0 or x1 > frame.shape[1] or y1 > frame.shape[0]:
            return None
        hsv = cv2.cvtColor(frame[y0:y1,x0:x1], cv2.COLOR_BGR2HSV)
        mask = cv2.inRange(hsv, (70,90,100), (100,255,255))
        # The animation's cyan trace touches this ring. A connected-component
        # centroid would include the entire line and move or lose the target.
        rings=cv2.HoughCircles(mask,cv2.HOUGH_GRADIENT,1,radius*.35,
                              param1=80,param2=9,minRadius=max(3,int(radius*.05)),
                              maxRadius=max(5,int(radius*.21)))
        matches = []
        for x,y,r in [] if rings is None else rings[0]:
            yy,xx=np.nonzero(mask)
            band=np.abs(np.hypot(xx-x,yy-y)-r)<max(2.5,r*.35)
            xx,yy=xx[band].astype(float),yy[band].astype(float)
            if len(xx)>=12:
                fit=np.linalg.lstsq(np.column_stack([2*xx,2*yy,np.ones(len(xx))]),xx*xx+yy*yy,rcond=None)[0]
                if math.hypot(fit[0]-x,fit[1]-y)<radius*.05:x,y=fit[:2]
            # A bent cyan trail can fool Hough into proposing a small circle.
            # A real target has coloured evidence around most of its rim.
            sectors=np.floor((np.arctan2(yy-y,xx-x)+math.pi)*8/(2*math.pi)).astype(int)%8
            if len(set(sectors.tolist()))<7:continue
            sx,sy = (x+x0-cx)/(.86*radius),(y+y0-cy)/(.86*radius)
            if (sy > .25 and .65 < math.hypot(sx,sy) < 1.25 and
                .045*radius <= r <= .25*radius):
                matches.append([float(sx),float(sy)])
        if len(matches) != 1:
            return None
        return matches[0]

    @staticmethod
    def marker(frame, circle, require_target=True):
        cx, cy, radius = circle
        x0, y0 = int(cx-radius*1.2), int(cy-radius*1.2)
        x1, y1 = int(cx+radius*1.2+1), int(cy+radius*1.2+1)
        if x0 < 0 or y0 < 0 or x1 > frame.shape[1] or y1 > frame.shape[0]:
            return None
        roi = frame[y0:y1, x0:x1]
        hsv = cv2.cvtColor(roi, cv2.COLOR_BGR2HSV)
        yy, xx = np.ogrid[:roi.shape[0], :roi.shape[1]]
        inside = (xx+x0-cx)**2+(yy+y0-cy)**2 < (radius*1.04)**2
        if require_target and Guide.target(frame, circle) is None:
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
        norm=math.hypot(sx,sy)
        if norm > 1.2:
            return None
        if norm>1:sx,sy=sx/norm,sy/norm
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
            if self.target(frame, circle) is not None:
                matches.append(circle)
        if len(matches) == 1:
            self.circle, self.size = matches[0], frame.shape[:2]
        return self.circle

    def observe(self, frame, verified_hud=False):
        if self.size != frame.shape[:2]:
            self.circle = None
        if self.circle is None:
            return None
        return self.marker(frame, self.circle,require_target=not verified_hud)

    def visible(self, frame, target=None):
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
        if target is None:return self.target(frame,self.circle) is not None
        # During a pitch the game adds large pulsing arcs around the target.
        # Freeze the selected location and validate coloured evidence there;
        # controller movement cancels the replay in the native host.
        hsv=cv2.cvtColor(roi,cv2.COLOR_BGR2HSV)
        cyan=cv2.inRange(hsv,(70,90,100),(100,255,255))>0
        near=(xx+x0-cx-target[0]*.86*r)**2+(yy+y0-cy-target[1]*.86*r)**2 < (.3*r)**2
        return bool(np.count_nonzero(cyan&near)>=max(8,r*r*.006))


def describe_path(points, target):
    """Identify the observed drawing and its final hold/release without a pitch table."""
    a=np.asarray(points,dtype=float)
    # Work backwards from the endpoint to find the final stationary hold. Other
    # pauses/corners in a breaking-ball drawing must not be mistaken for release.
    for end in range(len(a)-2,1,-1):
        if np.linalg.norm(a[end,1:]) < .65 or np.linalg.norm(a[end,1:]-target) < .5:
            continue
        first=end
        while first>0 and np.linalg.norm(a[first-1,1:]-a[end,1:]) < .065:
            first-=1
        if a[end,0]-a[first,0] < 300 or a[-1,0]-a[end,0] > 650:
            continue
        # The two-dimensional observed drawing supplies an anonymous motion ID.
        # It is deliberately not a guessed pitch name or a universal timing key.
        sample=np.linspace(0,a[first,0],48)
        xy=np.column_stack([np.interp(sample,a[:,0],a[:,k]) for k in (1,2)])
        digest=hashlib.sha256(np.round(xy,1).astype('<f4').tobytes()).hexdigest()[:12]
        return {'holdStartMs':int(a[first,0]),'releaseStartMs':int(a[end,0]),
                'motionId':digest,'observedTarget':[round(float(v),4) for v in target]}
    return None


class MotionMemory:
    """Session-only verified drawings. A fresh drawing must identify a unique one."""
    def __init__(self):
        self.profiles = []

    def clear(self):
        self.profiles.clear()

    def remember(self, profile):
        if profile.get('preparation') != 'two-live-loops':
            return
        # Different release timings sharing a drawing must remain separate:
        # recognition will refuse that ambiguity instead of choosing the latest.
        self.profiles = [p for p in self.profiles if not Learner.same_drawing(p,profile)]
        self.profiles.append(copy.deepcopy(profile))
        self.profiles = self.profiles[-16:]

    def recognize(self, path, target):
        if len(path)<20 or target is None or len(target)!=2:
            return None
        a=np.asarray(path,dtype=float)
        if (a.shape[1]!=3 or not np.isfinite(a).all() or a[0,0]!=0
                or np.any(np.diff(a[:,0])<=0) or np.any(np.diff(a[:,0])>.10)
                or np.max(np.abs(a[:,1:]))>1
                or not all(math.isfinite(v) for v in target)
                or not .65<math.hypot(*target)<1.25 or target[1]<=.25):
            return None
        elapsed=a[-1,0]
        if elapsed<.35 or np.max(np.linalg.norm(a[:,1:],axis=1))<.8:
            return None
        possible=[]
        for profile in self.profiles:
            hold=profile['holdStartMs']/1000.
            release=profile['releaseStartMs']/1000.
            if elapsed>release-.10:
                continue
            b=np.asarray(profile['points'],dtype=float);b[:,0]/=1000.
            sample=np.linspace(0,elapsed,100)
            error=np.column_stack([np.interp(sample,a[:,0],a[:,k])-
                                   np.interp(sample,b[:,0],b[:,k]) for k in (1,2)])
            if np.sqrt(np.mean(error**2))>.075 or np.max(np.linalg.norm(error,axis=1))>.20:
                continue
            # All compatible motions count, even if a longer drawing has not
            # reached its hold yet. A common prefix cannot choose a short pitch.
            complete=elapsed>=hold+.18
            tail=a[a[:,0]>=elapsed-.15,1:]
            complete=complete and len(tail)>=5 and np.max(np.linalg.norm(tail-tail[-1],axis=1))<.08
            possible.append((profile,complete))
        if len(possible)!=1 or not possible[0][1]:
            return None
        profile=copy.deepcopy(possible[0][0])
        profile['observedTarget']=[round(float(v),4) for v in target]
        profile['preparation']='remembered-drawing'
        profile['recognizedAfterMs']=round(elapsed*1000)
        return profile


class Learner:
    def __init__(self, memory=None):
        self.memory = memory
        self.previous = None
        self.neutral_since = None
        self.ready_to_start = False
        self.early_start = False
        self.path_for_recall_only = False
        self.path = []
        self.candidates = []
        self.profile = None
        self.target = None
        self.missing_since = None
        self.recalled_path_start = None
        self.status = 'Waiting for two complete preview loops.'

    def invalidate(self, reason):
        self.previous = None
        self.neutral_since = None
        self.ready_to_start = False
        self.early_start = False
        self.path_for_recall_only = False
        self.path = []
        self.candidates = []
        self.profile = None
        self.target = None
        self.missing_since = None
        self.recalled_path_start = None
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

    @staticmethod
    def same_drawing(a, b):
        # A changed aim may redirect only the final downswing. The preceding
        # drawing and release deadline must still agree with the learned pitch.
        if abs(a['releaseStartMs']-b['releaseStartMs'])>120:
            return False
        if abs(a['points'][-1][0]-b['points'][-1][0])>120:
            return False
        end=min(a['releaseStartMs'],b['releaseStartMs'])/1000.
        paths=[]
        for p in (a,b):
            path=np.asarray(p['points'],dtype=float)
            path[:,0]/=1000.
            samples=np.linspace(0,end,100)
            paths.append(np.column_stack([np.interp(samples,path[:,0],path[:,k]) for k in (1,2)]))
        return float(np.sqrt(np.mean((paths[0]-paths[1])**2)))<.12

    def frame(self, at, point, target, hud_visible):
        if not hud_visible:
            self.invalidate('Pitching HUD disappeared. Read the selected pitch again.')
            return
        # The animated dot can briefly blend at its reset. Keep its timestamps
        # and bridge at most 50 ms, never invent a point or permit stale output.
        if point is None and target is not None and hud_visible:
            if self.missing_since is None:self.missing_since=at
            if at-self.missing_since<.05:
                self.status='Preview dot transitioning; waiting for a clear frame.'
                return
        self.missing_since=None
        self.offer(at,point,target)

    def offer(self, at, point, target=None):
        if target is not None:
            if len(target)!=2 or not all(math.isfinite(v) for v in target) or not .65<math.hypot(*target)<1.25:
                self.invalidate('Release target missing or ambiguous.');return
            if self.target is not None and math.dist(target,self.target)>.08:
                # Aiming moves only the final release ring. Keep a verified
                # drawing within this uninterrupted selected-pitch context;
                # discard partial paths so moving endpoints are never mixed.
                prepared = self.profile
                self.invalidate('Aim changed. Reading the current preview.')
                if prepared is not None:
                    self.profile = {**prepared, 'observedTarget':[round(float(v),4) for v in target]}
                    self.status = 'Pitch motion ready; tracking the new aim.'
            if self.target is None:
                self.target=list(target)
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
                    if not self.path_for_recall_only and 1 <= (path[-1][0] if path else 0) <= 5 and len(path) >= 30:
                        # Remove the presentation dwell at the release target;
                        # retain 100 ms of the observed final stick position.
                        endpoint = np.array(path[-1][1:])
                        end = len(path)-1
                        while end > 1 and np.linalg.norm(np.array(path[end-1][1:])-endpoint) < .06:
                            end -= 1
                        limit = min(path[-1][0], path[end][0]+.10)
                        path = [p for p in path if p[0] <= limit]
                        rows=[[round(t*1000),round(x,4),round(y,4)] for t,x,y in path]
                        metadata=describe_path(rows,self.target or rows[-1][1:])
                        current={'schema':1,'points':rows,'loops':2,'source':'observed-preview',**(metadata or {})}
                        pair_matching = bool(self.candidates and self.similar(self.candidates[-1], path))
                        matching = pair_matching
                        if self.profile and metadata:
                            matching = matching or self.same_drawing(self.profile,current)
                        if matching:
                            if metadata:
                                current['preparation']='two-live-loops' if pair_matching else self.profile.get('preparation','two-live-loops')
                                self.profile=current
                                self.status='Two matching loops learned; release follows the cyan target.' if pair_matching else 'Remembered drawing confirmed; release follows the cyan target.'
                                if pair_matching and self.memory is not None:
                                    self.memory.remember(current)
                            else:
                                self.profile=None;self.status='Cannot separate drawing from release. Output stays off.'
                        else:
                            self.profile = None
                            self.status = 'One complete loop read. Checking the next demonstration.'
                        self.candidates = [path]
                    self.path = []
                    self.path_for_recall_only = False
                else:
                    self.path.append([at-self.path_start, *point])
            if (not self.path and at-self.neutral_since>=.08
                    and self.memory is not None and self.memory.profiles):
                # A partial neutral dwell can anchor recognition of a verified
                # drawing. It must never teach a new template from a short cut.
                self.ready_to_start=True;self.early_start=True
            if at-self.neutral_since >= .22:
                self.ready_to_start = True
                self.early_start = False
        else:
            self.neutral_since = None
            if self.ready_to_start and not self.path and previous:
                self.path_start = previous[0]
                self.path = [[0, 0, 0]]
                self.path_for_recall_only=self.early_start;self.early_start=False
                self.ready_to_start = False
            if self.path:
                self.path.append([at-self.path_start, *point])
                if (self.profile is not None and self.memory is not None
                        and self.recalled_path_start==self.path_start
                        and at-self.path_start < self.profile['releaseStartMs']/1000.-.10
                        and self.memory.recognize(self.path,self.target) is None):
                    self.profile=None;self.candidates=[];self.recalled_path_start=None
                    self.status='Drawing no longer matches memory. Reading this pitch again.'
                if at-self.path_start > 5 or len(self.path) > 600:
                    self.invalidate('Preview did not reset within five seconds.')
                elif self.profile is None and self.memory is not None:
                    remembered=self.memory.recognize(self.path,self.target)
                    if remembered is not None:
                        self.profile=remembered
                        self.recalled_path_start=self.path_start
                        self.status='Remembered drawing verified. Release follows the live cyan target.'


def reset_epoch(command):
    if command=='reset':return ''
    if command.startswith('reset:'):
        token=command[6:]
        if token.isascii() and token.isdigit() and 1<=len(token)<=20:return token
    return None


def lock_epoch(command):
    if command.startswith('lock:'):
        return reset_epoch('reset:'+command[5:])
    return None


class LockValidation:
    """Recheck live HUD/target after a lock; never authorize a cached GUI frame."""
    def __init__(self):
        self.anchor = None
        self.since = None
        self.previous = None

    def frame(self, at, point, target, visible, profile):
        if (not math.isfinite(at) or not visible or point is None or target is None
                or profile is None or len(target)!=2
                or len(point)!=2 or not all(math.isfinite(v) and abs(v)<=1 for v in point)
                or not all(math.isfinite(v) for v in target)
                or math.dist(target,profile['observedTarget'])>.08):
            self.anchor = self.since = self.previous = None
            return False
        if (self.previous is None or at<=self.previous or at-self.previous>.10
                or self.anchor is None or math.dist(target,self.anchor)>.04):
            self.anchor = list(target)
            self.since = at
        self.previous = at
        return at-self.since >= .12


def observe_preview(guide, learner, frame, at, replay=False):
    if guide.size is not None and guide.size != frame.shape[:2] and learner.memory is not None:
        learner.memory.clear()
    target = learner.target if replay else guide.target(frame,guide.circle) if guide.circle else None
    # Read the white marker independently when the dark HUD and coloured rim
    # are visible. A brief failed circle fit must not erase actual dot samples.
    visible = guide.visible(frame,target if target is not None else learner.target)
    point = None if replay else guide.observe(frame,verified_hud=visible)
    if not replay:
        grace_target=target
        if target is None and visible and learner.target is not None:
            if guide.target_missing_since is None:guide.target_missing_since=at
            if 0<=at-guide.target_missing_since<.10:grace_target=learner.target
        else:guide.target_missing_since=None
        if grace_target is None:learner.invalidate('Release target missing or ambiguous.')
        else:learner.frame(at,point,grace_target,visible)
    valid = guide.visible(frame,target) if replay else point is not None and target is not None
    # Geometry can survive a menu; only the current motion authorization is
    # invalidated. A fresh HUD/drawing is still required before any replay.
    return point,target,valid,visible and guide.circle is not None


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--video', type=Path)
    p.add_argument('--timestamps', type=Path)
    p.add_argument('--device', default='Elgato 4K S')
    p.add_argument('--seconds', type=int, default=120)
    p.add_argument('--report-dir', type=Path, required=True)
    p.add_argument('--record-test', action='store_true', help='Save at most 45 seconds of the local test feed')
    args = p.parse_args()
    if not 5 <= args.seconds <= 21600:
        p.error('Capture duration must be 5..21600 seconds')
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
    memory = MotionMemory()
    guide, learner = Guide(), Learner(memory)
    replay = False
    epoch = ''
    lock_check = None
    commands = queue.Queue()
    def read_commands():
        for line in sys.stdin:
            commands.put(line.strip())
    if not args.video:
        threading.Thread(target=read_commands, daemon=True).start()
    start = time.perf_counter(); located_at = -1.; presented_at = -1.; sequence = 0; saved = None; previous_visible=False
    recording = None
    recording_times = []
    observation_trace = []
    try:
        while time.perf_counter()-start < args.seconds:
            quit_requested = False
            while not commands.empty():
                command = commands.get_nowait()
                if command == 'quit':
                    quit_requested = True
                elif reset_epoch(command) is not None or command=='forget':
                    if command=='forget':memory.clear()
                    learner = Learner(memory);guide.target_missing_since=None
                    saved = None; replay = False;epoch=reset_epoch(command) or '';located_at=-1.
                    lock_check = None
                elif lock_epoch(command) is not None:
                    # Keep observations made while the user selected/aimed.
                    # Only new frames can acknowledge this lock epoch.
                    epoch = lock_epoch(command)
                    lock_check = LockValidation()
                    replay = False
                elif command == 'replay' and learner.profile is not None:
                    replay = True
            if quit_requested:
                break
            ok, frame = cap.read(); captured = time.perf_counter_ns()
            if not ok:
                break
            at = clock[sequence] if clock else sequence/60. if args.video else captured/1e9
            sequence += 1
            if args.record_test and len(recording_times) < 2700:
                if recording is None:
                    recording=cv2.VideoWriter(str(args.report_dir/'practice.avi'),cv2.VideoWriter_fourcc(*'MJPG'),60,(960,540))
                    if not recording.isOpened():raise RuntimeError('Could not record the local practice test')
                recording.write(cv2.resize(frame,(960,540)))
                recording_times.append(captured)
            if (guide.circle is None or not previous_visible) and at-located_at >= .25:
                guide.locate(frame); located_at = at
            point,target,valid,visible = observe_preview(guide,learner,frame,at,replay)
            previous_visible=visible
            if learner.profile and saved != learner.profile:
                saved = learner.profile
                (args.report_dir/'learned-preview.json').write_text(json.dumps(saved, indent=2))
            lock_ready = lock_check is not None and lock_check.frame(at,point,target,visible,learner.profile)
            message = {'schema': 1, 'sequence': sequence, 'capturedNs': captured, 'valid': valid,
                       'point': point, 'status': 'Tracking the live pitching guide; learning frozen.' if replay else learner.status, 'profile': learner.profile,
                       'circle': guide.circle, 'target': target, 'epoch':epoch,
                       'guideVisible':visible, 'lockReady':lock_ready,'rememberedMotions':len(memory.profiles)}
            if args.record_test and len(observation_trace)<2700:
                observation_trace.append({**{k:message[k] for k in ('sequence','capturedNs','valid','point','target','circle','status','guideVisible','epoch','lockReady','rememberedMotions')},'profileReady':learner.profile is not None,'preparation':learner.profile.get('preparation') if learner.profile else None})
            if at-presented_at >= .25:
                presented_at = at
                (args.report_dir/'reader-status.json').write_text(json.dumps({**{k:message[k] for k in ('sequence','valid','status','point','target','epoch','lockReady','rememberedMotions')},'profileReady':learner.profile is not None,'preparation':learner.profile.get('preparation') if learner.profile else None}))
                if guide.circle:
                    cx,cy,r=guide.circle
                    cv2.circle(frame,(round(cx),round(cy)),round(r),(0,220,220),2)
                    if point:cv2.circle(frame,(round(cx+point[0]*r*.86),round(cy+point[1]*r*.86)),9,(0,0,255),2)
                    if target:cv2.circle(frame,(round(cx+target[0]*r*.86),round(cy+target[1]*r*.86)),12,(0,255,100),2)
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
            (args.report_dir/'reader-trace.json').write_text(json.dumps(observation_trace))


if __name__ == '__main__':
    main()
