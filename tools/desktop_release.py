"""Prepare private draft assets or validate an owner-approved desktop publication.

No command publishes a GitHub release. The draft transports immutable bytes to
the separately approved host queue. Credentials never enter a receipt.
"""
from __future__ import annotations
import argparse
import base64
import hashlib
import http.client
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import tempfile
import urllib.error
import urllib.parse
import urllib.request
import zipfile

ROOT=Path(__file__).resolve().parents[1]
REPOSITORY='petetheprogrammer/cv'
LIMIT=5*1024**3
JOBS={'Windows desktop and Python','Backend and PostgreSQL migrations','Desktop and backend compatibility','Release gate'}

def require(value,message):
    if not value:raise ValueError(message)

def digest(path):
    with Path(path).open('rb') as stream:return hashlib.file_digest(stream,'sha256').hexdigest()

class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self,*args,**kwargs):return None

class GitHub:
    def __init__(self,token,*,read_only=False):
        self.token=token;self.read_only=read_only;self.opener=urllib.request.build_opener(NoRedirect)
    def request(self,resource,body=None):
        require(re.fullmatch(r'[A-Za-z0-9/_?=&.%-]+',resource),'Invalid API path')
        require(not self.read_only or body is None,'Approval mode cannot write to GitHub')
        return urllib.request.Request('https://api.github.com/repos/'+REPOSITORY+'/'+resource,
            data=None if body is None else json.dumps(body).encode(),headers={'Authorization':'Bearer '+self.token,
            'Accept':'application/vnd.github+json','X-GitHub-Api-Version':'2022-11-28','Content-Type':'application/json','User-Agent':'ApolloDesktopRelease'})
    def get(self,resource):
        try:
            with self.opener.open(self.request(resource),timeout=30) as r:data=r.read(4*1024**2+1)
        except urllib.error.HTTPError as error:
            raise github_http_error(resource,error.code) from None
        require(len(data)<=4*1024**2,'API response too large');return json.loads(data)
    def post(self,resource,body):
        # Deliberate one-shot write; never retry an uncertain create/upload.
        with self.opener.open(self.request(resource,body),timeout=30) as r:return json.loads(r.read(1024**2))
    def download(self,resource,path,maximum=LIMIT):
        # Release assets use content negotiation; Actions archive endpoints use
        # the JSON API media type to obtain their signed download redirect.
        release_asset=bool(re.fullmatch(r'releases/assets/[1-9][0-9]*',resource))
        require(release_asset or re.fullmatch(r'actions/artifacts/[1-9][0-9]*/zip',resource),'Unsupported download resource')
        req=self.request(resource)
        if release_asset:req.add_header('Accept','application/octet-stream')
        try:response=self.opener.open(req,timeout=60)
        except urllib.error.HTTPError as e:
            if e.code!=302:raise github_http_error(resource,e.code) from None
            location=e.headers.get('Location','');u=urllib.parse.urlsplit(location)
            require(u.scheme=='https' and u.port in (None,443) and not u.username and not u.password and not u.fragment and
                (u.hostname=='release-assets.githubusercontent.com' or (u.hostname or '').endswith(('.blob.core.windows.net','.actions.githubusercontent.com'))),'Untrusted download redirect')
            try:response=self.opener.open(urllib.request.Request(location),timeout=60) # no credential forwarding
            except urllib.error.HTTPError as error:
                raise ValueError(f'Artifact storage download returned HTTP {error.code}.') from None
        with response,path.open('xb') as stream:
            size=0
            while chunk:=response.read(1024**2):
                size+=len(chunk);require(size<=maximum,'Download too large');stream.write(chunk)
    def upload(self,release_id,path):
        require(not self.read_only,'Approval mode cannot upload to GitHub')
        require(type(release_id) is int and release_id>0,'Invalid release ID')
        connection=http.client.HTTPSConnection('uploads.github.com',timeout=180)
        try:
            route=f'/repos/{REPOSITORY}/releases/{release_id}/assets?name='+urllib.parse.quote(path.name,safe='')
            connection.putrequest('POST',route)
            for key,value in {'Authorization':'Bearer '+self.token,'Content-Type':'application/octet-stream','Content-Length':str(path.stat().st_size),
                              'Accept':'application/vnd.github+json','User-Agent':'ApolloDesktopRelease'}.items():connection.putheader(key,value)
            connection.endheaders()
            with path.open('rb') as stream:
                while chunk:=stream.read(1024**2):connection.send(chunk)
            response=connection.getresponse();require(response.status==201,'Upload not confirmed; inspect draft before retrying')
            return json.loads(response.read(1024**2))
        finally:connection.close()

