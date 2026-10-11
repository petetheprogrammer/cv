"""Build a contact profile from explicitly reviewed diagnostic pitch frames.

Usage: ApolloPython/python.exe tools/cv/calibrate_swing_contact.py review.json output.json
Review input supplies model, camera, resolution, vision_log, button_log and
samples: pitch_id, press_ns, contact_sequence, last_ball_sequence, timing,
contact_uncertainty_ms, reviewed. No 'last detected frame = contact' inference.
"""
import json
import math
from pathlib import Path
import sys

import numpy as np

ROOT = next(p for p in Path(__file__).resolve().parents if (p/'scripts/cv/swing_contact.py').is_file())
sys.path.insert(0, str(ROOT/'scripts/cv'))
from swing_contact import ContactCalibration, model_fingerprint


def measure_reference(rows, item):
    contact = rows[item['contact_sequence']]
    last = rows[item['last_ball_sequence']]
    stamp = contact['captured_ns']
    if item.get('reviewed') is not True or item.get('timing') not in ('Good','Perfect'):
        raise ValueError('Only visually reviewed Good/Perfect pitches can calibrate contact')
    time_error = float(item['contact_uncertainty_ms'])
    if not 0 < time_error <= 25:
        raise ValueError('Contact frame must be identified within 25 ms')
    if not 0 <= stamp-last['captured_ns'] <= 40_000_000 or not last['measured'] or not last['confirmed']:
        raise ValueError('Need a confirmed incoming-ball measurement within 40 ms of contact')
    points = [(s,wh) for s,wh in zip(last['samples'],last['sizes']) if 0 <= stamp-s[0] <= 180_000_000]
    if len(points) < 5 or points[-1][0][0]-points[0][0][0] < 65_000_000:
        raise ValueError('Not enough measured size history near contact')
    times = np.array([(s[0]-stamp)/1e6 for s,_ in points])
    sizes = np.asarray([wh for _,wh in points], dtype=float)
    if (not np.isfinite(sizes).all() or sizes.min()<2 or
            np.max(sizes.max(axis=1)/sizes.min(axis=1))>1.6 or np.any(np.diff(times)<=0) or np.max(np.diff(times))>75):
        raise ValueError('Near-contact boxes are distorted or have a detection gap')
    inverse = 2/sizes.mean(axis=1)
    design = np.column_stack((np.ones(len(times)),times))
    q = np.linalg.lstsq(design,inverse,rcond=None)[0]
    residual = inverse-design@q
    if q[0]<=0 or q[1]>=0 or np.sqrt(np.mean(residual**2))/q[0]>.05:
        raise ValueError('Near-contact ball size does not show coherent growth')
    variance = float(residual@residual)/max(1,len(times)-2)
    error = math.sqrt(max(0,variance*float(np.linalg.inv(design.T@design)[0,0])))
    error = math.hypot(error,abs(q[1])*time_error)/q[0]**2
    return dict(pitch_id=item['pitch_id'], reviewed=True, timing=item['timing'],
                radius_px=1/float(q[0]), radius_uncertainty_px=error,
                command_to_contact_ms=(stamp-item['press_ns'])/1e6,
                contact_sequence=item['contact_sequence'],last_ball_sequence=item['last_ball_sequence'],
                press_ns=item['press_ns'],contact_ns=stamp,contact_uncertainty_ms=time_error)


def build(review_path, output):
    review = json.loads(Path(review_path).read_text(encoding='utf-8-sig'))
    rows = {r['sequence']:r for r in (json.loads(line) for line in Path(review['vision_log']).open())}
    buttons = [json.loads(line) for line in Path(review['button_log']).open()]
    presses = {r['observed_ns'] for r in buttons if r['face_buttons']==review['button_mask']}
    if any(s['press_ns'] not in presses for s in review['samples']):
        raise ValueError('A calibration press is missing from the native input log')
    samples = [measure_reference(rows,s) for s in review['samples']]
    focus = rows[review['samples'][0]['last_ball_sequence']]['settings']['focus_detection']
    button = rows[review['samples'][0]['last_ball_sequence']]['settings']['button']
    if review['button_mask'] != {1:1,2:4,3:2}[button]:
        raise ValueError('Recorded physical button does not match the configured swing button')
    if any(rows[s['last_ball_sequence']]['settings']['focus_detection']!=focus for s in review['samples']):
        raise ValueError('Detection mode changed during calibration')
    profile = dict(schema='apollo.swing-contact/1',camera=review['camera'],resolution=review['resolution'],
                   model_sha256=model_fingerprint(review['model']),focus_detection=focus,button=button,samples=samples,
                   source_review=str(Path(review_path).resolve()),
                   note='Combined native button-to-captured-contact interval; do not add separate capture delay.')
    target=Path(output)
    target.parent.mkdir(parents=True,exist_ok=True)
    temporary=target.with_name(target.name+'.pending')
    if target.exists() or temporary.exists():raise ValueError('Choose a new profile filename')
    temporary.write_text(json.dumps(profile,indent=2),encoding='utf-8')
    try:
        calibration=ContactCalibration.load(temporary,review['model'])
        temporary.rename(target)
    except Exception:
        temporary.unlink(missing_ok=True)
        raise
    return calibration


def main():
    if len(sys.argv)!=3:raise SystemExit(__doc__)
    print(build(sys.argv[1],sys.argv[2]))

if __name__=='__main__': main()
