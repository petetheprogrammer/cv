"""Desktop publication provenance, reviewed controls and portable archive boundaries; offline."""
import importlib.util
import io
import json
import os
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import Mock, patch
import urllib.error
import zipfile

ROOT=Path(__file__).resolve().parents[2]
def load(name,path):
    spec=importlib.util.spec_from_file_location(name,ROOT/path)
    module=importlib.util.module_from_spec(spec);sys.modules[name]=module;spec.loader.exec_module(module);return module

release=load('desktop_release','tools/desktop_release.py')
runtime=load('customer_runtime','tools/assemble-customer-runtime.py')
host=load('host_operations','tools/control-room/host_operations.py')
desktop=load('desktop_operations','tools/control-room/desktop_operations.py')
fixtures=load('desktop_host_fixtures','tests/unit/host_operations_tests.py')

class GitHub(fixtures.GitHub):
    def __init__(self):
        super().__init__();self.configured=True
        self.deployment.update(environment='apollo-desktop-primary',task='apollo:desktop',payload=dict(schema=1,kind='apollo-desktop',hostId='primary',agentVersion=1))
        self.status['description']=json.dumps([1,False,'published','0.4.1',0,9,''])
        self.release=dict(draft=True,prerelease=True,author={'login':'petetheprogrammer'},target_commitish=self.commit)
    def get(self,path):
        if path=='releases/30':return self.release
        if path.startswith('deployments?') and not self.configured:return []
        return super().get(path)
    def dispatch_desktop(self,value):self.sent.append(dict(value))

def candidate():
    return dict(schema=1,commit='a'*40,verificationRun='10',releaseId='30',manifestSha256='b'*64,candidateSha256='c'*64,version='0.4.1')

