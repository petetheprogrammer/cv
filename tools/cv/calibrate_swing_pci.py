"""Fit a PCI placement depth from reviewed game feedback; no controller output.

Usage: ApolloPython/python.exe tools/cv/calibrate_swing_pci.py review.json output.json
The input supplies contact_profile, model, camera and samples. Each sample has
pitch_id, vision_log, decision_sequence (before the native swing press),
feedback_sequence, target_px (game placement mapped to full capture coordinates),
reviewed: true, and split: calibrate or validate. Keep independent pitches for
validation. The original button timing profile is retained unchanged.
"""
import json
import math
from pathlib import Path
import sys
import numpy as np

ROOT = next(p for p in Path(__file__).resolve().parents if (p/'scripts/cv/swing_contact.py').is_file())
sys.path.insert(0,str(ROOT/'scripts/cv'))
from swing_contact import ContactCalibration, fit_contact


def location(fit, reference, radius):
    stamp=fit.time_at_radius(reference,radius)
    return fit.project(stamp) if stamp is not None else None


def build(review_path, output):
    review=json.loads(Path(review_path).read_text(encoding='utf-8-sig'))
    cal=ContactCalibration.load(review['contact_profile'],review['model'])
    if not isinstance(review.get('camera'),str) or not review['camera'].strip():
        raise ValueError('Identify the camera/hitter used for PCI calibration')
    cache={}; groups={'calibrate':[],'validate':[]}; ids=set(); frames=set()
    for item in review['samples']:
        key=(item['vision_log'],item['pitch_id'])
        frame_key=(item['vision_log'],item['decision_sequence'])
        if item.get('reviewed') is not True or key in ids or frame_key in frames or item.get('split') not in groups:
            raise ValueError('Use distinct reviewed pitches and explicit calibration/validation splits')
        ids.add(key);frames.add(frame_key)
        if item['vision_log'] not in cache:
            cache[item['vision_log']]={r['sequence']:r for line in Path(item['vision_log']).open(encoding='utf-8')
                                      if (r:=json.loads(line))}
        rows=cache[item['vision_log']]; row=rows[item['decision_sequence']]
        feedback=rows[item['feedback_sequence']]
        target=item['target_px']
        if (not isinstance(target,list) or len(target)!=2 or any(type(v) not in (int,float) or not math.isfinite(v) for v in target) or
                not 0<=target[0]<cal.width or not 0<=target[1]<cal.height or
                feedback['captured_ns']<=row['captured_ns']):
            raise ValueError('Review a valid later game feedback frame and its full-frame target')
        if not cal.matches(row['width'],row['height'],row['settings']['focus_detection'],row['settings']['button']):
            raise ValueError('Capture/detection mode differs from the contact calibration')
        if row.get('contact_calibration',{}).get('model_hash')!=cal.model_hash or not row['measured'] or not row['confirmed']:
            raise ValueError('Need a confirmed measurement from the calibrated model')
        fit=fit_contact(row['samples'],row['sizes'],cal,cal.height)
        if fit is None:
            raise ValueError('A reviewed decision frame lacks a usable fit')
        prior=fit.project(row['pci_projection_ns']) if row.get('pci_projection_ns') is not None else None
        if prior is None:
            raise ValueError('Need the recorded PCI target time for comparison')
        groups[item['split']].append((fit,np.array(target),math.dist(prior[:2],target)))
    if len(groups['calibrate'])<6 or len(groups['validate'])<3:
        raise ValueError('Use at least six calibration pitches and three held-out pitches')
    targets=np.array([v[1] for v in groups['calibrate']])
    if np.ptp(targets[:,0])<cal.width*.025 or np.ptp(targets[:,1])<cal.height*.08:
        raise ValueError('Include pitches at different heights and horizontal locations')
    # Only one shared depth is fitted. Never fit a per-pitch or X/Y offset.
    best=None
    for radius in np.linspace(cal.radius*.75,cal.radius*1.5,401):
        points=[location(f,cal.radius,radius) for f,_,_ in groups['calibrate']]
        if any(p is None for p in points):continue
        error=float(np.mean([math.dist(p[:2],v[1])**2 for p,v in zip(points,groups['calibrate'])]))
        if best is None or error<best[0]:best=(error,float(radius))
    if best is None:raise ValueError('No shared placement depth has usable forecasts')
    radius=best[1]; validation=[]
    for fit,target,prior in groups['validate']:
        point=location(fit,cal.radius,radius)
        if point is None:raise ValueError('Placement reference cannot project a held-out pitch')
        validation.append(dict(before_px=prior,after_px=math.dist(point[:2],target)))
    before=float(np.median([v['before_px'] for v in validation]));after=float(np.median([v['after_px'] for v in validation]))
    if after>cal.height*.025 or after>before*.75 or max(v['after_px'] for v in validation)>cal.height*.05:
        raise ValueError('Held-out placement accuracy is insufficient; review more pitches')
    profile=json.loads(Path(review['contact_profile']).read_text(encoding='utf-8-sig'))
    profile['pci_plane']=dict(radius_px=radius,reviewed=True,camera=review['camera'],
        sample_count=len(groups['calibrate']),validation_count=len(validation),source_review=str(Path(review_path).resolve()),
        validation_median_before_px=before,validation_median_after_px=after,validation=validation,
        note='Game placement depth; original contact radius and button timing remain unchanged.')
    target=Path(output);temporary=target.with_name(target.name+'.pending')
    if target.exists() or temporary.exists():raise ValueError('Choose a new profile filename')
    target.parent.mkdir(parents=True,exist_ok=True)
    temporary.write_text(json.dumps(profile,indent=2),encoding='utf-8')
    try:
        result=ContactCalibration.load(temporary,review['model'])
        temporary.rename(target)
    except Exception:
        temporary.unlink(missing_ok=True)
        raise
    return result


def main():
    if len(sys.argv)!=3:raise SystemExit(__doc__)
    print(build(sys.argv[1],sys.argv[2]))

if __name__=='__main__': main()
