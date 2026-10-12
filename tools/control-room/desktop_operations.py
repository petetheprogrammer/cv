"""Owner-reviewed desktop publication controls; independent of backend operations."""
from datetime import datetime,timezone
import json
import re
import secrets
import threading
import time
from host_operations import HostOperations

class DesktopOperations:
    def __init__(self,github,repository,error):
        self.github,self.repository,self.error=github,repository,error
        self.base=HostOperations(github,repository,error);self.owner=repository.split('/')[0]
        self.tickets={};self.lock=threading.Lock()
    def fail(self,message):raise self.error(message)
    def normalize(self,value):
        if not isinstance(value,dict) or set(value)-{'action','hostId','timing','notBefore','windowStart','windowEnd','days','candidate'}:self.fail('Invalid desktop operation.')
        action=value.get('action');host=value.get('hostId','primary')
        if action not in ('publish','prepare','pause','resume','cancel','status') or not isinstance(host,str) or not re.fullmatch('[a-z][a-z0-9-]{0,31}',host):self.fail('Choose a desktop operation.')
        request={'schema':1,'action':action,'hostId':host}
        if host!='primary':self.fail('Only the configured primary desktop host is supported.')
        if action in ('publish','prepare'):
            schedule,_=self.base.normalize({k:v for k,v in dict(value,action='deploy').items() if k!='candidate'})
            for k in ('timing','notBefore','windowStart','windowEnd','timeZone','days'):request[k]=schedule[k]
            if action=='prepare':request.update(timing='now',notBefore='')
            candidate=value.get('candidate')
            fields={'schema','commit','verificationRun','releaseId','manifestSha256','candidateSha256','version'}
            if not isinstance(candidate,dict) or set(candidate)!=fields or candidate['schema']!=1:self.fail('Select desktop-release.json from the prepared draft upload.')
            for field,pattern in [('commit','[a-f0-9]{40}'),('verificationRun','[1-9][0-9]{0,19}'),('releaseId','[1-9][0-9]{0,19}'),
                                  ('manifestSha256','[a-f0-9]{64}'),('candidateSha256','[a-f0-9]{64}'),('version',r'\d+\.\d+\.\d+')]:
                if not isinstance(candidate[field],str) or not re.fullmatch(pattern,candidate[field]):self.fail('Invalid desktop release receipt.')
                request[field]=candidate[field]
        elif set(value)-{'action','hostId'}:self.fail('Scheduling is only used for publishing.')
        return request
    def report(self):
        for deployment in self.github.get('deployments?environment=apollo-desktop-primary&task=apollo%3Adesktop&per_page=30'):
            if (deployment.get('creator',{}).get('login','').lower()!=self.owner.lower() or deployment.get('environment')!='apollo-desktop-primary'
                or deployment.get('task')!='apollo:desktop' or deployment.get('payload')!={'schema':1,'kind':'apollo-desktop','hostId':'primary','agentVersion':1}):continue
            statuses=self.github.get(f"deployments/{int(deployment['id'])}/statuses?per_page=1")
            if not statuses:continue
            status=statuses[0]
            if status.get('creator',{}).get('login','').lower()!=self.owner.lower():continue
            try:
                schema,paused,phase,version,pending,last,reason=json.loads(status['description'])
                if (schema!=1 or type(paused) is not bool or phase not in ('paused','published','queued','publishing','failed','offline','recovery','idle') or
                    not isinstance(version,str) or not re.fullmatch(r'\d+\.\d+\.\d+|',version) or type(pending) is not int or pending<0 or
                    type(last) is not int or last<0 or not isinstance(reason,str) or not re.fullmatch('[a-z_]{0,24}',reason) or
                    not re.fullmatch('[a-f0-9]{40}',deployment.get('sha',''))):raise ValueError()
                age=(datetime.now(timezone.utc)-datetime.fromisoformat(status['created_at'].replace('Z','+00:00'))).total_seconds()
                expected={'publishing':'in_progress','queued':'pending','failed':'failure','offline':'error','recovery':'error'}.get(phase,'success')
                if age< -60 or status.get('state')!=expected:raise ValueError()
                return dict(paused=paused,phase=phase,version=version,pendingRun=pending,lastRun=last,reason=reason,
                            commit=deployment['sha'],reportedAt=status['created_at'],stale=age>600)
            except (ValueError,TypeError,KeyError):self.fail('Desktop host report could not be verified.')
        return None
    def validate_ready(self,request):
        report=self.report()
        if request['action']=='prepare':
            if report:self.fail('A desktop host already exists. Use Publish desktop release.')
            report=dict(paused=True,phase='unconfigured')
        elif not report or report['stale']:self.fail('Desktop hosting needs its one-time setup and a fresh report before approval.')
        if request['action'] in ('publish','prepare'):
            if (request['commit'],request['verificationRun'])!=self.base.verified_main():self.fail('The candidate must match current main and its passed verification.')
            release=self.github.get('releases/'+request['releaseId'])
            if release.get('draft') is not True or release.get('prerelease') is not True or release.get('author',{}).get('login')!=self.owner or release.get('target_commitish')!=request['commit']:self.fail('The uploaded draft no longer matches this reviewed release.')
        return report
    def preview(self,value):
        request=self.normalize(value);report=self.validate_ready(request);ticket=secrets.token_urlsafe(32)
        with self.lock:
            self.tickets={k:v for k,v in self.tickets.items() if time.monotonic()-v[0]<300}
            if len(self.tickets)>=20:self.fail('Too many open release reviews.')
            self.tickets[ticket]=(time.monotonic(),request)
        return dict(ticket=ticket,operation=request,host=report,expiresIn=300)
    def dispatch(self,value):
        if not isinstance(value,dict) or set(value)!={'ticket'} or not isinstance(value['ticket'],str):self.fail('Review the release before approving.')
        with self.lock:record=self.tickets.pop(value['ticket'],None)
        if not record or time.monotonic()-record[0]>=300:self.fail('Review expired or already submitted. Review again.')
        self.validate_ready(record[1]);self.github.dispatch_desktop(record[1])
        return dict(submitted=True,message='Desktop approval submitted. Watch the desktop host report for publication; CI success alone does not mean live.')