class GitHubTransport(unittest.TestCase):
    def test_actions_and_release_downloads_use_their_api_media_types(self):
        for resource,accept in (('actions/artifacts/40/zip','application/vnd.github+json'),
                                ('releases/assets/30','application/octet-stream')):
            with self.subTest(resource=resource),tempfile.TemporaryDirectory() as temp:
                api=release.GitHub('private-token',read_only=True);requests=[]
                def open_request(request,timeout):
                    requests.append(request)
                    if len(requests)==1:
                        # Match the real API's 415 response for an incompatible Accept header.
                        if request.get_header('Accept')!=accept:
                            raise urllib.error.HTTPError(request.full_url,415,'unsupported',{},None)
                        raise urllib.error.HTTPError(request.full_url,302,'redirect',
                            {'Location':'https://example.blob.core.windows.net/artifact?sig=private-storage-token'},None)
                    self.assertIsNone(request.get_header('Authorization'))
                    self.assertIsNone(request.get_header('Accept'))
                    return io.BytesIO(b'verified fixture bytes')
                api.opener=SimpleNamespace(open=open_request);path=Path(temp)/'download'
                api.download(resource,path)
                self.assertEqual(path.read_bytes(),b'verified fixture bytes')
                self.assertEqual(len(requests),2)
                self.assertEqual(requests[0].get_header('Authorization'),'Bearer private-token')
    def test_release_asset_can_be_streamed_directly_and_size_is_bounded(self):
        with tempfile.TemporaryDirectory() as temp:
            api=release.GitHub('token');api.opener=Mock()
            api.opener.open.side_effect=lambda *a,**k:io.BytesIO(b'asset')
            path=Path(temp)/'direct';api.download('releases/assets/30',path,5)
            self.assertEqual(path.read_bytes(),b'asset')
            with self.assertRaisesRegex(ValueError,'Download too large'):
                api.download('releases/assets/30',Path(temp)/'oversized',4)
    def test_untrusted_redirects_and_unsupported_endpoints_never_receive_credentials(self):
        for url in ('http://example.blob.core.windows.net/file','https://attacker.invalid/file',
                    'https://example.blob.core.windows.net.attacker.invalid/file',
                    'https://user:password@example.blob.core.windows.net/file',
                    'https://example.blob.core.windows.net/file#fragment'):
            with self.subTest(url=url),tempfile.TemporaryDirectory() as temp:
                api=release.GitHub('token');api.opener=Mock()
                api.opener.open.side_effect=urllib.error.HTTPError('https://api.github.com/redacted',302,'redirect',{'Location':url},None)
                with self.assertRaisesRegex(ValueError,'Untrusted download redirect'):
                    api.download('actions/artifacts/40/zip',Path(temp)/'out')
                self.assertEqual(api.opener.open.call_count,1)
        api=release.GitHub('token');api.opener=Mock()
        with self.assertRaisesRegex(ValueError,'Unsupported download resource'):
            api.download('contents/private',Path('unused'))
        api.opener.open.assert_not_called()
    def test_draft_access_error_is_actionable_without_echoing_response_secrets(self):
        api=release.GitHub('token');api.opener=Mock()
        api.opener.open.side_effect=urllib.error.HTTPError('https://api.github.com/secret?token=private',404,
            'private response',{'private':'secret'},io.BytesIO(b'secret response'))
        with self.assertRaises(ValueError) as raised:api.get('releases/30')
        message=release.failure_message(raised.exception,'approve')
        self.assertIn('GitHub GET releases/30 returned HTTP 404',message)
        self.assertIn('contents: write',message)
        for forbidden in ('token=','secret response','private response','uncertain upload'):
            self.assertNotIn(forbidden,message)
    def test_api_and_storage_errors_never_echo_signed_urls(self):
        with tempfile.TemporaryDirectory() as temp:
            for storage in (False,True):
                with self.subTest(storage=storage):
                    api=release.GitHub('token');api.opener=Mock()
                    failure=urllib.error.HTTPError('https://example.blob.core.windows.net/file?sig=secret',403,'secret body',{},None)
                    redirect=urllib.error.HTTPError('https://api.github.com',302,'redirect',
                        {'Location':'https://example.blob.core.windows.net/file?sig=secret'},None)
                    api.opener.open.side_effect=[redirect,failure] if storage else [failure]
                    with self.assertRaises(ValueError) as raised:api.download('actions/artifacts/40/zip',Path(temp)/'out')
                    message=release.failure_message(raised.exception,'approve')
                    self.assertIn('HTTP 403',message);self.assertNotIn('sig=',message);self.assertNotIn('secret',message)
    def test_approval_client_rejects_remote_writes_before_any_request(self):
        api=release.GitHub('token',read_only=True);api.opener=Mock()
        with self.assertRaisesRegex(ValueError,'cannot write'):api.post('releases',{'draft':False})
        with self.assertRaisesRegex(ValueError,'cannot upload'):api.upload(30,Path('unused'))
        api.opener.open.assert_not_called()
        with patch.dict(os.environ,{'GH_TOKEN':'token'}),patch.object(sys,'argv',['desktop_release.py','approve']),patch.object(release,'approve') as approve:
            release.main()
            self.assertTrue(approve.call_args.args[1].read_only)
    def test_network_failure_is_sanitized_and_uploads_keep_the_no_retry_warning(self):
        error=urllib.error.URLError('https://storage.invalid/file?sig=secret')
        self.assertNotIn('secret',release.failure_message(error,'approve'))
        self.assertNotIn('upload',release.failure_message(error,'approve'))
        self.assertIn('Inspect the private draft before retrying',release.failure_message(error,'upload'))