def github_http_error(resource,status):
    # Do not echo response bodies, exception URLs or signed storage credentials.
    message=f'GitHub GET {resource.split("?",1)[0]} returned HTTP {status}.'
    if status in (403,404) and re.fullmatch(r'releases/[1-9][0-9]*',resource):
        message+=' Check that the reviewed draft still exists and this owner-only job has contents: write for draft access.'
    return ValueError(message)

def failure_message(error,command):
    if isinstance(error,ValueError):detail=str(error)
    elif isinstance(error,urllib.error.HTTPError):detail=f'GitHub request returned HTTP {error.code}.'
    elif isinstance(error,KeyError):detail='Required release metadata is missing; check the last reported stage.'
    elif isinstance(error,subprocess.SubprocessError):detail='Local release validation failed; see the validator output above.'
    else:detail='A network or local file operation failed; check the last reported stage.'
    message=('Release approval failed: ' if command=='approve' else 'Release upload failed: ')+detail
    if command=='upload':message+=' Inspect the private draft before retrying; an uncertain upload is never retried automatically.'
    return message

def verified(api,commit,run_id):
    require(re.fullmatch('[a-f0-9]{40}',commit or ''),'Invalid commit')
    require(api.get('branches/main')['commit']['sha']==commit,'Release must target current main')
    run=api.get(f'actions/runs/{int(run_id)}')
    require(run['head_sha']==commit and run['head_branch']=='main' and run['event']=='push' and run['path']=='.github/workflows/verify.yml'
            and run['head_repository']['full_name']==REPOSITORY and run['status']=='completed' and run['conclusion']=='success','Exact main verification has not passed')
    jobs=api.get(f"actions/runs/{int(run_id)}/attempts/{int(run['run_attempt'])}/jobs?per_page=100")['jobs']
    require(all(sum(j['name']==name and j.get('conclusion')=='success' for j in jobs)==1 for name in JOBS),'Required release checks missing')

def files_in_zip(path,prefix):
    result={};seen=set();total=0
    with zipfile.ZipFile(path) as archive:
        for item in archive.infolist():
            name=item.filename;parts=name.rstrip('/').split('/');total+=item.file_size
            require(total<16*1024**3 and len(seen)<100000,'Archive too large')
            require(parts and name==item.orig_filename and not any(ord(c)<32 for c in name) and not name.startswith('/') and '\\' not in name and ':' not in name
                    and not any(p in ('','.','..') or p.endswith((' ','.')) or re.match(r'(?i)^(CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\.|$)',p) for p in parts)
                    and name.lower() not in seen and ((item.external_attr>>16)&0xf000)!=0xa000,'Unsafe archive')
            seen.add(name.lower())
            if item.is_dir() or not name.startswith(prefix):continue
            with archive.open(item) as stream:result[name[len(prefix):]]=hashlib.file_digest(stream,'sha256').hexdigest()
    return result

def compare_package(archive,package):
    expected=files_in_zip(archive,'Apollo/');actual=files_in_zip(package,'lib/app/')
    require('Apollo.exe' in expected and 'python-runtime/python.exe' in expected,'Tested archive lacks portable customer runtime')
    require(all(actual.get(name)==value for name,value in expected.items()),'Release package differs from tested application bytes')
    # Velopack adds these fixed launch/metadata files; source files may not be added after CI.
    extras=set(actual)-set(expected)
    require(extras<= {'sq.version','Squirrel.exe','Apollo Beta_ExecutionStub.exe'},'Untested application files added after CI')

