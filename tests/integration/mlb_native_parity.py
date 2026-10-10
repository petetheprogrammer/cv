"""Compare compiled calibrated swing/PCI decisions against the owner reference.

Only local/generated fixtures are used. This never opens capture, USB or a server.
"""
import argparse
import dataclasses
import json
import math
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'python'), str(ROOT / 'scripts/cv')]
import mlb_auto_swing as reference
from aim_engine import Detection
from swing_contact import ContactCalibration


def calibration(pci_radius=None):
    result = dict(schema='apollo.swing-contact/1', model_sha256='a'*64,
                  resolution=[1920,1080], button=1, focus_detection=False, camera='fixture',
                  samples=[dict(pitch_id=str(i), reviewed=True, radius_px=12,
                                radius_uncertainty_px=.2, command_to_contact_ms=215) for i in range(3)])
    if pci_radius is not None:
        result['pci_plane'] = dict(reviewed=True, sample_count=6, validation_count=3, radius_px=pci_radius)
    return result


def track(contact=450, end=600, xshift=0, yshift=0, start=1_000_000_000, step=16):
    rows=[]
    for milliseconds in range(0,end+1,step):
        t=(milliseconds-contact)/300
        depth=1-t
        if depth<=.25:
            detections=[]
        else:
            radius=12/depth
            x=900+20*t/depth+xshift
            y=650+(-40*t+100*t*t)/depth+yshift
            detections=[[x-radius,y-radius,x+radius,y+radius,.9]]
        stamp=start+milliseconds*1_000_000
        rows.append(dict(captured=stamp,decision=stamp+12_000_000,detections=detections))
    return rows


def cases():
    base=dict(swing_enabled=True,swing_contact_enabled=True,swing_pitch_window=False,
              swing_pci_enabled=True,swing_zone_box=[.4,.5,.2,.3])
    result=[]
    def add(name,rows,settings=None,pci_radius=None):
        result.append(dict(name=name,settings=dict(base,**(settings or {})),calibration=calibration(pci_radius),frames=rows))
    for contact in (350,450,600):
        for pci_radius in (None,14.57):
            for snap in (False,True):
                add(f'contact-{contact}-radius-{pci_radius}-snap-{snap}',track(contact),dict(swing_pci_snap=snap),pci_radius)
    for x,y in [(-200,0),(250,0),(0,-140),(0,210),(-140,-160)]:
        add(f'outside-{x}-{y}',track(xshift=x,yshift=y))
    for name,opts in [('disabled',dict(swing_enabled=False)),('edit',dict(swing_edit_box=1)),
                      ('wrong-button',dict(swing_button=2)),('baseline',dict(swing_button=2,swing_contact_button_baseline=True)),
                      ('square-response',dict(swing_pci_squared_response=True)),('invert',dict(swing_pci_invert_y=True)),
                      ('no-smoothing',dict(swing_pci_smoothing_ms=0)),('short-pulse',dict(swing_pulse_ms=40)),
                      ('late-adjustment',dict(swing_contact_timing_ms=30)),('early-adjustment',dict(swing_contact_timing_ms=-30))]:
        add(name,track(),opts)
    for mode in ('missing','ambiguous','repeated','stale','wrong-resolution','no-model'):
        for index in (11,14,20):
            rows=track()
            for i in range(index,min(len(rows),index+6)):
                row=rows[i]
                if mode=='missing':row['detections']=[]
                elif mode=='ambiguous':row['detections']*=2
                elif mode=='repeated':row.update(detections=[],newFrame=False)
                elif mode=='stale':row['fresh']=False
                elif mode=='wrong-resolution':row.update(width=1280,height=720)
                else:row['modelReady']=False
            add(f'{mode}-{index}',rows)
    rows=track(end=600)
    for index in range(1,220):
        stamp=rows[-1]['captured']+16_000_000
        rows.append(dict(captured=stamp,decision=stamp+12_000_000,detections=[]))
    rows+=track(start=rows[-1]['captured']+16_000_000)
    add('cooldown-then-second-pitch',rows)
    for filename in ('swing-contact-curvature.json','swing-pci-placement.json'):
        fixture=json.loads((ROOT/'tests/fixtures'/filename).read_text(encoding='utf-8'))
        for index,record in enumerate(fixture['cases']):
            c=record['calibration']
            schema=calibration(c.get('pci_radius'))
            schema.update(focus_detection=c['focus'],button=c.get('button',1),resolution=[c['width'],c['height']])
            for pitch in schema['samples']:
                pitch.update(radius_px=c['radius'],radius_uncertainty_px=c['spread'],command_to_contact_ms=c['command_to_contact_ms'])
            rows=[]
            for (stamp,x,y),(w,h) in zip(record['samples'],record['sizes']):
                rows.append(dict(captured=stamp,decision=stamp+12_000_000,detections=[[x-w/2,y-h/2,x+w/2,y+h/2,.9]]))
            result.append(dict(name=f'recorded-{filename}-{index}',settings=dict(base,swing_focus_detection=c['focus'],swing_button=c.get('button',1)),calibration=schema,frames=rows))
    return result