class DesktopControls(unittest.TestCase):
    def setUp(self):self.api=GitHub();self.controls=desktop.DesktopOperations(self.api,release.REPOSITORY,fixtures.Error)
    def review(self,action='publish',**kwargs):return self.controls.preview(dict(action=action,timing='now',candidate=candidate(),**kwargs))
    def test_review_and_poll_are_read_only_approval_is_single_use(self):
        self.controls.report();review=self.review();self.assertFalse(self.api.sent)
        self.controls.dispatch({'ticket':review['ticket']});self.assertEqual(len(self.api.sent),1)
        with self.assertRaises(fixtures.Error):self.controls.dispatch({'ticket':review['ticket']})
    def test_rechecks_main_draft_and_fresh_report_before_write(self):
        for mutate in (lambda:setattr(self.api,'commit','d'*40),lambda:self.api.release.update(draft=False),
                       lambda:self.api.status.update(created_at='2020-01-01T00:00:00Z')):
            self.setUp();ticket=self.review()['ticket'];mutate()
            with self.assertRaises(fixtures.Error):self.controls.dispatch({'ticket':ticket})
            self.assertFalse(self.api.sent)
    def test_expired_review_and_unknown_fields_rejected(self):
        ticket=self.review()['ticket'];at,request=self.controls.tickets[ticket];self.controls.tickets[ticket]=(at-301,request)
        with self.assertRaises(fixtures.Error):self.controls.dispatch({'ticket':ticket})
        for value in ({'action':'exec'},{'action':'resume','command':'whoami'},{'action':'resume','hostId':'../host'},
                      {'action':'publish','candidate':dict(candidate(),key='private')}):
            with self.assertRaises(fixtures.Error):self.controls.preview(value)
    def test_bootstrap_is_available_only_without_host_no_publication(self):
        with self.assertRaises(fixtures.Error):self.review('prepare')
        self.api.configured=False
        with self.assertRaises(fixtures.Error):self.review()
        review=self.review('prepare');self.assertEqual(review['host']['phase'],'unconfigured');self.assertFalse(self.api.sent)
    def test_control_operations_need_no_new_build(self):
        self.api.jobs=[]
        for action in ('pause','resume','cancel','status'):
            review=self.controls.preview({'action':action});self.controls.dispatch({'ticket':review['ticket']})
        self.assertEqual([v['action'] for v in self.api.sent],['pause','resume','cancel','status'])
    def test_wrong_ci_attempt_missing_job_and_wrong_creator_rejected(self):
        self.api.jobs.pop()
        with self.assertRaises(fixtures.Error):self.review()
        self.setUp();self.api.status['creator']['login']='stranger';self.assertIsNone(self.controls.report())
    def test_provenance_requires_latest_exact_main_checks(self):
        release.verified(self.api,'a'*40,'10')
        self.api.run['run_attempt']=3
        with self.assertRaises(AssertionError):release.verified(self.api,'a'*40,'10')
        self.api.run['run_attempt']=2;self.api.run['event']='pull_request'
        with self.assertRaises(ValueError):release.verified(self.api,'a'*40,'10')

def archive(path,entries):
    with zipfile.ZipFile(path,'w') as z:
        for name,data in entries.items():
            info=zipfile.ZipInfo('fixture');info.filename=name;info.orig_filename=name;z.writestr(info,data)