def candidate_files(publication,candidate):
    require(candidate['schema']==2 and candidate['channel']=='beta' and candidate['unsignedBeta'] is True and candidate['privateTest'] is False
            and candidate['windowsSigned'] is False and candidate['customerReleaseReady'] is False,'Expected reviewed beta candidate')
    version=candidate['version'];require(re.fullmatch(r'\d+\.\d+\.\d+',version),'Invalid version')
    names=['manifest.json',f'ApolloProject.Apollo-{version}-beta-full.nupkg','ApolloProject.Apollo-beta-Setup.exe']
    index=json.loads((publication/'publication.json').read_text(encoding='utf-8-sig'))
    require(index['schema']==2 and index['unsignedBeta'] is True and index['privateTest'] is False and {x['file'] for x in index['files']}==set(names)
            and len(index['files'])==3,'Invalid publication inventory')
    for item in index['files']:
        path=publication/item['file'];require(path.is_file() and not path.is_symlink() and 0<path.stat().st_size<=2147483648
                                           and path.stat().st_size==item['size'] and digest(path)==item['sha256'],'Publication changed')
        if item['file']!='manifest.json':
            match=[x for x in candidate['files'] if x['file']==item['file']]
            require(len(match)==1 and match[0]['sha256']==item['sha256'],'Candidate changed')
    return names

def validate_publication(request_path,publication=None):
    command=['powershell.exe','-NoProfile','-ExecutionPolicy','Bypass','-File',str(ROOT/'tools/Validate-DesktopRelease.ps1'),'-Request',str(request_path)]
    if publication:
        raw=json.loads((publication/'manifest.json').read_text(encoding='utf-8-sig'))
        payload=base64.b64decode(raw['payload'],validate=True)
        require(json.dumps(json.loads(payload),sort_keys=True,separators=(',',':'),ensure_ascii=False).encode()==payload,'Manifest must have the canonical representation accepted by Apollo')
        command+=['-Publication',str(publication.resolve())]
    subprocess.run(command,check=True,env={k:v for k,v in os.environ.items() if k.upper()!='PSMODULEPATH'})

def upload(args,api):
    candidate=json.loads((args.candidate/'candidate.json').read_text(encoding='utf-8-sig'))
    verified(api,candidate['commit'],args.verification_run)
    names=candidate_files(args.publication,candidate)
    receipt=args.publication/'desktop-release.json'
    require(not receipt.exists(),'Existing upload receipt; use that draft instead of creating another')
    # Pin both review metadata and signed manifest in the later owner approval.
    manifest_hash=digest(args.publication/'manifest.json');candidate_hash=digest(args.candidate/'candidate.json')
    tag=f"apollo-beta-{candidate['version']}-{manifest_hash[:12]}"
    release=api.post('releases',{'tag_name':tag,'target_commitish':candidate['commit'],'name':'Apollo Beta '+candidate['version'],
        'body':'Private delivery candidate. Host publication requires a separate reviewed approval.','draft':True,'prerelease':True})
    for name in ['publication.json',*names]:api.upload(release['id'],args.publication/name)
    api.upload(release['id'],args.candidate/'candidate.json')
    value={'schema':1,'commit':candidate['commit'],'verificationRun':str(args.verification_run),'releaseId':str(release['id']),
           'manifestSha256':manifest_hash,'candidateSha256':candidate_hash,'version':candidate['version']}
    receipt.write_text(json.dumps(value,indent=2)+'\n')
    print('Draft uploaded; nothing published to customers. Import desktop-release.json in Control Room to review timing and approve.')

