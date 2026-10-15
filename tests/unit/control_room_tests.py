"""No network, real GitHub credentials, deployments, or user settings."""
import hashlib
import http.client
import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest
from unittest.mock import patch
import urllib.error
import zipfile

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('control_room', ROOT / 'tools/control-room/server.py')
room = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(room)


def request():
    return dict(schema=1, action='deploy', approvalRun='45', commit='a'*40, verificationRun='44',
                timing='window', notBefore='', windowStart='02:00', windowEnd='03:00',
                timeZone='Eastern Standard Time', days=['Sunday', 'Monday'])


def host():
    return dict(schema=1, paused=False, lastRun=45, lastPoll='2026-10-09T06:10:00Z', lastFailure=None,
                lastStatus='Approved update queued; waiting for schedule or resume.',
                pending={'request': request(), 'directory': 'private-path'},
                installed={'status': 'deployed', 'commit': 'b'*40, 'approvalRun':'43',
                           'deployedAt':'2026-10-08T06:12:00Z', 'backup':'private-backup'},
                token='DO-NOT-EXPOSE', configuration={'password': 'secret'})


class CacheTests(unittest.TestCase):
    def test_outage_keeps_last_observation_but_marks_stale(self):
        with tempfile.TemporaryDirectory() as home:
            dashboard=room.Dashboard(home, object())
            first=dashboard.cached('status', lambda: {'ready': True})
            def offline(): raise room.DashboardError('Offline')
            second=dashboard.cached('status', offline, 0)
            self.assertEqual(second['data'], first['data'])
            self.assertEqual(second['observedAt'], first['observedAt'])
            self.assertTrue(second['stale'])
            self.assertEqual(second['error'], 'Offline')

    def test_cache_avoids_api_polling_on_every_browser_request(self):
        with tempfile.TemporaryDirectory() as home:
            dashboard=room.Dashboard(home, object())
            dashboard.cached('x', lambda: 1)
            self.assertEqual(dashboard.cached('x', lambda: self.fail('unnecessary network read'))['data'],1)

    def test_host_receipt_roundtrip_strips_paths_and_secrets(self):
        with tempfile.TemporaryDirectory() as home_dir:
            dashboard=room.Dashboard(home_dir, object())
            result=dashboard.import_host(host())
            self.assertEqual(result['status']['pending']['commit'], 'a'*40)
            self.assertEqual(result['status']['installed']['commit'], 'b'*40)
            persisted=(Path(home_dir)/'host-status.json').read_text()
            for private in ('private-path','private-backup','DO-NOT-EXPOSE','password','configuration'):
                self.assertNotIn(private,persisted)
            self.assertEqual(result,dashboard.host_status())

    def test_host_receipt_requires_agent_shape(self):
        for value in ({'password':'secret'}, {'schema':1,'paused':'false'}, []):
            with self.assertRaises(room.DashboardError): room.safe_host_status(value)

    def test_schedule_malformed_days_rejected(self):
        for bad in ('Monday',None,['Unrecognized']):
            value=request();value['days']=bad
            with self.assertRaises(room.DashboardError): room.safe_request(value)

    def test_imported_receipt_never_controls_github(self):
        with tempfile.TemporaryDirectory() as home_dir:
            class NoAPI:
                def get(self, resource): raise AssertionError('Receipt must not call GitHub')
            room.Dashboard(home_dir,NoAPI()).import_host(host())

    def test_jobs_are_pinned_to_observed_attempt(self):
        seen=[]
        class Fake:
            def get(self, resource):
                seen.append(resource)
                return {'id':12,'run_attempt':3,'status':'in_progress'} if resource=='actions/runs/12' else {'jobs':[]}
        with tempfile.TemporaryDirectory() as home_dir:
            result=room.Dashboard(home_dir,Fake()).details(12)
            self.assertEqual(result['data']['run']['id'],12)
            self.assertEqual(seen,['actions/runs/12','actions/runs/12/attempts/3/jobs?per_page=100'])

    def test_large_legacy_package_is_not_downloaded_for_status(self):
        class Fake:
            def get(self, resource):
                if resource=='actions/runs/45':
                    return {'id':45,'run_attempt':1,'head_branch':'main','event':'workflow_dispatch','path':'.github/workflows/backend-deployment.yml',
                            'conclusion':'success','actor':{'login':'petetheprogrammer'},'triggering_actor':{'login':'petetheprogrammer'}}
                if '/jobs?' in resource:return {'jobs':[]}
                return {'artifacts':[{'name':'backend-request-45','size_in_bytes':100000000}]}
            def small_artifact(self, value):raise AssertionError('Must not fetch server package')
        with tempfile.TemporaryDirectory() as home_dir:
            value=room.Dashboard(home_dir,Fake()).details(45)
            self.assertIsNone(value['data']['request']['data'])

    def test_failure_logs_are_cached_by_job_and_not_reused_for_a_new_attempt(self):
        class Fake:
            attempt=1
            logs=[]
            def get(self, resource):
                if resource=='actions/runs/12':
                    return {'id':12,'run_attempt':self.attempt,'status':'completed'}
                return {'jobs':[{'id':100+self.attempt,'conclusion':'failure','steps':[]},
                                {'id':200+self.attempt,'conclusion':'skipped','steps':[]}]}
            def job_log(self, job_id):
                self.logs.append(job_id)
                return '##[error]failure from job '+str(job_id)
        with tempfile.TemporaryDirectory() as home_dir:
            github=Fake(); dashboard=room.Dashboard(home_dir,github)
            first=dashboard.details(12)
            dashboard.cache.pop('run:12')
            dashboard.details(12)
            self.assertEqual(github.logs,[101])
            github.attempt=2; dashboard.cache.pop('run:12')
            second=dashboard.details(12)
            self.assertEqual(github.logs,[101,102])
            self.assertIn('job 101',first['data']['jobs'][0]['failure']['data']['excerpt'])
            self.assertIn('job 102',second['data']['jobs'][0]['failure']['data']['excerpt'])
            self.assertNotIn('failure',second['data']['jobs'][1])

    def test_unavailable_log_preserves_run_and_job_results(self):
        class Fake:
            def get(self, resource):
                if resource=='actions/runs/12':return {'id':12,'run_attempt':1}
                return {'jobs':[{'id':101,'conclusion':'failure','steps':[]}]}
            def job_log(self, job_id):raise room.DashboardError('Log expired. Open GitHub.')
        with tempfile.TemporaryDirectory() as home_dir:
            value=room.Dashboard(home_dir,Fake()).details(12)
            self.assertFalse(value['stale'])
            self.assertEqual(value['data']['jobs'][0]['failure']['error'],'Log expired. Open GitHub.')


