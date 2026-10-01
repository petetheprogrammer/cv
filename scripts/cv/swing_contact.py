"""Calibrated ball-size contact clock, in capture-arrival image timestamps.

Camera, detector and capture mode are part of the calibration. Size is a box
proxy, not physical radius. This module never infers contact from disappearance.
"""
from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import statistics

import numpy as np


def model_fingerprint(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


@dataclass(frozen=True)
class ContactCalibration:
    radius: float
    spread: float
    width: int
    height: int
    model_hash: str
    focus: bool
    camera: str
    count: int
    command_to_contact_ms: float
    button: int = 1
    pci_radius: float | None = None

    @classmethod
    def load(cls, path, model_path):
        source = Path(path)
        if source.stat().st_size > 256_000:
            raise ValueError('Contact calibration file is too large')
        value = json.loads(source.read_text(encoding='utf-8-sig'))
        if value.get('schema') != 'apollo.swing-contact/1':
            raise ValueError('Choose an Apollo contact-size calibration')
        dimensions = value.get('resolution')
        if (not isinstance(dimensions, list) or len(dimensions) != 2 or
                any(type(n) is not int or not 240 <= n <= 7680 for n in dimensions)):
            raise ValueError('Contact calibration resolution is invalid')
        if value.get('model_sha256') != model_fingerprint(model_path):
            raise ValueError('Contact calibration belongs to a different ball model; recalibrate')
        if type(value.get('button')) is not int or value['button'] not in (1,2,3):
            raise ValueError('Contact calibration needs its swing button')
        if type(value.get('focus_detection')) is not bool or not isinstance(value.get('camera'), str) or not value['camera'].strip():
            raise ValueError('Contact calibration needs its camera and detection mode')
        samples = value.get('samples')
        if not isinstance(samples, list) or not 3 <= len(samples) <= 100:
            raise ValueError('Contact calibration needs at least three reviewed pitches')
        ids, radii, errors, delays = [], [], [], []
        for sample in samples:
            if not isinstance(sample, dict) or not isinstance(sample.get('pitch_id'), str) or not sample['pitch_id']:
                raise ValueError('Each contact reference needs a pitch ID')
            if sample.get('reviewed') is not True:
                raise ValueError('Contact reference has not been visually reviewed')
            r, error = sample.get('radius_px'), sample.get('radius_uncertainty_px')
            if (type(r) not in (int, float) or not math.isfinite(r) or not 2 <= r <= dimensions[1]*.1 or
                    type(error) not in (int, float) or not math.isfinite(error) or not 0 <= error <= r*.1):
                raise ValueError('Contact radius is missing or too uncertain')
            ids.append(sample['pitch_id']); radii.append(r); errors.append(error)
            delay = sample.get('command_to_contact_ms')
            if type(delay) not in (int,float) or not math.isfinite(delay) or not 40 <= delay <= 1000:
                raise ValueError('Each pitch needs its measured button-to-captured-contact interval')
            delays.append(delay)
        radius = statistics.median(radii)
        if len(set(ids)) != len(ids) or max(abs(r-radius) for r in radii) > radius*.1:
            raise ValueError('Use distinct pitches with consistent contact sizes (within 10%)')
        spread = max(max(errors), statistics.pstdev(radii), .15)
        delay = statistics.median(delays)
        if max(abs(d-delay) for d in delays) > 50:
            raise ValueError('Calibration button-to-contact intervals disagree by more than 50 ms')
        pci_radius = None
        plane = value.get('pci_plane')
        if plane is not None:
            if (not isinstance(plane, dict) or plane.get('reviewed') is not True or
                    type(plane.get('sample_count')) is not int or plane['sample_count'] < 6 or
                    type(plane.get('validation_count')) is not int or plane['validation_count'] < 3):
                raise ValueError('PCI placement reference needs reviewed calibration and held-out pitches')
            pci_radius = plane.get('radius_px')
            if (type(pci_radius) not in (int,float) or not math.isfinite(pci_radius) or
                    not radius*.75 <= pci_radius <= radius*1.5):
                raise ValueError('PCI placement radius is outside the calibrated view')
        return cls(radius, spread, *dimensions, value['model_sha256'], value['focus_detection'],
                   value['camera'].strip(), len(samples), delay, value['button'], pci_radius)

    def matches(self, width, height, focus, button=1, allow_button_baseline=False):
        # Borrowing timing never relabels the source measurement or relaxes
        # camera-resolution/detection-mode compatibility.
        return ((width, height, focus) == (self.width, self.height, self.focus)
                and (button == self.button or (allow_button_baseline and button in (1,2,3))))


@dataclass(frozen=True)
class ContactFit:
    end_ns: int
    span_ms: float
    contact_ns: int
    anchor: tuple
    c: float
    cx: tuple
    cy: tuple
    residual: float
    height: int
    time_error_ms: float
    radius_rate: float
    velocity: tuple

    def radius_at(self, reference_radius, target_ns):
        """Apparent ball radius at a projection time on the measured size clock."""
        if not math.isfinite(reference_radius) or reference_radius <= 0:
            return None
        horizon = (target_ns-self.end_ns)/1e6
        if not 0 <= horizon <= min(500,self.span_ms*4):
            return None
        reference_t = (self.contact_ns-self.end_ns)/1e6/self.span_ms
        target_t = horizon/self.span_ms
        reference_depth,depth = 1+self.c*reference_t,1+self.c*target_t
        if not math.isfinite(depth) or depth < .2 or reference_depth <= 0:
            return None
        radius = reference_radius*reference_depth/depth
        return radius if math.isfinite(radius) and radius > 0 else None

    def time_at_radius(self, reference_radius, target_radius):
        """Depth reference on this measured approach, independent of swing time.

        The ball's image location at bat contact is not necessarily its location
        in the game's strike-zone coordinate plane. A separately reviewed PCI
        radius identifies that plane. Slower balls take longer to reach it; this
        is neither a constant screen offset nor an extra button delay.
        """
        if (not all(math.isfinite(v) for v in (reference_radius,target_radius)) or
                min(reference_radius,target_radius) <= 0 or self.c >= 0 or
                not reference_radius*.75 <= target_radius <= reference_radius*1.5):
            return None
        reference_t = (self.contact_ns-self.end_ns)/1e6/self.span_ms
        target_t = ((1+self.c*reference_t)*reference_radius/target_radius-1)/self.c
        horizon = target_t*self.span_ms
        if not 0 <= horizon <= min(500,self.span_ms*4):
            return None
        return self.end_ns+round(horizon*1e6)

    def project(self, target_ns):
        horizon = (target_ns-self.end_ns)/1e6
        if not 0 <= horizon <= min(500, self.span_ms*4):
            return None
        t = horizon/self.span_ms
        denominator = 1+self.c*t
        if denominator < .2:
            return None
        a,b,g = self.cx; d,e,f = self.cy
        x = self.anchor[0]+(a+b*t+g*t*t)/denominator
        y = self.anchor[1]+(d+e*t+f*t*t)/denominator
        vx = (b-a*self.c+2*g*t+self.c*g*t*t)/(self.span_ms*denominator**2)
        vy = (e-d*self.c+2*f*t+self.c*f*t*t)/(self.span_ms*denominator**2)
        uncertainty = max(3*self.height/1080, 2*self.residual*max((1+t)**2, 1/denominator))
        if (not all(math.isfinite(v) for v in (x,y,vx,vy,uncertainty)) or
                math.hypot(vx,vy) > self.height*.008 or uncertainty > self.height*.035):
            return None
        return (x,y,uncertainty)


def fit_contact(samples, sizes, calibration, height):
    """One clock from coherent inverse-radius growth, then X/Y at that clock.

    No screen-line crossing and no position-only fallback in calibrated mode.
    Short/noisy tracks remain unavailable instead of moving the contact horizon.
    """
    if len(samples) < 6 or len(samples) != len(sizes):
        return None
    end = samples[-1][0]
    indices = [i for i,s in enumerate(samples) if 0 <= end-s[0] <= 240_000_000]
    recent = [samples[i] for i in indices]
    if len(recent) < 6 or any(not 0 < b[0]-a[0] <= 75_000_000 for a,b in zip(recent,recent[1:])):
        return None
    span = (end-recent[0][0])/1e6
    if span < 70:
        return None
    dimensions = np.asarray([sizes[i] for i in indices], dtype=float)
    positions = np.asarray([s[1:] for s in recent], dtype=float)
    if (not np.isfinite(dimensions).all() or not np.isfinite(positions).all() or
            dimensions.min() < 2 or np.max(dimensions.max(axis=1)/dimensions.min(axis=1)) > 1.6):
        return None
    ts = np.array([(s[0]-end)/1e6/span for s in recent])
    linear = np.column_stack((np.ones(len(ts)), ts))
    inverse = 2/dimensions.mean(axis=1)
    q, _, rank, _ = np.linalg.lstsq(linear, inverse, rcond=None)
    if rank < 2 or not np.isfinite(q).all() or q[0] <= 0 or q[1] >= 0:
        return None
    residuals = inverse-linear@q
    relative_error = np.sqrt(np.mean(residuals**2))/q[0]
    c = q[1]/q[0]
    if c >= -.06 or relative_error > .025 or abs(c) < relative_error*6 or np.max(abs(residuals))/q[0] > .06:
        return None
    target = 1/calibration.radius
    future = (target-q[0])/q[1]
    if not 0 <= future*span <= min(500, span*4) or 1+c*future < .2:
        return None
    # Include both fit uncertainty and variation among reviewed contact radii.
    variance = float(residuals@residuals)/max(1,len(ts)-2)
    basis = np.array((1,future))
    inverse_error = math.sqrt(max(0, variance*float(basis@np.linalg.inv(linear.T@linear)@basis)))
    reference_error = calibration.spread/calibration.radius**2
    time_error = math.hypot(inverse_error,reference_error)/abs(q[1])*span
    if time_error > 30:
        return None
    depth = (linear@q)/q[0]
    offsets = positions-positions[-1]
    quadratic = np.column_stack((np.ones(len(ts)), ts, ts*ts))
    # Correct perspective first, then fit measured acceleration on BOTH axes.
    # A linear X numerator systematically under-predicts sideways break. This
    # shares the existing size clock; pitch names and per-pitch offsets are not
    # inputs. Solve the two coordinates together with the same time basis.
    coefficients = np.linalg.lstsq(quadratic, offsets*depth[:,None], rcond=None)[0]
    cx,cy = coefficients.T
    fitted = (quadratic@coefficients)/depth[:,None]
    rms = math.sqrt(float(np.mean(np.sum((offsets-fitted)**2,axis=1))))
    if rms > max(2,height*.004):
        return None
    a,b,g = cx;d,e,f = cy
    fit = ContactFit(end, span, end+round(future*span*1e6), tuple(positions[-1]), c,
                     tuple(cx), tuple(cy), rms, height, time_error,
                     -q[1]/(q[0]**2*span)*1000, ((b-a*c)/span,(e-d*c)/span))
    return fit if fit.project(fit.contact_ns) is not None else None
