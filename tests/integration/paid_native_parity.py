"""Replay the existing reference regression scenarios through the native engines.

No model downloads, capture, controller output, backend or live licenses.
"""
import argparse
import importlib
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[2]
sys.path[:0]=[str(ROOT/'python'),str(ROOT/'scripts/cv'),str(ROOT/'tests/unit')]
parser=argparse.ArgumentParser();parser.add_argument('--native',required=True);args=parser.parse_args()
modules=[importlib.import_module(name) for name in ['aim_engine_tests','green_meter_tests','meter_prediction_tests']]
cases=[];objects={};busy=set()
def case(obj,kind):
    if id(obj) not in objects:
        row=dict(kind=kind,rows=[],delay=getattr(obj,'delay_ms',0),release_percent=getattr(obj,'release_percent',100))
        objects[id(obj)]=(obj,row);cases.append(row)
    return objects[id(obj)][1]

def instrument_aim(cls):
    step,reset=cls.step,cls.reset
    def wrapped(self,targets,width,height,captured,settings):
        row=case(self,'aim');busy.add(id(self))
        try:result=step(self,targets,width,height,captured,settings)
        finally:busy.discard(id(self))
        mapping={'button':'aim_button','revision':'aim_revision','aim_y':'aim_y','radius':'aim_radius','strength':'aim_strength','smoothing_ms':'aim_smoothing_ms','confidence':'aim_confidence','lead_ms':'aim_lead_ms','deadzone':'aim_deadzone','settle_px':'aim_settle_px'}
        row['rows'].append(dict(op='step',settings={value:getattr(settings,key) for key,value in mapping.items()},targets=[[*d.box,d.confidence,d.label] for d in targets],width=width,height=height,captured=captured,expected=[result[0] is not None,*result[2]]))
        return result
    def reset_wrapped(self):
        if id(self) in objects and id(self) not in busy:case(self,'aim')['rows'].append(dict(op='reset'))
        return reset(self)
    cls.step=wrapped;cls.reset=reset_wrapped

def instrument_green(cls):
    update,reset,delay,percent=cls.update,cls.reset_tracking,cls.update_delay,cls.update_release_percent
    def wrapped(self,observation,stamp,sequence):
        row=case(self,'green');busy.add(id(self))
        try:result=update(self,observation,stamp,sequence)
        finally:busy.discard(id(self))
        o=observation
        row['rows'].append(dict(op='step',observation=None if o is None else [o.x,o.y,o.width,o.height,o.tip_y,o.entry_y,o.bar_bottom_y or 0,o.target_kind!='green_entry'],time=stamp,sequence=sequence,expected=[result.active,result.release,result.cycle,result.remaining_delay_ms]))
        return result
    def reset_wrapped(self):
        if id(self) in objects and id(self) not in busy:case(self,'green')['rows'].append(dict(op='reset'))
        return reset(self)
    def delay_wrapped(self,value):
        row=case(self,'green');result=delay(self,value);row['rows'].append(dict(op='delay',value=value));return result
    def percent_wrapped(self,value):
        row=case(self,'green');result=percent(self,value);row['rows'].append(dict(op='percent',value=value));return result
    cls.update=wrapped;cls.reset_tracking=reset_wrapped;cls.update_delay=delay_wrapped;cls.update_release_percent=percent_wrapped

instrument_aim(modules[0].aim.Tracker)
seen=set()
for module in modules[1:]:
    cls=module.meter.ReleasePlanner
    if cls not in seen:instrument_green(cls);seen.add(cls)
suite=unittest.TestSuite(unittest.defaultTestLoader.loadTestsFromModule(module) for module in modules)
result=unittest.TextTestRunner(verbosity=0).run(suite)
if not result.wasSuccessful():raise SystemExit('Reference tests failed; no parity claim')
with tempfile.TemporaryDirectory(prefix='apollo-paid-parity-') as directory:
    path=Path(directory)/'cases.json';path.write_text(json.dumps(cases,allow_nan=False),encoding='utf-8')
    completed=subprocess.run([args.native,str(path)],check=False)
    raise SystemExit(completed.returncode)
