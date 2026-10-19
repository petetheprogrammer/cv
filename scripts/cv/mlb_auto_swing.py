"""Apollo Auto Swing: measured ball tracks, calibrated timing, bounded button pulses.

With no ball model selected this is a setup preview only. It never substitutes
colors, timers or fabricated detections for a trained ball detector. The contact
estimate is a calibrated 2-D screen trajectory, not a 3-D strike prediction.
See docs/apollo-auto-swing.md.
"""
from collections import deque
from dataclasses import dataclass, replace
import math
import secrets
import struct
import time

import cv2
import numpy as np
from apollo_cv import Result
from aim_engine import Detection, Detector, number
from swing_pci import PciController
from swing_diagnostics import SwingDiagnostics
from swing_zone import AutoStrikeZone
from swing_motion import vertical_motion, draw_vertical_motion
from swing_contact import ContactCalibration, fit_contact

BALL_CLASSES = frozenset(('ball', 'baseball'))
MAX_FRAME_AGE_NS = 75_000_000
MAX_FRAME_GAP_NS = 150_000_000
# Keep measuring until close to the button deadline. Early contact estimates
# can move substantially; committing too early consumes then cancels a pitch.
# This changes when we queue, not the requested timing or receiver deadline.
MAX_SCHEDULE_MS = 75
CLEAR_NS = 350_000_000
PENDING_DETECTION_GAP_NS = 75_000_000
CONFIRM_OBSERVATIONS = 3
ACQUISITION_TIMEOUT_NS = 120_000_000


class DistinctFrames:
    """Exact comparison of model pixels; never downsample away a tiny ball.

    Capture Hz is not a measurement clock. A repeated HDMI picture must not
    contribute another ball position, radius, or confidence observation.
    """
    def __init__(self):
        self.clear()

    def clear(self):
        self.previous = None
        self.key = None

    def take(self, frame, region):
        left, top, right, bottom = region
        pixels = frame[top:bottom, left:right]
        key = (frame.shape, frame.dtype.str, region)
        if self.key == key and cv2.norm(pixels, self.previous, cv2.NORM_INF) == 0:
            return False
        self.previous = pixels.copy()
        self.key = key
        return True


def integer(value, key, default, low, high):
    result = number(value, key, default, low, high)
    if int(result) != result:
        raise ValueError(f'{key} must be an integer')
    return int(result)


def boolean(value, key, default):
    result = value.get(key, default)
    if type(result) is not bool:
        raise ValueError(f'{key} must be true or false')
    return result


def roi(value, key, default):
    box = value.get(key, default)
    if not isinstance(box, (list, tuple)) or len(box) != 4:
        raise ValueError(f'{key} requires normalized x, y, width, height')
    if any(isinstance(v, bool) or not isinstance(v, (int, float)) or not math.isfinite(v) for v in box):
        raise ValueError(f'{key} coordinates must be finite numbers')
    x, y, w, h = map(float, box)
    if x < 0 or y < 0 or w < .01 or h < .01 or x+w > 1.00000001 or y+h > 1.00000001:
        raise ValueError(f'{key} must be inside the frame and at least 1% wide/high')
    return (x, y, w, h)


@dataclass(frozen=True)
class Settings:
    confidence: float = .35
    enabled: bool = False
    revision: int = 1
    button: int = 1
    timing_ms: int = 0
    lead_ms: int = 120
    pulse_ms: int = 350
    cooldown_ms: int = 2500
    strikes_only: bool = True
    pitch_window: bool = True
    pitch_box: tuple = (.35, .15, .30, .40)
    zone_box: tuple = (.40, .52, .20, .32)
    edit_box: int = 0
    late_grace_ms: int = 75
    pci_enabled: bool = False
    pci_x_range: int = 85
    pci_y_range: int = 86
    pci_lead_ms: int = 30
    pci_smoothing_ms: int = 20
    pci_invert_y: bool = False
    focus_detection: bool = False
    pci_capture_delay_ms: int = 0
    pci_x_offset: int = 0
    pci_y_offset: int = 0
    pci_squared_response: bool = False
    auto_zone: bool = False
    contact_enabled: bool = False
    contact_timing_ms: int = 0
    contact_profile: str = ''
    # Runtime-only swing envelope, derived afresh from a confirmed auto zone.
    # Keep zone_box as the game's measured geometry for PCI mapping.
    strike_box: tuple | None = None
    contact_button_baseline: bool = False
    pci_snap: bool = False

    @classmethod
    def read(cls, value):
        profile = value.get('swing_contact_profile', '')
        if not isinstance(profile, str):
            raise ValueError('Contact calibration must be a file path')
        return cls(number(value, 'swing_confidence', .35, .01, .95),
            boolean(value, 'swing_enabled', False), integer(value, 'swing_revision', 1, 1, 0xffffffff),
            integer(value, 'swing_button', 1, 1, 3), integer(value, 'swing_timing_ms', 0, -300, 300),
            integer(value, 'swing_lead_ms', 120, 0, 500), integer(value, 'swing_pulse_ms', 350, 40, 600),
            integer(value, 'swing_cooldown_ms', 2500, 800, 8000),
            boolean(value, 'swing_strikes_only', True), boolean(value, 'swing_pitch_window', True),
            roi(value, 'swing_pitch_box', (.35, .15, .30, .40)),
            roi(value, 'swing_zone_box', (.40, .52, .20, .32)),
            integer(value, 'swing_edit_box', 0, 0, 2),
            integer(value, 'swing_late_grace_ms', 75, 0, 150),
            boolean(value, 'swing_pci_enabled', False),
            integer(value, 'swing_pci_x_range', 85, 10, 150),
            integer(value, 'swing_pci_y_range', 86, 10, 150),
            integer(value, 'swing_pci_lead_ms', 30, 0, 100),
            integer(value, 'swing_pci_smoothing_ms', 20, 0, 100),
            boolean(value, 'swing_pci_invert_y', False),
            boolean(value, 'swing_focus_detection', False),
            integer(value, 'swing_pci_capture_delay_ms', 0, 0, 300),
            integer(value, 'swing_pci_x_offset', 0, -100, 100),
            integer(value, 'swing_pci_y_offset', 0, -100, 100),
            boolean(value, 'swing_pci_squared_response', False),
            boolean(value, 'swing_auto_zone', False),
            boolean(value, 'swing_contact_enabled', False),
            integer(value, 'swing_contact_timing_ms', 0, -100, 100), profile,
            contact_button_baseline=boolean(value, 'swing_contact_button_baseline', False),
            pci_snap=boolean(value, 'swing_pci_snap', False))


def supported_model(labels, allowed):
    return bool(allowed) and all(type(i) is int and 0 <= i < len(labels)
        and labels[i].strip().casefold() in BALL_CLASSES for i in allowed)


def center(box):
    return ((box[0]+box[2])/2, (box[1]+box[3])/2)


def pixel_roi(box, width, height):
    x, y, w, h = box
    return (x*width, y*height, (x+w)*width, (y+h)*height)


def expanded_strike_box(box):
    """Twenty percent wider/taller: ten percent of each dimension per side."""
    x,y,w,h = box
    return (x-w*.10, y-h*.10, w*1.20, h*1.20)


def inside(point, box):
    return box[0] <= point[0] <= box[2] and box[1] <= point[1] <= box[3]