def approve(args,api):
    request=json.loads(os.environ['DESKTOP_REQUEST'])
    require(os.environ['GITHUB_REF']=='refs/heads/main' and os.environ['GITHUB_ACTOR']==REPOSITORY.split('/')[0]
            and os.environ['GITHUB_TRIGGERING_ACTOR']==REPOSITORY.split('/')[0] and os.environ['GITHUB_REPOSITORY']==REPOSITORY,'Owner on main required')
    args.output.mkdir()
    request['approvalRun']=os.environ['GITHUB_RUN_ID']
    (args.output/'request.json').write_text(json.dumps(request))
    # Windows validates all fields and schedule before any large download.
    print('Validating desktop request fields.',flush=True)
    validate_publication(args.output/'request.json')
    if request['action'] not in ('publish','prepare'):return
    require(request['commit']==os.environ['GITHUB_SHA'],'Approval checkout differs from target')
    print('Checking exact main verification.',flush=True)
    verified(api,request['commit'],request['verificationRun'])
    print('Reading the reviewed private release draft.',flush=True)
    release=api.get('releases/'+request['releaseId'])
    require(release['draft'] is True and release['prerelease'] is True and release['author']['login']==REPOSITORY.split('/')[0]
            and release['target_commitish']==request['commit'],'Expected owner draft for this commit')
    with tempfile.TemporaryDirectory(prefix='apollo-release-check-') as temp:
        folder=Path(temp)
        def asset(name,maximum=LIMIT):
            matches=[x for x in release['assets'] if x['name']==name and x['state']=='uploaded']
            require(len(matches)==1 and 0<matches[0]['size']<=maximum,'Missing or oversized draft asset')
            print(f'Downloading reviewed asset: {name}.',flush=True)
            target=folder/name;api.download(f"releases/assets/{int(matches[0]['id'])}",target,maximum);return target
        candidate_path=asset('candidate.json',65536)
        require(digest(candidate_path)==request['candidateSha256'],'Candidate review hash changed')
        candidate=json.loads(candidate_path.read_text(encoding='utf-8-sig'))
        require(candidate['commit']==request['commit'] and candidate['version']==request['version'],'Candidate commit/version mismatch')
        config=json.loads((ROOT/'distribution/beta-release.json').read_text())
        require(all(candidate['updateConfig'][key]==config[key] for key in ('channel','manifestUrl','publicSpki')),'Candidate trust differs from reviewed source')
        version=candidate['version'];require(re.fullmatch(r'\d+\.\d+\.\d+',version),'Invalid version')
        for name in ['publication.json','manifest.json',f'ApolloProject.Apollo-{version}-beta-full.nupkg','ApolloProject.Apollo-beta-Setup.exe']:asset(name,16384 if name.endswith('.json') else 2147483648)
        names=candidate_files(folder,candidate)
        print('Verifying the signed manifest and publication hashes.',flush=True)
        validate_publication(args.output/'request.json',folder)
        response=api.get(f"actions/runs/{int(request['verificationRun'])}/artifacts?per_page=100")
        artifacts=[x for x in response['artifacts'] if x['name']=='desktop-'+request['commit']]
        require(len(artifacts)==1 and not artifacts[0]['expired'] and re.fullmatch('sha256:[a-f0-9]{64}',artifacts[0].get('digest','')),'Tested desktop unavailable')
        print('Downloading the exact tested CI archive.',flush=True)
        artifact=folder/'tested.zip';api.download(f"actions/artifacts/{int(artifacts[0]['id'])}/zip",artifact)
        require(digest(artifact)==artifacts[0]['digest'][7:],'Tested artifact digest mismatch')
        with zipfile.ZipFile(artifact) as z:
            archive_name='Apollo-'+request['commit']+'.zip'
            require(z.namelist().count(archive_name)==1,'Tested archive missing')
            receipt=json.loads(z.read('Apollo-'+request['commit']+'.json'))
            tested=folder/archive_name
            with z.open(archive_name) as src,tested.open('xb') as dst:
                size=0
                while block:=src.read(1024**2):
                    size+=len(block);require(size<=LIMIT,'Tested archive too large');dst.write(block)
        require(receipt['commit']==request['commit'] and digest(tested)==receipt['sha256']==candidate['archiveSha256'],'Candidate is not from the tested archive')
        print('Comparing every application file with the tested CI archive.',flush=True)
        compare_package(tested,folder/names[1])
        import shutil
        for name in ['publication.json',*names]:shutil.copyfile(folder/name,args.output/name)
    print('Rechecking main verification before completing approval.',flush=True)
    verified(api,request['commit'],request['verificationRun']) # refuse main/verification races
    if os.environ.get('GITHUB_OUTPUT'):
        with open(os.environ['GITHUB_OUTPUT'],'a') as stream:stream.write('prepare='+str(request['action']=='prepare').lower()+'\n')

def main():
    p=argparse.ArgumentParser(description=__doc__);sub=p.add_subparsers(dest='command',required=True)
    u=sub.add_parser('upload');u.add_argument('--publication',type=Path,required=True);u.add_argument('--candidate',type=Path,required=True);u.add_argument('--verification-run',required=True)
    a=sub.add_parser('approve');a.add_argument('--output',type=Path,default=Path('approved-desktop'))
    args=p.parse_args();token=os.environ.get('GH_TOKEN')
    if not token:
        spec=importlib.util.spec_from_file_location('control',ROOT/'tools/control-room/server.py');module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module);token=module.credential()
    api=GitHub(token,read_only=args.command=='approve')
    (upload if args.command=='upload' else approve)(args,api)

if __name__=='__main__':
    try:main()
    except (ValueError,KeyError,TypeError,OSError,subprocess.SubprocessError) as error:
        raise SystemExit(failure_message(error,'approve' if sys.argv[1:2]==['approve'] else 'upload')) from None
