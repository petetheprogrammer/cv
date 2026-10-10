"""Fixed owner controls. Reading/polling never dispatches an operation."""
import base64
from datetime import datetime, timezone
import hashlib
import json
import re
import secrets
import threading
import time

JOBS = {'Windows desktop and Python', 'Backend and PostgreSQL migrations',
        'Desktop and backend compatibility', 'Release gate'}
PHASES = {'idle', 'queued', 'installing', 'healthy', 'registered', 'paused', 'failed', 'recovery', 'offline'}
DAYS = ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday']


class HostOperations:
    def __init__(self, github, repository, error):
        self.github, self.repository, self.error = github, repository, error
        self.owner = repository.split('/')[0]
        self.lock = threading.Lock()
        self.tickets = {}

    def fail(self, message):
        raise self.error(message)

    def normalize(self, value):
        if not isinstance(value, dict) or set(value) - {'action','hostId','timing','notBefore','windowStart','windowEnd',
                                                      'days','packages','allowAdditiveSchema'}:
            self.fail('Unrecognized host operation.')
        action, host = value.get('action'), value.get('hostId', 'primary')
        if action not in ('deploy','register','pause','resume','cancel','status') or not isinstance(host,str) or not re.fullmatch('[a-z][a-z0-9-]{0,31}',host):
            self.fail('Choose a supported operation and host.')
        request = dict(schema=2, action=action, hostId=host)
        packages = []
        if action in ('deploy','register'):
            request.update(timing=value.get('timing','window'), notBefore=value.get('notBefore',''),
                           windowStart=value.get('windowStart','02:00'), windowEnd=value.get('windowEnd','03:00'),
                           timeZone='Eastern Standard Time', days=value.get('days',DAYS),
                           packages=value.get('packages',[]), allowAdditiveSchema=value.get('allowAdditiveSchema',False))
            if type(request['allowAdditiveSchema']) is not bool:
                self.fail('Schema approval must be explicit.')
            if request['timing'] not in ('now','window','at'):
                self.fail('Choose a deployment schedule.')
            for field in ('windowStart','windowEnd'):
                if not isinstance(request[field],str) or not re.fullmatch(r'([01][0-9]|2[0-3]):[0-5][0-9]',request[field]):
                    self.fail('Use HH:mm for the maintenance window.')
            if request['windowStart'] == request['windowEnd'] or not isinstance(request['days'],list) or not request['days'] or any(d not in DAYS for d in request['days']) or len(set(request['days'])) != len(request['days']):
                self.fail('Choose distinct start/end times and valid days.')
            if request['timing'] == 'at':
                stamp=request['notBefore']
                if not isinstance(stamp,str) or not re.fullmatch(r'\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}(Z|[+-]\d{2}:\d{2})',stamp):
                    self.fail('The scheduled date needs seconds and an explicit time-zone offset.')
                try:
                    if datetime.fromisoformat(stamp.replace('Z','+00:00')) <= datetime.now(timezone.utc):
                        self.fail('Choose a future date.')
                except ValueError:
                    self.fail('Invalid scheduled date.')
            elif request['notBefore']:
                self.fail('A date is only used for a scheduled one-time update.')
            encoded=request['packages']
            if not isinstance(encoded,list) or len(encoded)>3:
                self.fail('Select up to three signed native packages.')
            for item in encoded:
                try:
                    if not isinstance(item,str) or len(item)>16384:
                        raise ValueError()
                    data=base64.b64decode(item,validate=True)
                    length=int.from_bytes(data[6:10],'big')
                    if not 76<=len(data)<=12288 or data[:6]!=b'APKG1\0' or not 2<=length<=4096 or 10+length+64>=len(data):
                        raise ValueError()
                    manifest=json.loads(data[10:10+length])
                    product,version=manifest['product'],manifest['version']
                    if product not in ('auto-swing','aim-engine','auto-green') or not re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9._-]{0,49}',version):
                        raise ValueError()
                    packages.append(dict(product=product,version=version,sha256=hashlib.sha256(data).hexdigest(),bytes=len(data)))
                except (ValueError,TypeError,KeyError):
                    self.fail('This is not a supported public native descriptor package.')
            if len({p['product'] for p in packages})!=len(packages):
                self.fail('Choose only one package per script.')
            if action=='register' and (not packages or request['allowAdditiveSchema']):
                self.fail('Registration needs signed packages and cannot change the schema.')
        return request,packages

    def verified_main(self):
        commit=self.github.get('branches/main')['commit']['sha']
        runs=self.github.get('actions/workflows/verify.yml/runs?branch=main&event=push&per_page=20')['workflow_runs']
        run=next((r for r in runs if r.get('head_sha')==commit),None)
        if not run:
            self.fail('Current main has no verification run yet.')
        run=self.github.get(f"actions/runs/{int(run['id'])}")
        if (run.get('head_sha')!=commit or run.get('head_branch')!='main' or run.get('event')!='push' or
            run.get('head_repository',{}).get('full_name','').lower()!=self.repository.lower() or
            run.get('path')!='.github/workflows/verify.yml' or run.get('status')!='completed' or run.get('conclusion')!='success'):
            self.fail('Current main must pass its push verification before approval.')
        jobs=self.github.get(f"actions/runs/{int(run['id'])}/attempts/{int(run['run_attempt'])}/jobs?per_page=100")['jobs']
        if any(sum(j.get('name')==name and j.get('conclusion')=='success' for j in jobs)!=1 for name in JOBS):
            self.fail('All four release checks must pass for this exact main commit.')
        return commit,str(run['id'])

    def report(self, host='primary'):
        if not re.fullmatch('[a-z][a-z0-9-]{0,31}',host):
            self.fail('Invalid host.')
        records=self.github.get(f'deployments?environment=apollo-{host}&task=apollo%3Ahost&per_page=30')
        for deployment in records:
            payload=deployment.get('payload')
            if (deployment.get('creator',{}).get('login','').lower()!=self.owner.lower() or
                deployment.get('environment')!='apollo-'+host or deployment.get('task')!='apollo:host' or
                not isinstance(payload,dict) or payload!={'schema':2,'kind':'apollo-host','hostId':host,'agentVersion':2}):
                continue
            commit=deployment.get('sha','')
            if not re.fullmatch('[a-f0-9]{40}',commit):
                continue
            statuses=self.github.get(f"deployments/{int(deployment['id'])}/statuses?per_page=1")
            if not statuses:
                continue
            status=statuses[0]
            if status.get('creator',{}).get('login','').lower()!=self.owner.lower():
                continue
            try:
                value=json.loads(status['description'])
                if not isinstance(value,list) or len(value)!=7:
                    raise ValueError()
                schema,paused,pending,phase,last_run,failure,reason=value
                if schema!=2 or type(paused) is not bool or phase not in PHASES or type(last_run) is not int or last_run<0:
                    raise ValueError()
                if pending is not None and (not isinstance(pending,str) or not re.fullmatch('[a-f0-9]{40}',pending)):
                    raise ValueError()
                if failure is not None and (type(failure) is not int or failure<0):
                    raise ValueError()
                if not isinstance(reason,str) or not re.fullmatch('[a-z_]{0,20}',reason):
                    raise ValueError()
                at=datetime.fromisoformat(status['created_at'].replace('Z','+00:00'))
                age=(datetime.now(timezone.utc)-at).total_seconds()
                if not -60<=age:
                    raise ValueError()
                expected={'installing':'in_progress','queued':'pending','failed':'failure','recovery':'error','offline':'error'}.get(phase,'success')
                if status.get('state')!=expected:
                    raise ValueError()
                return dict(hostId=host,installedCommit=commit,paused=paused,pendingCommit=pending,phase=phase,
                            lastRun=last_run,lastFailure=failure,reason=reason,reportedAt=status['created_at'],stale=age>600)
            except (ValueError,TypeError,KeyError):
                self.fail('The host report could not be verified.')
        return None

    def preview(self, value):
        request,packages=self.normalize(value)
        report=self.report(request['hostId'])
        if not report or report['stale']:
            self.fail('A fresh host report is required. Upgrade/connect the host agent first.')
        if request['action'] in ('deploy','register'):
            request['commit'],request['verificationRun']=self.verified_main()
            if request['action']=='register' and report['installedCommit']!=request['commit']:
                self.fail('Deploy current main before registering its native packages.')
        token=secrets.token_urlsafe(32)
        with self.lock:
            self.tickets={k:v for k,v in self.tickets.items() if time.monotonic()-v[0]<300}
            if len(self.tickets)>=20:
                self.fail('Too many open previews. Wait a few minutes.')
            self.tickets[token]=(time.monotonic(),request)
        summary={k:v for k,v in request.items() if k!='packages'}
        return dict(ticket=token,operation=summary,packages=packages,host=report,expiresIn=300)

    def dispatch(self,value):
        if not isinstance(value,dict) or set(value)!={'ticket'} or not isinstance(value['ticket'],str):
            self.fail('Review an operation before approving it.')
        with self.lock:
            ticket=self.tickets.pop(value['ticket'],None)
        if not ticket or time.monotonic()-ticket[0]>=300:
            self.fail('This preview expired or was already submitted. Review again.')
        request=ticket[1]
        report=self.report(request['hostId'])
        if not report or report['stale']:
            self.fail('The host report is no longer current. Review again.')
        if request['action'] in ('deploy','register'):
            commit,run=self.verified_main()
            if (commit,run)!=(request['commit'],request['verificationRun']):
                self.fail('Main or its verification changed. Review the new version.')
            if request['action']=='register' and report['installedCommit']!=commit:
                self.fail('The host version changed. Review again.')
        self.github.dispatch_host(request)
        return dict(submitted=True,message='Approval workflow submitted. Follow its result and the host report; submission does not mean installed.')