def ball_overlaps_zone(point, radius, zone):
    """Inclusive circle/rectangle overlap in capture pixels.

    The center may be one radius outside a side. At corners, require the ball
    itself to reach the rectangle rather than enlarging it into a square.
    This is a nominal geometric check; fit reliability is checked upstream.
    """
    x,y = point
    left,top,right,bottom = zone
    if (not all(math.isfinite(v) for v in (x,y,radius,left,top,right,bottom)) or
            radius <= 0 or left >= right or top >= bottom):
        return False
    dx = max(left-x,0,x-right)
    dy = max(top-y,0,y-bottom)
    return math.hypot(dx,dy) <= radius+1e-6  # Only subpixel rounding tolerance.


@dataclass(frozen=True)
class Prediction:
    contact_ns: int
    x: float
    plane_y: float
    uncertainty: float
    strike: bool
    velocity: tuple
    model: str = 'quadratic'
    radius_rate: float | None = None  # image pixels/second, not physical speed
    time_error_ms: float | None = None
    command_lead_ms: float = 0


def swing_deadline(prediction, settings):
    offset, lead = ((settings.contact_timing_ms, prediction.command_lead_ms)
                    if settings.contact_enabled else (settings.timing_ms, settings.lead_ms))
    return prediction.contact_ns+round((offset-lead)*1_000_000)


def late_grace(settings):
    # A calibrated deadline is not silently replaced by a 150 ms late swing.
    return min(17, settings.late_grace_ms) if settings.contact_enabled else settings.late_grace_ms