class ArchiveBoundaries(unittest.TestCase):
    def test_only_exact_tested_application_bytes_can_be_repackaged(self):
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp);tested=folder/'tested.zip';package=folder/'package.nupkg'
            files={'Apollo.exe':b'tested','python-runtime/python.exe':b'portable','compiled.pyd':b'compiled'}
            archive(tested,{'Apollo/'+k:v for k,v in files.items()})
            packaged={'lib/app/'+k:v for k,v in files.items()};packaged['lib/app/sq.version']=b'version'
            archive(package,packaged);release.compare_package(tested,package)
            for change in ({'lib/app/compiled.pyd':b'changed'},{'lib/app/credentials.json':b'secret'}):
                archive(package,dict(packaged,**change))
                with self.assertRaises(ValueError):release.compare_package(tested,package)
    def test_path_aliases_links_and_windows_devices_rejected(self):
        for name in ('../escape','/root','Apollo/../x','Apollo//x','Apollo/./x','Apollo/CON.exe','Apollo/x.','Apollo/a:b','Apollo/a\\b'):
            with self.subTest(name=name),tempfile.TemporaryDirectory() as temp:
                path=Path(temp)/'fixture.zip';archive(path,{name:b'x'})
                with self.assertRaises(ValueError):release.files_in_zip(path,'Apollo/')
                with self.assertRaises(ValueError):runtime.extract(path,Path(temp)/'out')
        with tempfile.TemporaryDirectory() as temp:
            path=Path(temp)/'fixture.zip';archive(path,{'Apollo/x':b'x','Apollo/X':b'y'})
            with self.assertRaises(ValueError):release.files_in_zip(path,'Apollo/')
    def test_runtime_preserves_licenses_and_jit_headers_omits_upstream_models(self):
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp);path=folder/'fixture.whl';out=folder/'out'
            archive(path,{'nvidia/cuda/include/needed.h':b'header','onnx/backend/test/data/model.onnx':b'fixture',
                          'package.dist-info/licenses/LICENSE':b'license','numpy/_core/lib/npy-pkg-config/mlib.ini':b'build',
                          'numpy/testing/__init__.py':b'API','onnxruntime/datasets/model.onnx':b'fixture'})
            runtime.extract(path,out,True)
            self.assertEqual({p.relative_to(out).as_posix() for p in out.rglob('*') if p.is_file()},
                             {'nvidia/cuda/include/needed.h','package.dist-info/licenses/LICENSE','numpy/testing/__init__.py'})
    def test_every_runtime_dependency_is_version_and_hash_pinned(self):
        records=runtime.locks(ROOT/'tools/requirements-customer-runtime.lock')
        self.assertEqual(len(records),23)
        for version,hashes in records.values():self.assertTrue(version);self.assertTrue(hashes);self.assertTrue(all(len(h)==64 for h in hashes))

    def test_warm_runtime_check_requires_exact_archive_and_all_pinned_wheels(self):
        with tempfile.TemporaryDirectory() as temp:
            folder=Path(temp);python=folder/'python.zip';wheel=folder/'fixture-1.0-py3-none-any.whl'
            python.write_bytes(b'python');wheel.write_bytes(b'wheel')
            pins={'fixture':('1.0',{runtime.digest(wheel)})}
            with patch.object(runtime,'PYTHON_SHA',runtime.digest(python)),patch.object(runtime,'locks',return_value=pins):
                self.assertEqual(runtime.verified_inputs(python,folder),[wheel])
                wheel.write_bytes(b'changed')
                with self.assertRaisesRegex(ValueError,'Missing/ambiguous'):runtime.verified_inputs(python,folder)
                wheel.unlink()
                with self.assertRaisesRegex(ValueError,'Missing/ambiguous'):runtime.verified_inputs(python,folder)
                python.write_bytes(b'changed')
                with self.assertRaisesRegex(ValueError,'CPython'):runtime.verified_inputs(python,folder)