def expected(case):
    settings=reference.Settings.read(case['settings'])
    value=case['calibration'];pci=value.get('pci_plane',{}).get('radius_px')
    pitch=value['samples'][0]
    cal=ContactCalibration(pitch['radius_px'],pitch['radius_uncertainty_px'],*value['resolution'],'a'*64,value['focus_detection'],'fixture',3,pitch['command_to_contact_ms'],button=value['button'],pci_radius=pci)
    engine=reference.SwingEngine();engine.track.calibration=cal
    result=[]
    for row in case['frames']:
        if 'configure' in row:
            settings=reference.Settings.read(row['configure']);engine.reset_epoch();continue
        detections=[Detection(tuple(d[:4]),d[4],0) for d in row['detections']]
        command=engine.step(detections,['ball'],row.get('width',1920),row.get('height',1080),row['captured'],settings,
                            fresh=row.get('fresh',True),model_ready=row.get('modelReady',True),decision_ns=row['decision'],new_frame=row.get('newFrame',True))
        pci=engine.pci.step(engine,settings,row.get('width',1920),row.get('height',1080),row['decision'],row.get('fresh',True))
        if settings.pci_snap and command.flags!=3:pci=None
        feedback=reference.encode(1,1,settings.revision,command.flags or (1 if pci is not None else 0),command.action,
                                  settings.pulse_ms,settings.button,command.wait_ms,pci,engine.pci.lease_ms,settings.pci_snap and pci is not None)
        result.append((feedback,engine.message))
    return result


def main():
    parser=argparse.ArgumentParser();parser.add_argument('--runner',type=Path,required=True);args=parser.parse_args()
    fixtures=cases()
    with tempfile.TemporaryDirectory(prefix='apollo-native-parity-') as directory:
        path=Path(directory)/'cases.json';path.write_text(json.dumps(fixtures),encoding='utf-8')
        run=subprocess.run([str(args.runner.resolve()),'--replay',str(path)],capture_output=True,text=True,timeout=60)
    if run.returncode:raise RuntimeError(run.stderr)
    actual=json.loads(run.stdout);assert len(actual)==len(fixtures)
    failures=[];frames=0
    for case,rows in zip(fixtures,actual):
        reference_rows=expected(case);assert len(rows)==len(reference_rows)
        for index,(row,(want,message)) in enumerate(zip(rows,reference_rows)):
            got=bytes.fromhex(row['feedback']);frames+=1
            # Session/sequence are random/live per run. Check all command fields;
            # the router separately validates session sequencing and checksum.
            if got[:8]!=want[:8] or got[16:34]!=want[16:34]:
                failures.append(dict(case=case['name'],frame=index,want=want[16:34].hex(),got=got[16:34].hex(),
                                     wanted_status=message,native_status=row['status'],flags=[want[5],got[5]]))
    if failures:
        print(json.dumps(failures[:15],indent=2));raise SystemExit(f'{len(failures)} differing frames / {frames}')
    print(f'Native calibrated swing parity: {len(fixtures)} scenarios, {frames} frame decisions match.')


if __name__=='__main__':main()