class BallTrack:
    """Small timestamped local track; acquisition ROI never clips later travel."""
    def __init__(self):
        self.calibration = None
        self.clear()

    def clear(self):
        self.samples = deque(maxlen=40)
        self.sizes = deque(maxlen=40)
        self.box = None
        self.velocity = (0.0, 0.0)  # pixels per millisecond
        self.confidence = None
        self.confirmed = False
        self.contact_evidence = deque(maxlen=8)
        self.contact_fit = None

    @property
    def last_ns(self):
        return self.samples[-1][0] if self.samples else None

    def choose(self, candidates, width, height, now_ns, settings):
        if self.samples and not self.confirmed and now_ns-self.samples[0][0] > ACQUISITION_TIMEOUT_NS:
            # A stationary candidate must not monopolize acquisition forever.
            self.clear()
        if not self.samples:
            window = pixel_roi(settings.pitch_box, width, height)
            choices = [d for d in candidates if not settings.pitch_window or inside(center(d.box), window)]
            choices.sort(key=lambda d: -d.confidence)
            # Two equally plausible balls cannot establish a pitch identity.
            if len(choices) > 1 and choices[0].confidence-choices[1].confidence < .15:
                return None
            return choices[0] if choices else None
        dt = (now_ns-self.last_ns)/1e6
        if dt <= 0 or dt > 100:
            return None
        _, x, y = self.samples[-1]
        vx, vy = self.velocity
        predicted = (x+vx*dt, y+vy*dt)
        bw, bh = self.box[2]-self.box[0], self.box[3]-self.box[1]
        radius = max(height*.04, max(bw, bh)*4, math.hypot(vx, vy)*dt*.6+height*.012)
        ranked = []
        for detection in candidates:
            dw, dh = detection.box[2]-detection.box[0], detection.box[3]-detection.box[1]
            if not .25 <= dw/max(1, bw) <= 4 or not .25 <= dh/max(1, bh) <= 4:
                continue
            distance = math.dist(center(detection.box), predicted)
            if distance <= radius:
                ranked.append((distance, detection))
        ranked.sort(key=lambda pair: pair[0])
        if len(ranked) > 1 and ranked[1][0]-ranked[0][0] < max(height*.006, max(bw, bh)):
            return None
        return ranked[0][1] if ranked else None

    def observe(self, detection, now_ns):
        self.box = detection.box
        self.confidence = detection.confidence
        self.samples.append((now_ns, *center(detection.box)))
        self.sizes.append((detection.box[2]-detection.box[0], detection.box[3]-detection.box[1]))
        while len(self.samples) > 1 and now_ns-self.samples[0][0] > 240_000_000:
            self.samples.popleft()
            self.sizes.popleft()
        if len(self.samples) >= 2:
            a, b = self.samples[-2], self.samples[-1]
            dt = (b[0]-a[0])/1e6
            if dt > 0:
                self.velocity = ((b[1]-a[1])/dt, (b[2]-a[2])/dt)

    def confirm(self, height):
        """Confirm measured motion before treating an ROI candidate as a pitch."""
        if self.confirmed or len(self.samples) < CONFIRM_OBSERVATIONS:
            return
        a, b, c = list(self.samples)[-CONFIRM_OBSERVATIONS:]
        u, v = (b[1]-a[1], b[2]-a[2]), (c[1]-b[1], c[2]-b[2])
        # Adjacent directions must agree; tiny jitter is not a released ball.
        self.confirmed = (0 < b[0]-a[0] <= 100_000_000 and 0 < c[0]-b[0] <= 100_000_000
            and min(math.hypot(*u), math.hypot(*v)) >= max(.5, height*.0005)
            and math.dist(a[1:], c[1:]) >= max(3, height*.003)
            and u[0]*v[0]+u[1]*v[1] > 0)
        if self.confirmed or len(self.samples) < 4:
            return
        # A distant/slow ball may move less than a pixel per processed frame.
        # Accumulate coherent measured movement before the acquisition timeout
        # instead of requiring all of that evidence in the latest three frames.
        samples = list(self.samples)
        if not 40_000_000 <= samples[-1][0]-samples[0][0] <= ACQUISITION_TIMEOUT_NS:
            return
        steps = [(q[1]-p[1], q[2]-p[2]) for p,q in zip(samples,samples[1:])]
        if any(not 0 < q[0]-p[0] <= 100_000_000 for p,q in zip(samples,samples[1:])):
            return
        dx,dy = samples[-1][1]-samples[0][1], samples[-1][2]-samples[0][2]
        travel = math.hypot(dx,dy)
        path = sum(math.hypot(x,y) for x,y in steps)
        if travel < max(2.5,height*.0025) or path <= 0 or travel/path < .8:
            return
        # Require progress on both sides of the history midpoint. One changed
        # box followed by a stationary result marker cannot establish motion.
        middle = samples[len(samples)//2]
        progress = ((middle[1]-samples[0][1])*dx+(middle[2]-samples[0][2])*dy)/(travel*travel)
        self.confirmed = .15 <= progress <= .85

    def ready_to_swing(self, prediction):
        """Do not commit a swing from a guessed reversal just after release.

        PCI may keep tracking. A ball still moving away from the calibrated
        contact line needs independent size evidence with stable timing, or
        actual measured movement back toward that line, before we press.
        """
        if prediction is None:
            self.contact_evidence.clear()
            return False
        if prediction.model == 'calibrated size':
            if self.contact_evidence and self.last_ns-self.contact_evidence[-1][0] > 50_000_000:
                self.contact_evidence.clear()
            self.contact_evidence.append((self.last_ns,prediction.contact_ns))
            evidence = list(self.contact_evidence)[-3:]
            return (len(evidence) == 3 and evidence[-1][0]-evidence[0][0] >= 30_000_000 and
                    max(p[1] for p in evidence)-min(p[1] for p in evidence) <= 25_000_000)
        recent = [s for s in self.samples if self.last_ns-s[0] <= 80_000_000]
        if len(recent) < 3 or recent[-1][0]-recent[0][0] < 30_000_000:
            self.contact_evidence.clear()
            return False
        # Least-squares recent slope suppresses one-frame center jitter and
        # distinguishes an observed turn from extrapolated quadratic curvature.
        times = [(s[0]-recent[-1][0])/1e6 for s in recent]
        mt, my = sum(times)/len(times), sum(s[2] for s in recent)/len(recent)
        slope = sum((t-mt)*(s[2]-my) for t,s in zip(times,recent))/sum((t-mt)**2 for t in times)
        toward = (prediction.plane_y-recent[-1][2])*slope > 0
        if toward:
            self.contact_evidence.clear()
            return True
        if prediction.model != 'size + motion':
            self.contact_evidence.clear()
            return False
        if self.contact_evidence and self.last_ns-self.contact_evidence[-1][0] > 50_000_000:
            self.contact_evidence.clear()
        self.contact_evidence.append((self.last_ns,prediction.contact_ns))
        while self.contact_evidence and self.last_ns-self.contact_evidence[0][0] > 100_000_000:
            self.contact_evidence.popleft()
        if len(self.contact_evidence) < 3:
            return False
        evidence=list(self.contact_evidence)[-3:]
        return (evidence[-1][0]-evidence[0][0] >= 30_000_000 and
                max(p[1] for p in evidence)-min(p[1] for p in evidence) <= 40_000_000)

    def predict(self, width, height, settings):
        self.contact_fit = None
        if settings.contact_enabled:
            return self.predict_contact(width, height, settings)
        if not self.confirmed or len(self.samples) < 4:
            return None
        first, last = self.samples[0], self.samples[-1]
        span = (last[0]-first[0])/1e6
        travel = math.dist(first[1:], last[1:])
        if span < 40:
            return None
        # Perspective accelerates a ball's screen motion as it approaches the
        # camera. A short quadratic fit keeps that measured curvature instead
        # of rejecting every accelerating pitch as a bad constant-speed fit.
        # Normalize time for a well-conditioned, tiny least-squares system.
        ts = np.array([(s[0]-last[0])/1e6/span for s in self.samples])
        positions = np.array([s[1:] for s in self.samples])
        zone = pixel_roi(settings.strike_box or settings.zone_box, width, height)
        plane_y = (zone[1]+zone[3])/2
        # Ball expansion constrains the perspective denominator even when
        # early lateral/vertical motion is too small for the position-only fit.
        if travel >= max(3, height*.003):
            size_motion = self.size_prediction(ts, positions, span, zone, plane_y, height)
            if size_motion is not None:
                return size_motion
        if travel < max(6, height*.006):
            return None
        design = np.column_stack((np.ones(len(ts)), ts, ts*ts))
        coefficients, _, rank, _ = np.linalg.lstsq(design, positions, rcond=None)
        if rank < 3 or not np.isfinite(coefficients).all():
            return None
        rx, ry = np.sqrt(np.mean((positions-design@coefficients)**2, axis=0))
        perspective = self.perspective_prediction(ts, positions, span, zone, plane_y, height, math.hypot(rx, ry))
        if perspective is not None:
            return perspective
        if travel < max(6, height*.01):
            return None
        x, y = coefficients[0]
        vx, vy = coefficients[1]/span
        ax, ay = coefficients[2]/span**2
        if not height*.00006 <= math.hypot(vx, vy) <= height*.008:
            return None
        if max(rx, ry) > max(3, height*.006):
            return None
        roots = np.roots((ay, vy, y-plane_y)) if abs(ay) > 1e-9 else (
            [(plane_y-y)/vy] if abs(vy) > 1e-9 else [])
        times = [float(t.real) for t in roots if abs(t.imag) < 1e-6
            and 0 <= t.real <= min(500, span*3)
            and (abs(plane_y-y) < 1e-6 or (plane_y-y)*(vy+2*ay*t.real) > 0)]
        if not times:
            return None
        ttc = min(times)
        # Extrapolate only consistent recent motion, with a conservative
        # screen-space uncertainty margin. This is not a statistical guarantee.
        dt = (last[0]-self.samples[-2][0])/1e6
        expected = (vx-ax*dt, vy-ay*dt)
        if math.dist(self.velocity, expected) > max(height*.0002, math.hypot(*expected)*.65):
            return None
        uncertainty = max(3*height/1080, 2*math.hypot(rx, ry)*(1+ttc/span)**2)
        if uncertainty > (zone[2]-zone[0])*.22:
            return None
        contact_x = x+vx*ttc+ax*ttc*ttc
        strike = zone[0]+uncertainty <= contact_x <= zone[2]-uncertainty
        return Prediction(last[0]+round(ttc*1e6), contact_x, plane_y, uncertainty, strike, (vx, vy))

    def predict_contact(self, width, height, settings):
        calibration = self.calibration
        if not self.confirmed or calibration is None or not calibration.matches(width,height,settings.focus_detection,settings.button,settings.contact_button_baseline):
            return None
        fit = fit_contact(self.samples, self.sizes, calibration, height)
        if fit is None:
            return None
        point = fit.project(fit.contact_ns+settings.contact_timing_ms*1_000_000)
        if point is None:
            return None
        x,y,error = point
        left,top,right,bottom = pixel_roi(settings.zone_box,width,height)
        if error > min(right-left,bottom-top)*.22:
            return None
        placement = point
        placement_ns = fit.contact_ns+settings.contact_timing_ms*1_000_000
        if calibration.pci_radius is not None:
            placement_ns = fit.time_at_radius(calibration.radius,calibration.pci_radius)
            placement = fit.project(placement_ns) if placement_ns is not None else None
            if placement is None or placement[2] > min(right-left,bottom-top)*.22:
                return None
        radius = fit.radius_at(calibration.radius,placement_ns)
        if radius is None:
            return None
        self.contact_fit = fit
        # Use the ball's size at the SAME depth as the placement point. The
        # current (distant) detection box would underestimate edge overlap.
        # Do not resize settings.zone_box: PCI mapping uses the game's rectangle.
        strike_zone = pixel_roi(settings.strike_box or settings.zone_box,width,height)
        strike = ball_overlaps_zone(placement[:2],radius,strike_zone)
        return Prediction(fit.contact_ns,x,y,error,strike,fit.velocity,'calibrated size',
                          fit.radius_rate,fit.time_error_ms,calibration.command_to_contact_ms)

    def size_prediction(self, ts, positions, span, zone, plane_y, height):
        """Constrain projected motion using measured inverse ball size.

        With a fixed camera and roughly constant depth speed, inverse image
        radius is linear in time. It supplies depth change independently of
        the screen trajectory. Bounding boxes are only size proxies: require
        coherent growth and reject elongated/jumping sizes. This still predicts
        the calibrated screen line, not an uncalibrated physical bat depth.
        """
        if len(ts) < 5 or span < 60 or len(self.sizes) != len(ts):
            return None
        sizes = np.asarray(self.sizes)
        if np.any(sizes.min(axis=1) < 2) or np.any(sizes.max(axis=1)/sizes.min(axis=1) > 1.8):
            return None
        radii = sizes.mean(axis=1)/2
        linear = np.column_stack((np.ones(len(ts)), ts))
        inverse = 1/radii
        q, _, rank, _ = np.linalg.lstsq(linear, inverse, rcond=None)
        if rank < 2 or not np.isfinite(q).all() or q[0] <= 0:
            return None
        fitted_inverse = linear@q
        c = q[1]/q[0]
        size_error = np.sqrt(np.mean((inverse-fitted_inverse)**2))/q[0]
        if (c >= -.08 or size_error > .025 or abs(c) < size_error*6
                or np.max(np.abs(inverse-fitted_inverse))/q[0] > .06):
            return None
        depth = fitted_inverse/q[0]
        offsets = positions-positions[-1]
        quadratic = np.column_stack((np.ones(len(ts)), ts, ts*ts))
        coeff_x = np.linalg.lstsq(linear, offsets[:, 0]*depth, rcond=None)[0]
        coeff_y = np.linalg.lstsq(quadratic, offsets[:, 1]*depth, rcond=None)[0]
        a, b = coeff_x
        d, e, f = coeff_y
        target = plane_y-positions[-1, 1]
        roots = np.roots((f, e-target*c, d-target)) if abs(f) > 1e-9 else (
            [(target-d)/(e-target*c)] if abs(e-target*c) > 1e-9 else [])
        times = [float(t.real) for t in roots if abs(t.imag) < 1e-6
            and 0 <= t.real*span <= min(500, span*4) and 1+c*t.real >= .2]
        if not times:
            return None
        future = min(times)
        denominator = 1+c*future
        fitted = np.column_stack(((linear@coeff_x)/depth, (quadratic@coeff_y)/depth))
        rx, ry = np.sqrt(np.mean((offsets-fitted)**2, axis=0))
        vx, vy = (b-a*c)/span, (e-d*c)/span
        future_vy = (e-d*c+2*f*future+c*f*future**2)/(span*denominator**2)
        if (math.hypot(vx, vy) < height*.00006
                or (abs(target-d) >= 1e-6 and (target-d)*future_vy <= 0)
                or math.hypot(vx/denominator**2, future_vy) > height*.008):
            return None
        dt = (self.samples[-1][0]-self.samples[-2][0])/1e6
        past = -dt/span
        expected = (vx/(1+c*past), (d-(d+e*past+f*past*past)/(1+c*past))/dt)
        if math.dist(self.velocity, expected) > max(height*.0002, math.hypot(*expected)*.65):
            return None
        uncertainty = max(3*height/1080, 2*math.hypot(rx, ry)*max((1+future)**2, 1/denominator))
        if max(rx, ry) > max(3, height*.006) or uncertainty > (zone[2]-zone[0])*.22:
            return None
        contact_x = positions[-1, 0]+(a+b*future)/denominator
        strike = zone[0]+uncertainty <= contact_x <= zone[2]-uncertainty
        return Prediction(self.last_ns+round(future*span*1e6), contact_x, plane_y,
            uncertainty, strike, (vx, vy), 'size + motion', -q[1]/(q[0]**2*span)*1000)

    def perspective_prediction(self, ts, positions, span, zone, plane_y, height, quadratic_error):
        """Fit projected motion with shared depth and vertical curvature.

        A ball approaching the camera need not have constant screen acceleration.
        This local projection model is accepted only when it fits the measured
        path, has a safe positive denominator through contact, and agrees with
        the most recent measured displacement. Curved paths can fall back to
        the quadratic fit. Neither fit estimates actual 3-D plate depth.
        """
        if len(ts) < 6 or span < 80:
            return None
        anchor = positions[-1]
        offsets = positions-anchor
        scale = max(1.0, float(np.ptp(offsets, axis=0).max()))
        offsets = offsets/scale
        design = np.zeros((len(ts)*2, 6))
        design[::2, 0] = design[1::2, 2] = 1
        design[::2, 1] = design[1::2, 3] = ts
        design[1::2, 4] = ts*ts
        design[::2, 5] = -ts*offsets[:, 0]
        design[1::2, 5] = -ts*offsets[:, 1]
        coefficients, _, rank, singular = np.linalg.lstsq(design, offsets.reshape(-1), rcond=None)
        if rank < 6 or singular[-1] <= singular[0]*1e-6 or not np.isfinite(coefficients).all():
            return None
        a, b, d, e, f, c = coefficients
        # Only use a measurable approach toward the camera, never a future pole.
        if c >= -.05:
            return None
        target = (plane_y-anchor[1])/scale
        roots = np.roots((f, e-target*c, d-target)) if abs(f) > 1e-9 else (
            [(target-d)/(e-target*c)] if abs(e-target*c) > 1e-9 else [])
        times = [float(t.real) for t in roots if abs(t.imag) < 1e-6
            and 0 <= t.real*span <= min(500, span*3) and 1+c*t.real >= .15]
        if not times:
            return None
        future = min(times)
        ttc = future*span
        denominator = 1+c*future
        if not 0 <= ttc <= min(500, span*3) or denominator < .15:
            return None
        fitted = np.column_stack(((a+b*ts)/(1+c*ts), (d+e*ts+f*ts*ts)/(1+c*ts)))
        rx, ry = scale*np.sqrt(np.mean((offsets-fitted)**2, axis=0))
        error = math.hypot(rx, ry)
        if max(rx, ry) > max(3, height*.006) or error > max(.75*height/1080, quadratic_error*1.25):
            return None
        vx, vy = scale*np.array((b-a*c, e-d*c))/span
        future_vy = scale*(e-d*c+2*f*future+c*f*future**2)/(span*denominator**2)
        vertical_distance = plane_y-(anchor[1]+scale*d)
        if (math.hypot(vx, vy) < height*.00006
                or (abs(vertical_distance) >= 1e-6 and vertical_distance*future_vy <= 0)
                or math.hypot(vx/denominator**2, future_vy) > height*.008):
            return None
        dt = (self.samples[-1][0]-self.samples[-2][0])/1e6
        past = -dt/span
        expected = (vx/(1+c*past), scale*(d-(d+e*past+f*past*past)/(1+c*past))/dt)
        if math.dist(self.velocity, expected) > max(height*.0002, math.hypot(*expected)*.65):
            return None
        uncertainty = max(3*height/1080, 2*error*max((1+future)**2, 1/denominator))
        if uncertainty > (zone[2]-zone[0])*.22:
            return None
        contact_x = anchor[0]+scale*(a+b*future)/denominator
        strike = zone[0]+uncertainty <= contact_x <= zone[2]-uncertainty
        return Prediction(self.last_ns+round(ttc*1e6), contact_x, plane_y, uncertainty, strike, (vx, vy), 'perspective')


@dataclass(frozen=True)
class Command:
    flags: int = 0
    action: int = 0
    wait_ms: int = 0


class SwingEngine:
    def __init__(self):
        self.action = 0
        self.pitch_spent = False
        self.lockout_until = 0
        self.clear_since = None
        self.pending = None
        self.pending_prediction_ns = None
        self.track = BallTrack()
        self.prediction = None
        self.last_frame_ns = None
        self.decision_ns = 0
        self.pci_resume_ns = 0
        self.neutral_frames = 1
        self.message = 'Auto Swing off'
        self.measured_this_frame = False
        self.repeated_this_frame = False
        self.track_gap_safe = False
        self.pci = PciController()

    def reset_epoch(self):
        # Session changes reset packet IDs, but never make a consumed pitch new.
        self.action = 0
        self.disarm('Settings updated - reacquiring pitch')

    def disarm(self, message):
        self.pci.clear()
        self.pending = None
        self.pending_prediction_ns = None
        self.clear_since = None
        self.track.clear()
        self.prediction = None
        self.last_frame_ns = None
        self.decision_ns = 0
        self.pci_resume_ns = 0
        self.measured_this_frame = False
        self.repeated_this_frame = False
        self.track_gap_safe = False
        self.neutral_frames = 1
        self.message = message

    def cancel_pending(self, message):
        self.pending = None
        self.pending_prediction_ns = None
        self.prediction = None
        # Sustain neutral cancellation across latest-frame coalescing before
        # PCI-only heartbeats resume. APSW v3 flags 1 cannot cancel a queued
        # button press. Never release the consumed-pitch lockout here.
        self.pci_resume_ns = self.decision_ns+100_000_000
        self.pci.clear()
        if not self.measured_this_frame:
            self.track.clear()
            self.track_gap_safe = False
        self.message = message
        return Command()

    def step(self, detections, labels, width, height, now_ns, settings, fresh=True, model_ready=True, decision_ns=None,
             new_frame=True):
        self.measured_this_frame = False
        self.repeated_this_frame = not new_frame
        self.track_gap_safe = False
        if not model_ready:
            self.disarm('Setup only - choose a trained ball model; no automatic swings')
            return Command()
        if settings.edit_box:
            self.disarm('Adjusting boxes - automatic swings paused')
            return Command()
        if settings.contact_enabled and (self.track.calibration is None or
                not self.track.calibration.matches(width,height,settings.focus_detection,settings.button,settings.contact_button_baseline)):
            self.disarm('Contact calibration missing or capture mode/swing button changed - recalibrate')
            return Command()
        preview_only = not settings.enabled
        # Latest-frame delivery can coalesce packets. Keep neutral sustained
        # through all idle/cancelled states; one cancel packet is not enough.
        idle = Command()
        if preview_only and self.pending:
            self.disarm('Auto Swing off - pending swing cancelled')
        if (not fresh or now_ns <= 0 or (self.last_frame_ns is not None
                and not 0 < now_ns-self.last_frame_ns <= MAX_FRAME_GAP_NS)):
            self.disarm('Capture delayed - waiting for fresh frames')
            return Command()
        self.last_frame_ns = now_ns
        # Measurements use capture time; an accepted Titan schedule runs in
        # real time even while a subsequent frame is being inferred.
        decision_ns = now_ns if decision_ns is None else max(now_ns, decision_ns)
        self.decision_ns = decision_ns
        candidates = []
        for d in detections:
            if (type(d.label) is int and 0 <= d.label < len(labels)
                    and labels[d.label].strip().casefold() in BALL_CLASSES
                    and math.isfinite(d.confidence) and d.confidence >= settings.confidence
                    and len(d.box) == 4 and all(math.isfinite(v) for v in d.box)
                    and 0 <= d.box[0] < d.box[2] <= width and 0 <= d.box[1] < d.box[3] <= height):
                candidates.append(d)
        release_window = pixel_roi(settings.pitch_box, width, height)
        release_candidates = [d for d in candidates if not settings.pitch_window or inside(center(d.box), release_window)]
        # A post-pitch result icon elsewhere on screen must not hold the next
        # pitch in cooldown. New tracks still have to start in the release ROI.
        if new_frame:
            self.clear_since = None if release_candidates else (self.clear_since if self.clear_since is not None else now_ns)
        if self.neutral_frames:
            self.neutral_frames -= 1
            self.message = 'Detection preview - Auto Swing off' if preview_only else 'Arming - waiting for a measured pitch'
            return Command()
        # Keep the same consumed ID alive while the receiver owns its first
        # accepted schedule. Heartbeats cannot create a second swing.
        if self.pending and decision_ns > self.pending[0]+settings.pulse_ms*1_000_000:
            self.pending = None
            self.track.clear()
        pulse_started = self.pending is not None and decision_ns >= self.pending[0]
        if self.pitch_spent and self.pending is None and not preview_only:
            self.prediction = None
            if now_ns >= self.lockout_until and self.clear_since is not None and now_ns-self.clear_since >= CLEAR_NS:
                self.pitch_spent = False
                self.track.clear()
                self.message = 'Ready - waiting for the next pitch'
                return idle
            else:
                self.message = 'Pitch consumed - waiting for cooldown and ball to clear'
                if not settings.pci_enabled or not self.track.confirmed:
                    return idle
        if not new_frame:
            # Keep the original measurement timestamps and contact evidence.
            # Repeats can carry an existing schedule/short PCI coast, never
            # create a new swing or renew the last observation's 75 ms lease.
            recent = (self.track.last_ns is not None and
                0 <= decision_ns-self.track.last_ns < MAX_FRAME_AGE_NS)
            self.track_gap_safe = recent and self.track.confirmed
            if pulse_started:
                self.prediction = None
                self.message = 'Swing pulse sent - waiting for pitch to clear'
                return Command(3, self.action, 0)
            if self.pending:
                if (recent and self.pending_prediction_ns is not None and
                        0 <= decision_ns-self.pending_prediction_ns < PENDING_DETECTION_GAP_NS):
                    return Command(3, self.action, max(0, min(750, round((self.pending[0]-now_ns)/1e6))))
                return self.cancel_pending('Swing cancelled - no new ball frame')
            if not recent and self.track.samples:
                self.track.clear()
                self.prediction = None
                self.message = 'Waiting for a new ball frame'
            return idle
        chosen = self.track.choose(candidates, width, height, now_ns, settings)
        if chosen is None:
            # Empty detector results can bridge an existing PCI track briefly.
            # Rejected/ambiguous candidates do not qualify. Never add invented
            # observations or create a swing prediction during this grace.
            self.track_gap_safe = (not candidates and self.track.confirmed and
                self.track.last_ns is not None and
                0 <= decision_ns-self.track.last_ns < MAX_FRAME_AGE_NS)
            if pulse_started:
                # Do not truncate a bounded button pulse just because the ball
                # has now passed the line or become occluded by the batter.
                # Disable/edit/stale/model checks above still cancel at once.
                self.prediction = None
                self.message = 'Swing pulse sent - waiting for pitch to clear'
                return Command(3, self.action, 0)
            if (self.pending and not candidates and self.track.last_ns is not None
                    and now_ns-self.track.last_ns <= PENDING_DETECTION_GAP_NS
                    and self.pending_prediction_ns is not None
                    and decision_ns-self.pending_prediction_ns <= PENDING_DETECTION_GAP_NS):
                # Continue only an already measured, queued action through one
                # brief detector miss. Never create or reschedule a swing here.
                due_ns, _ = self.pending
                self.message = 'Swing queued - brief detection gap'
                return Command(3, self.action, max(0, min(750, round((due_ns-now_ns)/1e6))))
            self.prediction = None
            if self.pending:
                return self.cancel_pending('Swing cancelled - ball track lost or ambiguous')
            if not self.track.confirmed or (self.track.last_ns is not None and now_ns-self.track.last_ns > 100_000_000):
                self.track.clear()
            self.message = ('Detection preview - waiting for ball; Auto Swing off' if preview_only
                else 'Waiting for ball' if not self.track.samples else 'Ball track uncertain - no swing')
            return idle
        self.track.observe(chosen, now_ns)
        self.measured_this_frame = True
        self.track.confirm(height)
        if not self.track.confirmed:
            self.prediction = None
            count = min(len(self.track.samples), CONFIRM_OBSERVATIONS)
            self.message = f'Confirming ball {count}/{CONFIRM_OBSERVATIONS} - waiting for consistent movement'
            return idle
        self.prediction = self.track.predict(width, height, settings)
        prediction = self.prediction
        contact_ready = self.track.ready_to_swing(prediction)
        if preview_only:
            self.message = ('Detection preview - contact estimate; Auto Swing off' if prediction is not None
                else 'Detection preview - tracking ball; Auto Swing off')
            return idle
        if self.pitch_spent and self.pending is None:
            self.message = ('Swing cancelled - cancelling queued output' if decision_ns < self.pci_resume_ns
                            else 'Swing already handled - tracking PCI')
            return idle
        if self.pending:
            due_ns, contact_ns = self.pending
            # Revalidate while waiting. Once the button deadline has passed,
            # let the receiver finish that same bounded pulse.
            before_swing = decision_ns < due_ns
            if before_swing:
                if prediction is None:
                    # A measured ball with one unusable fit is no worse than
                    # one missed detection. Retain only the existing schedule
                    # for at most 75 ms since its last valid measured estimate.
                    if (self.pending_prediction_ns is None or
                            decision_ns-self.pending_prediction_ns > PENDING_DETECTION_GAP_NS):
                        return self.cancel_pending('Swing cancelled - trajectory estimate lost')
                    self.message = 'Swing queued - brief trajectory gap'
                    return Command(3,self.action,max(0,min(750,round((due_ns-now_ns)/1e6))))
                if settings.strikes_only and not prediction.strike:
                    return self.cancel_pending('Swing cancelled - projected pitch outside zone')
                if abs(prediction.contact_ns-contact_ns) > 65_000_000:
                    return self.cancel_pending('Swing cancelled - contact estimate shifted')
                self.pending_prediction_ns = now_ns
            self.message = 'Swing queued' if before_swing else 'Swing pulse sent - waiting for pitch to clear'
            return Command(3, self.action, max(0, min(750, round((due_ns-now_ns)/1e6))))
        if prediction is None:
            self.message = 'Tracking ball - need a consistent trajectory'
            return idle
        if settings.strikes_only and not prediction.strike:
            self.message = 'Outside calibrated strike zone - holding swing'
            return idle
        if not contact_ready:
            self.message = 'Tracking break - waiting for a stable contact estimate'
            return idle
        due_ns = swing_deadline(prediction, settings)
        wait_ms = (due_ns-decision_ns)/1e6
        if wait_ms < -late_grace(settings) or prediction.contact_ns <= decision_ns:
            self.message = f'Pitch acquired {round(-wait_ms)} ms after requested swing - no swing'
            return idle
        if (due_ns-now_ns)/1e6 > MAX_SCHEDULE_MS:
            self.message = f'Tracking pitch - swing in {round(wait_ms)} ms'
            return idle
        if self.action >= 65535:
            self.disarm('Command limit reached - restart vision')
            return Command()
        self.action += 1
        self.pitch_spent = True
        due_ns = max(decision_ns, due_ns)
        self.lockout_until = due_ns+settings.cooldown_ms*1_000_000
        self.pending = (due_ns, prediction.contact_ns)
        self.pending_prediction_ns = now_ns
        self.message = (f'Late-track recovery - swinging {round(-wait_ms)} ms after requested timing'
            if wait_ms < -25 else f'Swing queued in {max(0, round(wait_ms))} ms')
        # The USB router subtracts capture-to-send age exactly once.
        return Command(3, self.action, max(0, round((due_ns-now_ns)/1e6)))


def encode(session, sequence, revision, flags, action=0, pulse_ms=350, button=1, wait_ms=0, pci=None, pci_ttl_ms=75, pci_snap=False):
    for value, low, high, name in ((session, 1, 0xffffffff, 'session'), (sequence, 1, 0xffffffff, 'sequence'),
            (revision, 1, 0xffffffff, 'revision'), (button, 1, 3, 'button'),
            (action, 0, 65535, 'action'), (wait_ms, 0, 750, 'wait')):
        if type(value) is not int or not low <= value <= high:
            raise ValueError(f'Invalid swing {name}')
    if type(flags) is not int or flags not in (0, 1, 3, 8):
        raise ValueError('Invalid swing flags')
    if flags == 3:
        if not action or type(pulse_ms) is not int or not 40 <= pulse_ms <= 600:
            raise ValueError('Swing action requires a bounded pulse and positive action ID')
    elif action or wait_ms:
        raise ValueError('Neutral/armed packets cannot carry an action or wait')
    if pci is not None and (flags not in (1, 3) or not isinstance(pci, tuple) or len(pci) != 2
            or any(type(v) is not int or not -100 <= v <= 100 for v in pci)
            or type(pci_ttl_ms) is not int or not 1 <= pci_ttl_ms <= 75):
        raise ValueError('PCI requires an armed packet and two bounded integer axes')
    if type(pci_snap) is not bool or (pci_snap and (pci is None or flags != 3)):
        raise ValueError('Snap PCI requires a scheduled swing action and valid axes')
    body = struct.pack('>4sBBHIIHHHIBBH', b'APSW', 3, flags, 36, session, sequence,
        action, pulse_ms if flags == 3 else 0, 150, revision, button, 0, wait_ms)
    body += bytes((3 if pci_snap else 1, pci[0]+100, pci[1]+100, pci_ttl_ms)) if pci is not None else bytes(4)
    return body+struct.pack('>H', sum(body))


def detection_region(settings, width, height):
    """A stable flight view covering both calibrated boxes with context.

    This is deliberately much wider than the tiny release/acquisition box.
    Never recenter on detections: model scale must not jump during a pitch.
    The optional crop needs validation for each model/camera combination.
    """
    if not settings.focus_detection:
        return (0, 0, width, height)
    boxes = (pixel_roi(settings.pitch_box, width, height),
             pixel_roi(settings.zone_box, width, height))
    left, top = min(b[0] for b in boxes), min(b[1] for b in boxes)
    right, bottom = max(b[2] for b in boxes), max(b[3] for b in boxes)
    w = min(width, max(width*.40, (right-left)*3))
    h = min(height, max(height*.60, (bottom-top)*2))
    x = max(0, min(width-w, (left+right-w)/2))
    y = max(0, min(height-h, (top+bottom-h)/2))
    # Tighten the contextual view by 10% per dimension around its existing
    # center, including when the original view was clamped to a frame edge.
    # Unusually large/separated setup boxes take priority over that reduction.
    smaller_w, smaller_h = max(w*.90, right-left), max(h*.90, bottom-top)
    x = max(0, min(width-smaller_w, max(right-smaller_w, min(left, x+(w-smaller_w)/2))))
    y = max(0, min(height-smaller_h, max(bottom-smaller_h, min(top, y+(h-smaller_h)/2))))
    w, h = smaller_w, smaller_h
    return (int(x), int(y), min(width, math.ceil(x+w)), min(height, math.ceil(y+h)))


def detect_frame(detector, frame, settings, track, full_frame=False):
    """One CUDA pass; restore original coordinates before any tracking/control."""
    height, width = frame.shape[:2]
    left, top, right, bottom = detection_region(settings, width, height)
    if (left, top, right, bottom) == (0, 0, width, height):
        return detector.detect(frame, settings)
    detected = detector.detect(frame[top:bottom, left:right], settings)
    return [Detection((d.box[0]+left, d.box[1]+top, d.box[2]+left, d.box[3]+top),
                      d.confidence, d.label) for d in detected]


def tracking_readout(engine, settings, model_ready, now_ns):
    """Measured overlay values; missing/stale estimates stay unavailable."""
    values = dict(state='Searching', center=None, radius_px=None, radius_rate_px_s=None, confidence=None,
        speed_px_s=None, contact_ms=None, swing_ms=None, contact_x=None, uncertainty_px=None, contact_time_error_ms=None)
    track = engine.track
    if not model_ready:
        values['state'] = 'Choose a ball model'
        return values
    if settings.edit_box:
        values['state'] = 'Adjusting boxes'
        return values
    if (engine.pitch_spent and engine.pending is None and settings.enabled and
            not (settings.pci_enabled and (engine.measured_this_frame or engine.repeated_this_frame) and track.confirmed)):
        values['state'] = 'Cooldown'
        return values
    if (not (engine.measured_this_frame or engine.repeated_this_frame) or track.last_ns is None
            or not 0 <= now_ns-track.last_ns < MAX_FRAME_AGE_NS):
        if engine.message.startswith('Capture delayed'):
            values['state'] = 'Waiting for fresh frames'
        elif track.samples:
            values['state'] = 'Detection gap'
        return values
    values['state'] = 'Tracking' if track.confirmed else f'Confirming {min(len(track.samples), CONFIRM_OBSERVATIONS)}/{CONFIRM_OBSERVATIONS}'
    left, top, right, bottom = track.box
    values.update(center=center(track.box), radius_px=((right-left)+(bottom-top))/4,
        confidence=track.confidence)
    if not track.confirmed:
        return values
    prediction = engine.prediction
    velocity = prediction.velocity if prediction is not None else track.velocity
    values['speed_px_s'] = math.hypot(*velocity)*1000
    if prediction is not None and prediction.contact_ns >= now_ns:
        values['state'] = 'Tracking - '+prediction.model
        values['radius_rate_px_s'] = prediction.radius_rate
        values['contact_time_error_ms'] = prediction.time_error_ms
        values.update(contact_ms=(prediction.contact_ns-now_ns)/1e6,
            contact_x=prediction.x, uncertainty_px=prediction.uncertainty)
        if (settings.enabled and (not engine.pitch_spent or engine.pending is not None)
                and (not settings.strikes_only or prediction.strike)):
            due_ns = (engine.pending[0] if engine.pending is not None else
                swing_deadline(prediction, settings))
            if due_ns-now_ns >= -late_grace(settings)*1_000_000:
                values['swing_ms'] = max(0, (due_ns-now_ns)/1e6)
    if engine.repeated_this_frame:
        values['state'] = 'Repeated frame - last measurement'
    return values


def readout_lines(values):
    """Use explicit units instead of undocumented third-party abbreviations."""
    def value(key, digits=0):
        return '--' if values[key] is None else f'{values[key]:.{digits}f}'
    position = values['center']
    xy = '--, --' if position is None else f'{position[0]:.0f}, {position[1]:.0f}'
    confidence = '--' if values['confidence'] is None else f"{100*values['confidence']:.0f}"
    contact_label = 'Reference in (video)' if values.get('contact_time_error_ms') is not None else 'Contact in'
    lines = [values['state'], f'Center: {xy} px  |  Confidence: {confidence}%',
        f"Radius: {value('radius_px', 1)} px  |  Growth: {value('radius_rate_px_s', 1)} px/s",
        f"Speed: {value('speed_px_s')} px/s",
        f"{contact_label}: {value('contact_ms')} ms  |  Swing in: {value('swing_ms')} ms",
        f"Contact X: {value('contact_x')} px  |  +/- {value('uncertainty_px', 1)} px"]
    if values.get('contact_time_error_ms') is not None:
        lines.append(f"Timing uncertainty: +/- {value('contact_time_error_ms',1)} ms")
    return lines


def draw_readout(preview, lines, settings):
    height, width = preview.shape[:2]
    scale = max(.36, min(.8, height/1080*.60))
    font = cv2.FONT_HERSHEY_SIMPLEX
    text_width = max(cv2.getTextSize(line, font, scale, 1)[0][0] for line in lines)
    scale *= min(1, max(1, width-32)/(text_width+1))
    text_width = max(cv2.getTextSize(line, font, scale, 1)[0][0] for line in lines)
    line_height = max(14, round(30*scale/.60))
    panel_w, panel_h = text_width+24, len(lines)*line_height+12
    # Prefer the upper-right corner, but avoid covering either calibrated box.
    top = min(66, max(0, height-panel_h-8))
    zones = [pixel_roi(settings.strike_box or settings.zone_box, width, height)]
    if settings.pitch_window:
        zones.append(pixel_roi(settings.pitch_box, width, height))
    def overlap(left):
        return sum(max(0, min(left+panel_w, r)-max(left, l))*
            max(0, min(top+panel_h, b)-max(top, t)) for l,t,r,b in zones)
    left = min((max(0, width-panel_w-8), 8), key=overlap)
    right, bottom = min(width, left+panel_w), min(height, top+panel_h)
    area = preview[top:bottom, left:right]
    if area.size:
        cv2.addWeighted(area, .25, np.full_like(area, (31,27,22)), .75, 0, dst=area)
    for index, line in enumerate(lines):
        color = (245,225,140) if index == 0 else (235,235,235)
        cv2.putText(preview, line, (left+10, top+(index+1)*line_height), font,
            scale, color, 1, cv2.LINE_AA)


def preview_frame(frame, engine, settings, model_ready, now_ns=None, zone_status=None):
    preview = frame.copy()
    height, width = preview.shape[:2]
    if now_ns is None:
        now_ns = engine.last_frame_ns or 0
    values = tracking_readout(engine, settings, model_ready, now_ns)
    if settings.focus_detection:
        left, top, right, bottom = detection_region(settings, width, height)
        cv2.rectangle(preview, (left, top), (right-1, bottom-1), (115, 130, 115), 1)
        cv2.putText(preview, 'Ball detection area', (left+5, max(15, top-5)),
                    cv2.FONT_HERSHEY_SIMPLEX, .42, (150, 180, 150), 1, cv2.LINE_AA)
    visible_zone = settings.strike_box or settings.zone_box
    zone_label = zone_status or 'Strike zone'
    if settings.strike_box is not None:
        zone_label += ' (+20%)'
    for key, box, color, label in ((1, settings.pitch_box, (65, 200, 255), 'Pitch acquisition'),
                                 (2, visible_zone, (235, 220, 70), zone_label)):
        if key == 1 and not settings.pitch_window:
            continue
        left, top, right, bottom = map(round, pixel_roi(box, width, height))
        cv2.rectangle(preview, (left, top), (right, bottom), color, 3 if settings.edit_box == key else 1)
        cv2.putText(preview, label+(' - editing' if settings.edit_box == key else ''),
            (left, max(15, top-6)), cv2.FONT_HERSHEY_SIMPLEX, .48, color, 1, cv2.LINE_AA)
    zone = pixel_roi(visible_zone, width, height)
    motion = (vertical_motion(engine.track.samples, height)
              if values['center'] is not None and engine.track.confirmed else None)
    draw_vertical_motion(preview, zone, motion)
    if engine.pci.target is not None:
        px, py = map(round, engine.pci.target)
        cv2.drawMarker(preview, (px, py), (220, 90, 255), cv2.MARKER_CROSS, 18, 2)
        cv2.putText(preview, 'PCI target - '+engine.pci.response,
            (max(0, min(width-150, px+12)), max(15, py-10)),
            cv2.FONT_HERSHEY_SIMPLEX, .42, (220, 90, 255), 1, cv2.LINE_AA)
    plane_y = round((zone[1]+zone[3])/2)
    if not settings.contact_enabled:
        cv2.line(preview, (round(zone[0]), plane_y), (round(zone[2]), plane_y), (235, 220, 70), 1)
    if engine.track.box is not None and model_ready:
        left, top, right, bottom = map(round, engine.track.box)
        current = values['center'] is not None
        color = (245,245,245) if current and engine.track.confirmed else (65,200,255) if current else (125,125,125)
        cv2.rectangle(preview, (left, top), (right, bottom), color, 2)
        samples = list(engine.track.samples)
        for index, b in enumerate(samples):
            weight = index/max(1, len(samples)-1)
            trail_color = (round(235*(1-weight)+80*weight), 200, round(80*(1-weight)+245*weight)) if current else (110,110,110)
            if index:
                a = samples[index-1]
                cv2.line(preview, (round(a[1]), round(a[2])), (round(b[1]), round(b[2])), trail_color, 1)
            cv2.circle(preview, (round(b[1]), round(b[2])), 3, trail_color, -1)
    if values['contact_ms'] is not None:
        p = engine.prediction
        color = (65, 220, 100) if p.strike else (70, 70, 245)
        if 0 <= p.x < width:
            cv2.circle(preview, (round(p.x), round(p.plane_y)), 6, color, 2)
            cv2.line(preview, (round(p.x-p.uncertainty), round(p.plane_y)),
                (round(p.x+p.uncertainty), round(p.plane_y)), color, 2)
            cv2.putText(preview, 'Estimated contact', (max(0, min(width-145, round(p.x)+10)), max(15, round(p.plane_y)-10)),
                cv2.FONT_HERSHEY_SIMPLEX, .42, color, 1, cv2.LINE_AA)
    cv2.rectangle(preview, (0, 0), (width, 56), (31, 27, 22), -1)
    cv2.putText(preview, engine.message, (12, 22), cv2.FONT_HERSHEY_SIMPLEX, .55, (240, 240, 240), 1, cv2.LINE_AA)
    mode = 'CUDA ball model' if model_ready else 'No ball model - setup preview only'
    timing_mode = 'Timing baseline (unverified)' if settings.contact_button_baseline else 'Calibrated contact size'
    timing_label = (f'{timing_mode} | Adjustment {settings.contact_timing_ms:+d} ms'
                    if settings.contact_enabled else f'Timing {settings.timing_ms:+d} ms | Button-to-contact lead {settings.lead_ms} ms')
    if settings.contact_enabled and engine.track.calibration:
        cal = engine.track.calibration
        timing_label += f' | Reference {cal.radius:.1f} px | Button + capture {cal.command_to_contact_ms:.0f} ms'
        if cal.pci_radius is not None:
            timing_label += f' | PCI placement ref {cal.pci_radius:.1f} px'
    cv2.putText(preview, f'{mode} | {timing_label}',
        (12, 44), cv2.FONT_HERSHEY_SIMPLEX, .45, (185, 200, 218), 1, cv2.LINE_AA)
    draw_readout(preview, readout_lines(values), settings)
    return preview


_detector = None
_settings = Settings()
_engine = SwingEngine()
_session = _sequence = 0
_model = ''
_old_threads = None
_last_message = ''
_diagnostics = None
_zone = AutoStrikeZone()
_frames = DistinctFrames()


def configure(settings):
    global _detector, _settings, _engine, _session, _sequence, _model, _old_threads, _last_message, _diagnostics
    close()
    _settings = Settings.read(settings)
    _zone.clear()
    _model = settings.get('swing_model', '')
    if not isinstance(_model, str):
        raise ValueError('swing_model must be an Apollo model manifest path')
    _old_threads = cv2.getNumThreads()
    cv2.setNumThreads(2)
    try:
        if _model:
            _detector = Detector(_model)
            if not supported_model(_detector.labels, _detector.allowed):
                raise ValueError('Choose a ball/baseball model with only ball classes selected as targets')
    except Exception:
        close()
        raise
    _engine = SwingEngine()
    try:
        if _settings.contact_enabled:
            if not _settings.contact_profile or not _model:
                raise ValueError('Load a reviewed contact calibration before enabling contact-size timing')
            _engine.track.calibration = ContactCalibration.load(_settings.contact_profile, _model)
    except Exception:
        close()
        raise
    _session, _sequence = secrets.randbelow(0xffffffff)+1, 0
    _last_message = ''
    _diagnostics = SwingDiagnostics()
    print('Auto Swing: CUDA ball detector ready' if _detector else 'Auto Swing: setup preview only; choose a trained ball model for detection')


def update_settings(settings):
    global _settings, _session, _sequence
    if settings.get('swing_model', '') != _model:
        raise ValueError('Stop vision before changing the Auto Swing model')
    updated = Settings.read(settings)
    calibration = (ContactCalibration.load(updated.contact_profile, _model) if updated.contact_enabled else None)
    edit_changed = updated.edit_box != _settings.edit_box
    if (updated.auto_zone != _settings.auto_zone or updated.zone_box != _settings.zone_box or
            (edit_changed and 2 in (updated.edit_box, _settings.edit_box))):
        _zone.clear()
    elif edit_changed:
        _zone.reset_confirmation()
    if updated != _settings:
        _frames.clear()
        _engine.reset_epoch()
        _session, _sequence = secrets.randbelow(0xffffffff)+1, 0
    _settings = updated
    _engine.track.calibration = calibration


def process(frame, context):
    global _sequence, _last_message
    captured_ns = context.captured_ns
    processed_ns = time.perf_counter_ns()
    fresh = captured_ns > 0 and 0 <= processed_ns-captured_ns < MAX_FRAME_AGE_NS
    effective = _settings
    zone_status = None
    if _settings.auto_zone:
        # Look only at raw capture, never at Apollo's cyan preview overlay.
        # A measured candidate and any receiver-owned pulse freeze geometry.
        busy = (_engine.pending is not None or (_engine.track.last_ns is not None and
                0 <= captured_ns-_engine.track.last_ns < 350_000_000))
        if _zone.update(frame,captured_ns,_settings.zone_box,busy=busy,fresh=fresh,editing=bool(_settings.edit_box)):
            _frames.clear()
            _engine.disarm('Strike zone aligned - waiting for next pitch')
            print('Auto Swing: game strike zone aligned '+str(tuple(round(v,4) for v in _zone.box)))
        zone_status = _zone.status
        if _zone.box is None:
            effective = replace(_settings,enabled=False)
        else:
            # Expand swing acceptance once from the measured HUD rectangle.
            # PCI retains the actual game dimensions and centered alignment.
            effective = replace(_settings,zone_box=_zone.box,
                                strike_box=expanded_strike_box(_zone.box))
    detections = []
    new_frame = True
    if _detector is not None and fresh and not effective.edit_box:
        height, width = frame.shape[:2]
        new_frame = _frames.take(frame, detection_region(effective, width, height))
        if new_frame:
            detections = detect_frame(_detector, frame, effective, _engine.track, _engine.pitch_spent)
    else:
        _frames.clear()
    # Check again after inference; a fresh input can become stale during GPU work.
    processed_ns = time.perf_counter_ns()
    fresh = captured_ns > 0 and 0 <= processed_ns-captured_ns < MAX_FRAME_AGE_NS
    height, width = frame.shape[:2]
    command = _engine.step(detections, _detector.labels if _detector else [], width, height,
        captured_ns, effective, fresh, _detector is not None, decision_ns=processed_ns, new_frame=new_frame)
    pci = _engine.pci.step(_engine, effective, width, height, processed_ns, fresh)
    if effective.pci_snap and command.flags != 3:
        pci = None  # A forecast alone never takes control of the player's stick.
    if _settings.auto_zone and not _settings.edit_box and _zone.box is None:
        _engine.message = "Waiting for game's strike-zone rectangle - automatic output paused"
    if _engine.message != _last_message:
        print('Auto Swing: '+_engine.message)
        _last_message = _engine.message
    _sequence += 1
    feedback = encode(_session, _sequence, _settings.revision, command.flags or (1 if pci is not None else 0), command.action,
        _settings.pulse_ms, _settings.button, command.wait_ms, pci, _engine.pci.lease_ms,
        pci_snap=effective.pci_snap and pci is not None)
    if _diagnostics is not None:
        _diagnostics.offer(frame, context, effective, _engine, detections, feedback)
    preview = (preview_frame(frame, _engine, effective, _detector is not None, processed_ns,zone_status)
               if getattr(context, 'preview_requested', True) else None)
    return Result(preview=preview, feedback=feedback)


def close():
    global _detector, _old_threads, _diagnostics
    if _diagnostics is not None:
        _diagnostics.close()
        _diagnostics = None
    _detector = None
    _engine.disarm('Auto Swing stopped')
    _zone.clear()
    _frames.clear()
    if _old_threads is not None:
        cv2.setNumThreads(_old_threads)
        _old_threads = None
