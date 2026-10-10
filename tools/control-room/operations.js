'use strict';
let operationTicket=null;
function renderLiveHost() {
  const result=overview?.hostReport, host=result?.data;
  if(!host) return;
  const box=$('host-status');box.replaceChildren();
  const stale=result.stale||host.stale||Date.now()-Date.parse(host.reportedAt)>600000;
  box.append(badge(stale?'stale':host.phase==='offline'||host.phase==='failed'?'failure':'success',stale?'Last observed host report':'Host report connected'),
    el('h3','',host.hostId+' · '+sha(host.installedCommit)),
    facts([['Reported',date(host.reportedAt)],['State',host.phase],['Updates',host.paused?'Paused':'Resumed'],
      ['Pending',host.pendingCommit?sha(host.pendingCommit):'No queued update'],['Last approval',String(host.lastRun)],
      ['Last failure',host.lastFailure?date(host.lastFailure*1000):'None recorded']]));
  const reasons={schema_approval:'This update needs explicit approval for compatible database additions.',
    schema_review:'This migration needs separate review; automatic changes were blocked.',
    schema_history:'The database migration history differs from the tested version.',
    owner_unavailable:'The configured audit owner must be enabled, email verified, and use MFA.',
    release_conflict:'A package version already exists with different or retired metadata.',
    package_signature:'The package signature does not match the configured publisher.',
    preservation_failed:'The data preservation check failed; the transaction was rejected.',
    health_failed:'The backend did not pass its local health check.',
    poll_unavailable:'The host could not read GitHub approvals. The installed version is retained and polling will retry.',
    identity_changed:'The running files differ from the last verified version.',
    running_version:'The running version changed outside the deployment agent.',
    maintenance_failed:'Maintenance failed. The update is paused; protected host logs contain details.',
    db_interrupted:'Maintenance was interrupted. Review and approve the operation again, then resume.',
    operation_failed:'The operation failed and updates are paused. Review the approval and host evidence.'};
  if(host.reason)box.append(el('p','hint',reasons[host.reason]||host.reason.replaceAll('_',' ')));
  if(stale)box.append(el('p','hint','The host has not confirmed a current status. New approvals need a fresh report.'));
}
function invalidateOperation(){operationTicket=null;$('approve-operation').disabled=true;$('operation-preview').replaceChildren();}
function updateOperationFields(){
  const action=$('operation-action').value,timing=$('operation-timing').value,work=['deploy','register'].includes(action);
  for(const id of ['operation-timing','operation-packages'])$(id).closest('label').hidden=!work;
  for(const id of ['operation-start','operation-end'])$(id).closest('label').hidden=!work||timing!=='window';
  $('operation-at').closest('label').hidden=!work||timing!=='at';
  $('operation-schema').closest('label').hidden=action!=='deploy';
}
function easternInstant(value){
  const match=value.match(/^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2})$/);
  if(!match)throw new Error('Choose a scheduled date and time.');
  const values=match.slice(1).map(Number),base=Date.UTC(values[0],values[1]-1,...values.slice(2));
  const formatter=new Intl.DateTimeFormat('en-CA',{timeZone:'America/New_York',year:'numeric',month:'2-digit',day:'2-digit',hour:'2-digit',minute:'2-digit',hourCycle:'h23'});
  const candidates=[4,5].map(offset=>new Date(base+offset*3600000)).filter(date=>{
    const p=Object.fromEntries(formatter.formatToParts(date).map(part=>[part.type,part.value]));
    return [p.year,p.month,p.day,p.hour,p.minute].map(Number).every((n,i)=>n===values[i]);
  });
  if(candidates.length!==1)throw new Error('That Eastern time is skipped or repeated by daylight saving. Choose a different time, such as 2:00 AM after the clock change.');
  return candidates[0].toISOString().replace('.000Z','Z');
}
for(const input of document.querySelectorAll('#operation-controls input,#operation-controls select'))input.addEventListener('change',()=>{invalidateOperation();updateOperationFields();});
updateOperationFields();
$('preview-operation').addEventListener('click',async()=>{
  invalidateOperation();$('preview-operation').disabled=true;
  try {
    const action=$('operation-action').value;
    const request={action,hostId:'primary'};
    if(['deploy','register'].includes(action)){
      Object.assign(request,{timing:$('operation-timing').value,notBefore:$('operation-timing').value==='at'?easternInstant($('operation-at').value):'',
        windowStart:$('operation-start').value,windowEnd:$('operation-end').value,
        allowAdditiveSchema:action==='deploy'&&$('operation-schema').checked,packages:[]});
      const files=Array.from($('operation-packages').files);
      if(files.length>3)throw new Error('Choose up to three signed native packages.');
      for(const file of files){
        if(file.size>12288)throw new Error('Choose a public signed .apkg descriptor, up to 12 KB.');
        const bytes=new Uint8Array(await file.arrayBuffer());request.packages.push(btoa(String.fromCharCode(...bytes)));
      }
    }
    const preview=await api('/api/operations/preview',request),op=preview.operation;
    operationTicket=preview.ticket;
    const box=$('operation-preview');
    box.append(el('h3','','Review '+op.action+' on '+op.hostId),
      facts([['Installed',preview.host.installedCommit],['Target',op.commit||'Current service'],
        ['Verified run',op.verificationRun||'No new code'],['Timing',op.timing?schedule({...op,action:'deploy'}):'Next host poll'],
        ['Database changes',op.allowAdditiveSchema?'Approved nullable columns / non-unique indexes only':'No schema change approved'],
        ['Host updates',preview.host.paused?'Currently paused; resume separately':'Resumed']]));
    for(const p of preview.packages)box.append(el('p','mono',p.product+' · '+p.version+'\nSHA-256 '+p.sha256));
    if(preview.packages.length)box.append(el('p','hint','The host must verify publisher signatures. Registration does not grant customer access.'));
    box.append(el('p','hint','Approval applies only to this version and schedule. This preview expires in five minutes.'));
    $('approve-operation').disabled=false;text('operation-message','Review the operation, then approve when ready.');
  } catch(error){text('operation-message',error.message);}
  finally{$('preview-operation').disabled=false;}
});
$('approve-operation').addEventListener('click',async()=>{
  if(!operationTicket)return;
  const ticket=operationTicket;operationTicket=null;$('approve-operation').disabled=true;
  try {const result=await api('/api/operations/approve',{ticket});text('operation-message',result.message);refresh();}
  catch(error){text('operation-message',error.message);}
});
