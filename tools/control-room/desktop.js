'use strict';
let desktopTicket=null;
function renderDesktopHost(){
  const result=overview?.desktopReport,host=result?.data,box=$('desktop-host-status');box.replaceChildren();
  if(!host){box.append(el('p','hint','Desktop hosting has not reported yet. Complete its one-time setup before approving releases.'));return;}
  const stale=result.stale||host.stale||Date.now()-Date.parse(host.reportedAt)>600000;
  box.append(badge(stale?'stale':['failed','offline','recovery'].includes(host.phase)?'failure':'success',stale?'Last observed report':host.phase),
    facts([['Last published version',host.version||'None'],['Publication queue',host.paused?'Paused':'Resumed'],['Queued approval',host.pendingRun||'None'],['Reported',date(host.reportedAt)]]));
  if(host.reason)box.append(el('p','hint',({window_missed:'The chosen window was missed. Review a new publication time.',poll_unavailable:'The host could not reach GitHub. It will retry.',origin_unavailable:'The update service could not be verified.',switch_interrupted:'An interrupted publication was recovered; review before resuming.',replay:'An older or conflicting release was rejected.'})[host.reason]||'Publication stopped: '+host.reason.replaceAll('_',' ')));
}
function invalidateDesktop(){desktopTicket=null;$('approve-desktop').disabled=true;$('desktop-preview').replaceChildren();}
function desktopFields(){
  const action=$('desktop-action').value,work=['publish','prepare'].includes(action),timing=$('desktop-timing').value;
  $('desktop-candidate').closest('label').hidden=!work;
  $('desktop-timing').closest('label').hidden=action!=='publish';
  for(const id of ['desktop-start','desktop-end'])$(id).closest('label').hidden=action!=='publish'||timing!=='window';
  $('desktop-at').closest('label').hidden=action!=='publish'||timing!=='at';
}
for(const input of document.querySelectorAll('#desktop-controls input,#desktop-controls select'))input.addEventListener('change',()=>{invalidateDesktop();desktopFields();});
desktopFields();
$('preview-desktop').addEventListener('click',async()=>{
  invalidateDesktop();$('preview-desktop').disabled=true;
  try{
    const request={action:$('desktop-action').value,hostId:'primary'};
    if(['publish','prepare'].includes(request.action)){
      const file=$('desktop-candidate').files[0];if(!file||file.size>4096)throw new Error('Select the small desktop-release.json receipt from the prepared upload.');
      const timing=request.action==='prepare'?'now':$('desktop-timing').value;
      Object.assign(request,{candidate:JSON.parse(await file.text()),timing,
        notBefore:timing==='at'?easternInstant($('desktop-at').value):'',windowStart:$('desktop-start').value,windowEnd:$('desktop-end').value});
    }
    const preview=await api('/api/desktop/preview',request),op=preview.operation;
    desktopTicket=preview.ticket;
    $('desktop-preview').append(el('h3','','Review '+op.action),facts([['Version',op.version||'Unchanged'],['Source',op.commit||'No new release'],['Verification',op.verificationRun||'No build'],
      ['Timing',op.timing?schedule({...op,action:'deploy'}):'Next host poll'],['Signed manifest',op.manifestSha256||'Unchanged'],['Host queue',preview.host.paused?'Paused — resume separately':'Resumed']]));
    $('approve-desktop').disabled=false;text('desktop-message',op.action==='prepare'?'Prepare reviewed files for one-time host setup. This does not install or publish them. Approval expires in five minutes.':'Review the source and schedule. This approval expires in five minutes.');
  }catch(error){text('desktop-message',error.message);}finally{$('preview-desktop').disabled=false;}
});
$('approve-desktop').addEventListener('click',async()=>{
  if(!desktopTicket)return;const ticket=desktopTicket;desktopTicket=null;$('approve-desktop').disabled=true;
  try{const result=await api('/api/desktop/approve',{ticket});text('desktop-message',result.message);refresh();}catch(error){text('desktop-message',error.message);}
});