class ApprovalWorkflow(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory();self.addCleanup(self.temp.cleanup);self.root=Path(self.temp.name)
        self.api=GitHub();self.assets={};self.writes=[];self.downloads=[]
        self.env=dict(DESKTOP_REQUEST='',GITHUB_REF='refs/heads/main',GITHUB_ACTOR='petetheprogrammer',GITHUB_TRIGGERING_ACTOR='petetheprogrammer',
                      GITHUB_REPOSITORY=release.REPOSITORY,GITHUB_RUN_ID='50',GITHUB_SHA='a'*40,GITHUB_OUTPUT=str(self.root/'output.txt'))
        self.publication=self.root/'publication';self.publication.mkdir();self.candidate_dir=self.root/'candidate';self.candidate_dir.mkdir()
        self.tested=self.root/('Apollo-'+'a'*40+'.zip')
        archive(self.tested,{'Apollo/Apollo.exe':b'tested','Apollo/python-runtime/python.exe':b'portable'})
        package=self.publication/'ApolloProject.Apollo-0.4.1-beta-full.nupkg'
        archive(package,{'lib/app/Apollo.exe':b'tested','lib/app/python-runtime/python.exe':b'portable','lib/app/sq.version':b'version'})
        (self.publication/'ApolloProject.Apollo-beta-Setup.exe').write_bytes(b'inert setup')
        (self.publication/'manifest.json').write_text('{}') # Cryptography has a separate real Windows test.
        files=[dict(file=p.name,size=p.stat().st_size,sha256=release.digest(p)) for p in self.publication.iterdir()]
        (self.publication/'publication.json').write_text(json.dumps(dict(schema=2,unsignedBeta=True,privateTest=False,files=files)))
        config=json.loads((ROOT/'distribution/beta-release.json').read_text())
        self.metadata=dict(schema=2,commit='a'*40,version='0.4.1',channel='beta',unsignedBeta=True,privateTest=False,windowsSigned=False,
                           customerReleaseReady=False,files=files,updateConfig=config,archiveSha256=release.digest(self.tested))
        (self.candidate_dir/'candidate.json').write_text(json.dumps(self.metadata))
        self.request=desktop.DesktopOperations(self.api,release.REPOSITORY,fixtures.Error).normalize(dict(action='publish',timing='now',candidate=dict(candidate(),
            manifestSha256=release.digest(self.publication/'manifest.json'),candidateSha256=release.digest(self.candidate_dir/'candidate.json'))))
        for index,path in enumerate([*self.publication.iterdir(),self.candidate_dir/'candidate.json'],1):self.assets[str(index)]=path
        self.api.release['assets']=[dict(id=int(key),name=path.name,state='uploaded',size=path.stat().st_size) for key,path in self.assets.items()]
        self.artifact=self.root/'artifact.zip'
        archive(self.artifact,{self.tested.name:self.tested.read_bytes(),self.tested.with_suffix('.json').name:json.dumps(dict(commit='a'*40,sha256=release.digest(self.tested)))})
        original=self.api.get
        def get(path):
            if path=='actions/runs/10/artifacts?per_page=100':return {'artifacts':[dict(id=40,name='desktop-'+'a'*40,expired=False,digest='sha256:'+release.digest(self.artifact))]}
            return original(path)
        def download(resource,path,maximum=release.LIMIT):
            self.downloads.append(resource);source=self.artifact if resource=='actions/artifacts/40/zip' else self.assets[resource.rsplit('/',1)[1]]
            path.write_bytes(source.read_bytes())
        self.api.get=get;self.api.download=download
        self.api.post=lambda resource,body:self.writes.append((resource,body)) or {'id':30}
        self.api.upload=lambda release_id,path:self.writes.append((release_id,path.name))
    def approve(self):
        self.env['DESKTOP_REQUEST']=json.dumps(self.request)
        with patch.dict(os.environ,self.env),patch.object(release,'validate_publication') as validation:
            release.approve(SimpleNamespace(output=self.root/'approved'),self.api)
            self.assertEqual(validation.call_count,2)
    def test_full_approval_copies_only_reviewed_files_and_writes_no_remote_state(self):
        self.approve();self.assertFalse(self.writes)
        self.assertEqual({p.name for p in (self.root/'approved').iterdir()},{'request.json',*[p.name for p in self.publication.iterdir()]})
        self.assertEqual((self.root/'output.txt').read_text(),'prepare=false\n')
    def test_first_host_preparation_keeps_the_same_verification_and_no_write_boundary(self):
        self.request['action']='prepare';self.approve()
        self.assertFalse(self.writes)
        self.assertEqual((self.root/'output.txt').read_text(),'prepare=true\n')
        self.assertIn('actions/artifacts/40/zip',self.downloads)
    def test_changed_candidate_stops_before_large_download(self):
        (self.candidate_dir/'candidate.json').write_text('{}')
        with self.assertRaisesRegex(ValueError,'review hash'):self.approve()
        self.assertEqual(len(self.downloads),1)
    def test_non_owner_or_failed_ci_stops_before_asset_download(self):
        self.env['GITHUB_TRIGGERING_ACTOR']='other'
        with self.assertRaisesRegex(ValueError,'Owner'):self.approve()
        self.assertFalse(self.downloads)
    def test_upload_creates_only_private_draft_and_small_public_receipt(self):
        release.upload(SimpleNamespace(candidate=self.candidate_dir,publication=self.publication,verification_run='10'),self.api)
        resource,body=self.writes[0];self.assertEqual(resource,'releases');self.assertTrue(body['draft']);self.assertTrue(body['prerelease'])
        receipt=json.loads((self.publication/'desktop-release.json').read_text())
        self.assertEqual(set(receipt),set(candidate()));self.assertEqual(receipt['commit'],'a'*40)
        count=len(self.writes)
        with self.assertRaisesRegex(ValueError,'Existing upload receipt'):
            release.upload(SimpleNamespace(candidate=self.candidate_dir,publication=self.publication,verification_run='10'),self.api)
        self.assertEqual(len(self.writes),count)

if __name__=='__main__':unittest.main()
