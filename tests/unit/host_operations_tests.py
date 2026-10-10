"""Owner control behavior using fake GitHub data; no credentials or network."""
from copy import deepcopy
from datetime import datetime, timezone, timedelta
import importlib.util
import json
from pathlib import Path
import unittest
from unittest.mock import patch

ROOT=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('host_ops',ROOT/'tools/control-room/host_operations.py')
ops=importlib.util.module_from_spec(spec);spec.loader.exec_module(ops)

class Error(Exception): pass

class GitHub:
    commit='a'*40
    def __init__(self):
        self.sent=[]
        self.run=dict(id=10,run_attempt=2,head_sha=self.commit,head_branch='main',event='push',
                      head_repository={'full_name':'petetheprogrammer/cv'},path='.github/workflows/verify.yml',
                      status='completed',conclusion='success')
        self.jobs=[dict(name=name,conclusion='success') for name in ops.JOBS]
        self.deployment=dict(id=20,sha=self.commit,creator={'login':'petetheprogrammer'},environment='apollo-primary',
                             task='apollo:host',payload=dict(schema=2,kind='apollo-host',hostId='primary',agentVersion=2))
        self.status=dict(creator={'login':'petetheprogrammer'},description=json.dumps([2,False,None,'healthy',9,None,'']),
                         state='success',created_at=datetime.now(timezone.utc).isoformat())
    def get(self,path):
        if path=='branches/main':return {'commit':{'sha':self.commit}}
        if path.startswith('actions/workflows/verify.yml/runs'):return {'workflow_runs':[self.run]}
        if path=='actions/runs/10':return self.run
        if path=='actions/runs/10/attempts/2/jobs?per_page=100':return {'jobs':self.jobs}
        if path.startswith('deployments?'):return [self.deployment]
        if path=='deployments/20/statuses?per_page=1':return [self.status]
        raise AssertionError('Unexpected API path: '+path)
    def dispatch_host(self,value):self.sent.append(deepcopy(value))

class Controls(unittest.TestCase):
    def setUp(self):
        self.github=GitHub();self.controls=ops.HostOperations(self.github,'petetheprogrammer/cv',Error)
    def test_preview_does_not_dispatch(self):
        result=self.controls.preview({'action':'deploy','timing':'now'})
        self.assertEqual(result['operation']['commit'],'a'*40)
        self.assertEqual(result['operation']['verificationRun'],'10')
        self.assertEqual(self.github.sent,[])
    def test_approval_uses_single_use_preview(self):
        preview=self.controls.preview({'action':'deploy','timing':'window'})
        self.controls.dispatch({'ticket':preview['ticket']})
        self.assertEqual(len(self.github.sent),1)
        with self.assertRaises(Error):self.controls.dispatch({'ticket':preview['ticket']})
        self.assertEqual(len(self.github.sent),1)
    def test_expiry_and_concurrent_main_change_prevent_dispatch(self):
        preview=self.controls.preview({'action':'deploy'})
        self.github.commit='b'*40
        with self.assertRaises(Error):self.controls.dispatch({'ticket':preview['ticket']})
        self.assertFalse(self.github.sent)
        self.github.commit='a'*40
        preview=self.controls.preview({'action':'pause'})
        at,request=self.controls.tickets[preview['ticket']]
        self.controls.tickets[preview['ticket']]=(at-301,request)
        with self.assertRaises(Error):self.controls.dispatch({'ticket':preview['ticket']})
    def test_unknown_operations_and_arbitrary_targets_are_rejected(self):
        for value in ({'action':'shell'},{'action':'deploy','command':'whoami'},{'action':'pause','hostId':'../host'},
                      {'action':'deploy','commit':'b'*40},{'action':'deploy','allowAdditiveSchema':'true'}):
            with self.subTest(value=value),self.assertRaises(Error):self.controls.preview(value)
        self.assertFalse(self.github.sent)
    def test_failed_or_wrong_source_checks_cannot_approve(self):
        for field,value in [('head_branch','feature'),('event','pull_request'),('conclusion','failure'),
                            ('path','.github/workflows/untrusted.yml')]:
            original=self.github.run[field];self.github.run[field]=value
            with self.subTest(field=field),self.assertRaises(Error):self.controls.preview({'action':'deploy'})
            self.github.run[field]=original
        self.github.jobs.pop()
        with self.assertRaises(Error):self.controls.preview({'action':'deploy'})
    def test_control_operations_do_not_require_new_ci(self):
        self.github.jobs=[]
        for action in ('pause','resume','cancel','status'):
            preview=self.controls.preview({'action':action})
            self.controls.dispatch({'ticket':preview['ticket']})
        self.assertEqual([r['action'] for r in self.github.sent],['pause','resume','cancel','status'])
    def test_stale_report_and_untrusted_creator_block_controls(self):
        self.github.status['created_at']=(datetime.now(timezone.utc)-timedelta(minutes=11)).isoformat()
        self.assertTrue(self.controls.report()['stale'])
        with self.assertRaises(Error):self.controls.preview({'action':'resume'})
        self.github.status['creator']['login']='someoneelse'
        self.assertIsNone(self.controls.report())
    def test_report_state_must_match_description(self):
        self.github.status['state']='failure'
        with self.assertRaises(Error):self.controls.report()
    def test_paused_pending_and_failure_are_distinct(self):
        self.github.status['description']=json.dumps([2,True,'b'*40,'paused',11,1777777777,'operation_failed'])
        report=self.controls.report()
        self.assertTrue(report['paused']);self.assertEqual(report['pendingCommit'],'b'*40)
        self.assertEqual(report['installedCommit'],'a'*40);self.assertEqual(report['lastFailure'],1777777777)
    def test_schedule_rejects_ambiguous_or_past_dates(self):
        for stamp in ('2026-11-01T02:00','2020-01-01T02:00:00-05:00','2030-02-30T02:00:00Z'):
            with self.subTest(stamp=stamp),self.assertRaises(Error):self.controls.preview({'action':'deploy','timing':'at','notBefore':stamp})
    def test_registration_requires_packages_and_cannot_migrate(self):
        with self.assertRaises(Error):self.controls.preview({'action':'register'})
        with self.assertRaises(Error):self.controls.preview({'action':'register','allowAdditiveSchema':True})
    def test_uncertain_dispatch_is_not_retried(self):
        preview=self.controls.preview({'action':'pause'})
        with patch.object(self.github,'dispatch_host',side_effect=Error('Unconfirmed')) as send:
            with self.assertRaises(Error):self.controls.dispatch({'ticket':preview['ticket']})
            with self.assertRaises(Error):self.controls.dispatch({'ticket':preview['ticket']})
            self.assertEqual(send.call_count,1)

if __name__=='__main__':unittest.main()