class FailureExplanationTests(unittest.TestCase):
    def test_xunit_timeout_extracts_test_counts_and_source_without_guessing_cause(self):
        lines=['  Failed Apollo.Server.Tests.NativeBrowserTests.Chromium_form_submission_reaches_native_callback_and_exchanges_real_code(flow: "policy") [30 s]',
               '  Error Message:', '   System.TimeoutException : Timeout 30000ms exceeded.',
               '  Stack Trace:', '   at Apollo.Server.Tests.NativeBrowserTests.Run() in /repo/NativeBrowserTests.cs:line 275',
               'Failed! - Failed: 1, Passed: 181, Skipped: 1, Total: 183, Duration: 41 s']
        log='\n'.join('2026-10-09T17:00:00.1234567Z '+line for line in lines)
        value=room.explain_failure(log,[{'number':5,'name':'Backend tests','conclusion':'failure'},
                                       {'number':6,'name':'Migration check','conclusion':'skipped'}])
        self.assertEqual(value['title'],'A browser sign-in check timed out')
        self.assertEqual(len(value['tests']),1)
        self.assertIn('flow: "policy"',value['tests'][0])
        self.assertEqual(value['counts'],dict(failed=1,passed=181,skipped=1,total=183))
        self.assertIn('NativeBrowserTests.cs:line 275',value['excerpt'])
        self.assertNotIn('2026-10-09',value['excerpt'])
        self.assertEqual(value['steps'],[dict(number=5,name='Backend tests')])
        self.assertIn('does not establish',value['explanation'])

    def test_restore_and_compile_errors_are_distinct_from_test_failures(self):
        for code,title in [('NU1004','Backend dependencies could not be restored'),
                           ('CS1002','Backend code did not compile')]:
            with self.subTest(code=code):
                value=room.explain_failure('\x1b[31m/repo/file.cs: error '+code+': details\x1b[0m',[])
                self.assertEqual(value['title'],title)
                self.assertEqual(value['tests'],[])
                self.assertIsNone(value['counts'])
                self.assertNotIn('\x1b',value['excerpt'])

    def test_unknown_error_is_evidence_not_an_invented_diagnosis(self):
        value=room.explain_failure('setup\n##[error]Process completed with exit code 1.\n',[])
        self.assertEqual(value['title'],'A verification step failed')
        self.assertEqual(value['tests'],[])
        self.assertIn('exit code 1',value['excerpt'])
        self.assertIn('root cause still needs investigation',value['explanation'])

    def test_report_is_bounded_with_multiple_failures(self):
        log='\n'.join(' Failed Suite.test'+str(n)+' [1 s]\nError: '+'x'*2000 for n in range(20))
        value=room.explain_failure(log,[])
        self.assertEqual(len(value['tests']),5)
        self.assertLessEqual(len(value['excerpt']),6500)


