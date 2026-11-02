"""Read the animated MLB Pinpoint guide. This module never opens a controller.

Coordinates come from the guide's white dot, not a table of pitch gestures.
One observed drawing and timed hold supply the route; the cyan target supplies the final flick.
"""
from __future__ import annotations

import argparse
import base64
import json
import math
import hashlib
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


class Learner:
    """Read one route through its timed hold, then synthesize a separate flick."""
    def __init__(self):
        self.invalidate('Reading one preview pass: drawing and release timing.')

    def invalidate(self, reason):
        self.previous=None
        self.neutral_since=None
        self.ready_to_start=False
        self.path=[]
        self.profile=None
        self.target=None
        self.missing_since=None
        self.status=reason

    def frame(self, at, point, target, hud_visible):
        if not hud_visible:
            self.invalidate('Select a pitch to read its first preview pass.')
            return
        if point is None and target is not None:
            if self.missing_since is None:self.missing_since=at
            if 0<=at-self.missing_since<.05:
                self.status='Preview dot transitioning; waiting for a clear frame.'
                return
        self.missing_since=None
        self.offer(at,point,target)

    def offer(self, at, point, target=None):
        if (not math.isfinite(at) or point is None or len(point)!=2
                or not all(math.isfinite(v) and abs(v)<=1 for v in point)
                or target is None or len(target)!=2
                or not all(math.isfinite(v) for v in target)
                or not .65<math.hypot(*target)<1.25 or target[1]<=.25):
            self.invalidate('Preview or cyan target missing. Waiting for a clear pass.')
            return
        previous=self.previous
        if previous and (at<=previous[0] or at-previous[0]>.10):
            self.invalidate('Capture gap. Waiting for a fresh preview start.')
            previous=None
        self.previous=(at,list(point))
        # Aim is independent of the drawing, including before the route is ready.
        self.target=list(target)
        if self.profile is not None:
            if math.dist(target,self.profile['observedTarget'])>.04:
                self.profile={**self.profile,'observedTarget':[round(float(v),4) for v in target]}
            self.status='Route ready from one pass. Aim, then confirm the cyan target with R1 / RB.'
            return
        neutral=math.hypot(*point)<.12
        if neutral:
            if self.neutral_since is None:self.neutral_since=at
            if self.path:
                if at-self.neutral_since>=.22:
                    self.path=[]
                    self.status='That pass was incomplete. Waiting for its next start.'
                else:self.path.append([at-self.path_start,*point])
            if not self.path and at-self.neutral_since>=.08:self.ready_to_start=True
            return
        self.neutral_since=None
        if self.ready_to_start and not self.path and previous:
            self.path_start=previous[0];self.path=[[0,0,0]];self.ready_to_start=False
            self.status='Reading the drawing and its hold; no second loop is required.'
        if not self.path:return
        self.path.append([at-self.path_start,*point])
        if at-self.path_start>5 or len(self.path)>600:
            self.invalidate('Preview route exceeded its bound. Waiting for a fresh start.')
            return
        if len(self.path)<30:return
        rows=[[round(t*1000),round(x,4),round(y,4)] for t,x,y in self.path]
        metadata=describe_path(rows,target)
        if metadata is None:return
        hold_anchor=np.asarray(next(p[1:] for p in rows if p[0]==metadata['releaseStartMs']))
        departure=np.asarray(point)-hold_anchor
        direction=np.asarray(target)-hold_anchor
        # Only the departure toward the lower cyan target identifies release.
        # A drawing corner or static hold is not a completed timed route.
        if (hold_anchor[1]>-.25 or np.linalg.norm(departure)<.35
                or np.dot(departure,direction)<=.05):return
        # The white marker can shift slightly while the top indicator changes
        # colour, then sit there before the real downswing. Keep that observed
        # hold in the route; only the large departure starts the final flick.
        route=rows[:-1]
        release=route[-1][0]
        anchor=np.asarray(route[-1][1:],dtype=float)
        if len(route)<30 or release<500 or anchor[1]>-.25:return
        metadata['releaseStartMs']=release
        endpoint=np.asarray(target,dtype=float)/math.hypot(*target)
        # The recorded portion ends at the release anchor. The endpoint is
        # supplied independently by the current target, not learned as a route.
        for delta in (5,10,20):
            xy=anchor+(endpoint-anchor)*(delta/20.)
            route.append([release+delta,*[round(float(v),4) for v in xy]])
        route.append([release+120,*[round(float(v),4) for v in endpoint]])
        if route[-1][0]>5000:return
        self.profile={'schema':1,'points':route,'loops':1,'source':'observed-preview',
                      'preparation':'single-pass-route','flickDurationMs':20,**metadata}
        self.status='Route ready from one pass. Aim, then confirm the cyan target with R1 / RB.'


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
    if guide.size is not None and guide.size != frame.shape[:2]:
        learner.invalidate('Capture dimensions changed. Read a fresh preview pass.')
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
    p.add_argument('--device-index', type=int, help='DirectShow index freshly verified by Apollo')
    p.add_argument('--width', type=int, default=1920)
    p.add_argument('--height', type=int, default=1080)
    p.add_argument('--fps', type=int, default=60)
    p.add_argument('--seconds', type=int, default=120)
    p.add_argument('--report-dir', type=Path, required=True)
    p.add_argument('--record-test', action='store_true', help='Save at most 45 seconds of the local test feed')
    args = p.parse_args()
    if not 5 <= args.seconds <= 21600:
        p.error('Capture duration must be 5..21600 seconds')
    if not 320 <= args.width <= 3840 or not 240 <= args.height <= 2160 or not 15 <= args.fps <= 120:
        p.error("Unsupported capture dimensions or frame rate")
    if args.device_index is not None and not 0 <= args.device_index < 32:
        p.error("Invalid verified capture index")
    args.report_dir.mkdir(parents=True, exist_ok=True)
    clock = json.loads(args.timestamps.read_text())['frameTimesSeconds'] if args.timestamps else None
    if args.video:
        cap = cv2.VideoCapture(str(args.video))
    else:
        index = args.device_index
        if index is None:  # Standalone owner lab only; Apollo verifies natively.
            from pygrabber.dshow_graph import FilterGraph
            devices = FilterGraph().get_input_devices()
            matches = [i for i, name in enumerate(devices) if name == args.device]
            if len(matches) != 1:
                raise RuntimeError('Expected exactly one selected capture device')
            index = matches[0]
        cap = cv2.VideoCapture(index, cv2.CAP_DSHOW)
        cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*'MJPG'))
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, args.width); cap.set(cv2.CAP_PROP_FRAME_HEIGHT, args.height)
        cap.set(cv2.CAP_PROP_FPS, args.fps)
    if not cap.isOpened():
        raise RuntimeError('Capture is busy. Stop capture in the main Apollo window first.')
    guide, learner = Guide(), Learner()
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
                    learner = Learner();guide.target_missing_since=None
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
                       'guideVisible':visible, 'lockReady':lock_ready}
            if args.record_test and len(observation_trace)<2700:
                observation_trace.append({**{k:message[k] for k in ('sequence','capturedNs','valid','point','target','circle','status','guideVisible','epoch','lockReady')},'profileReady':learner.profile is not None,'preparation':learner.profile.get('preparation') if learner.profile else None})
            if at-presented_at >= .25:
                presented_at = at
                (args.report_dir/'reader-status.json').write_text(json.dumps({**{k:message[k] for k in ('sequence','valid','status','point','target','epoch','lockReady')},'profileReady':learner.profile is not None,'preparation':learner.profile.get('preparation') if learner.profile else None}))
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