class ArtifactTests(unittest.TestCase):
    def archive(self):
        buffer=io.BytesIO()
        with zipfile.ZipFile(buffer,'w') as z:z.writestr('request.json',json.dumps(request()))
        return buffer.getvalue()

    def client(self, data, origin='https://example.blob.core.windows.net/asset?signature=private'):
        seen=[]
        class Fake:
            def open(self, request, timeout):
                seen.append(request)
                if len(seen)==1: raise urllib.error.HTTPError(request.full_url,302,'redirect',{'Location':origin},None)
                return io.BytesIO(data)
        client=room.GitHubClient();client.token='private-github-token';client.token_at=room.time.monotonic();client.opener=Fake()
        return client,seen

    def test_digest_verified_and_credential_never_follows_redirect(self):
        data=self.archive();client,seen=self.client(data)
        value=client.small_artifact({'id':7,'size_in_bytes':len(data),'digest':'sha256:'+hashlib.sha256(data).hexdigest()})
        self.assertEqual(value['approvalRun'],'45')
        self.assertEqual(seen[0].get_header('Authorization'),'Bearer private-github-token')
        self.assertIsNone(seen[1].get_header('Authorization'))

    def test_rejects_cross_origin_artifact_redirect(self):
        data=self.archive();client,seen=self.client(data,'https://attacker.test/asset')
        with self.assertRaises(room.DashboardError):client.small_artifact({'id':7,'size_in_bytes':len(data),'digest':'sha256:'+'a'*64})
        self.assertEqual(len(seen),1)

    def test_wrong_digest_rejected(self):
        data=self.archive();client,_=self.client(data)
        with self.assertRaises(room.DashboardError):client.small_artifact({'id':7,'size_in_bytes':len(data),'digest':'sha256:'+'a'*64})

    def test_bad_credential_helper_output_not_exposed(self):
        result=subprocess.CompletedProcess([],1,stdout='password=private-token',stderr='secret')
        with patch.object(room.subprocess,'run',return_value=result):
            with self.assertRaises(room.DashboardError) as caught: room.credential()
        self.assertNotIn('private-token',str(caught.exception));self.assertNotIn('secret',str(caught.exception))

    def test_job_log_redirect_never_receives_github_credential(self):
        client,seen=self.client(b'##[error]test failed')
        self.assertEqual(client.job_log(101),'##[error]test failed')
        self.assertEqual(seen[0].full_url,room.API+'actions/jobs/101/logs')
        self.assertEqual(seen[0].get_header('Authorization'),'Bearer private-github-token')
        self.assertIsNone(seen[1].get_header('Authorization'))

    def test_job_log_rejects_unrecognized_or_insecure_redirect(self):
        for origin in ('https://attacker.test/log','http://example.blob.core.windows.net/log',
                       'https://example.blob.core.windows.net.attacker.test/log',
                       'https://user:password@example.blob.core.windows.net/log'):
            with self.subTest(origin=origin):
                client,seen=self.client(b'log',origin)
                with self.assertRaises(room.DashboardError):client.job_log(101)
                self.assertEqual(len(seen),1)

    def test_job_log_download_is_bounded(self):
        client,_=self.client(b'x'*(16*1024*1024+1))
        with self.assertRaises(room.DashboardError):client.job_log(101)


class ServerTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.server=room.make_server(self.temp.name,dashboard=room.Dashboard(self.temp.name,object()))
        self.thread=threading.Thread(target=self.server.serve_forever,daemon=True);self.thread.start()

    def tearDown(self):
        self.server.shutdown();self.server.server_close();self.thread.join();self.temp.cleanup()

    def call(self,path,method='GET',body=None,headers=None,authenticated=True):
        connection=http.client.HTTPConnection('127.0.0.1',self.server.server_port,timeout=2)
        base={'X-Apollo-Dashboard':self.server.secret} if authenticated else {}
        base.update(headers or {})
        connection.request(method,path,body,base);response=connection.getresponse()
        result=response.status,dict(response.getheaders()),response.read();connection.close();return result

    def test_local_session_required_for_private_api(self):
        self.assertEqual(self.call('/api/ping',authenticated=False)[0],401)
        self.assertEqual(self.call('/api/ping')[0],200)

    def test_local_results_are_authenticated_and_do_not_need_github(self):
        with patch.dict(os.environ, {'LOCALAPPDATA': self.temp.name}):
            self.assertEqual(self.call('/api/local-verification', authenticated=False)[0], 401)
            code, _, raw = self.call('/api/local-verification')
            self.assertEqual(code, 200)
            self.assertEqual(json.loads(raw)['status'], 'not_started')
            path = Path(self.temp.name) / 'ApolloProject/LocalVerification/latest.json'
            path.parent.mkdir(parents=True)
            path.write_text(json.dumps({'schema': 1, 'status': 'running', 'steps': [], 'commit': 'a'*40}))
            code, _, raw = self.call('/api/local-verification')
            self.assertEqual(code, 200)
            self.assertEqual(json.loads(raw)['commit'], 'a'*40)
            path.write_text('x' * 256001)
            self.assertEqual(self.call('/api/local-verification')[0], 502)

    def test_local_script_is_served_and_packaged_by_installer(self):
        code, _, raw = self.call('/local.js', authenticated=False)
        self.assertEqual(code, 200)
        self.assertIn(b'/api/local-verification', raw)
        self.assertIn("'local.js'", (ROOT / 'tools/Install-ControlRoom.ps1').read_text())

    def test_rebinding_and_cross_origin_blocked(self):
        self.assertEqual(self.call('/api/ping',headers={'Host':'attacker.test'})[0],403)
        self.assertEqual(self.call('/api/ping',headers={'Origin':'https://attacker.test'})[0],403)

    def test_static_page_has_no_credential_and_no_external_scripts(self):
        code,headers,body=self.call('/',authenticated=False)
        self.assertEqual(code,200);self.assertNotIn(self.server.secret.encode(),body)
        self.assertIn("frame-ancestors 'none'",headers['Content-Security-Policy'])
        self.assertNotIn('Access-Control-Allow-Origin',headers)

    def test_no_arbitrary_file_or_github_proxy(self):
        for path in ('/../server.py','/server.py','/api/github?url=https://attacker.test','/api/runs/-1'):
            self.assertEqual(self.call(path)[0],404)

    def test_no_deployment_or_shutdown_api(self):
        for path in ('/api/deploy','/api/pause','/api/shutdown','/api/dispatch'):
            self.assertEqual(self.call(path,'POST',body='{}')[0],404)

    def test_host_import_requires_auth_and_json(self):
        body=json.dumps(host())
        self.assertEqual(self.call('/api/host-receipt','POST',body,{'Content-Type':'application/json'},False)[0],401)
        self.assertEqual(self.call('/api/host-receipt','POST',body,{'Content-Type':'text/plain'})[0],400)
        code,_,result=self.call('/api/host-receipt','POST',body,{'Content-Type':'application/json'})
        self.assertEqual(code,200);self.assertNotIn(b'DO-NOT-EXPOSE',result)

    def test_oversized_host_status_rejected(self):
        self.assertEqual(self.call('/api/host-receipt','POST','x'*32769,{'Content-Type':'application/json'})[0],400)


if __name__=='__main__':unittest.main()
