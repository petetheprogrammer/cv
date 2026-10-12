'use strict';
const $ = id => document.getElementById(id);
const GITHUB = 'https://github.com/petetheprogrammer/cv';
const names = {success:'Passed', failure:'Failed', in_progress:'Running', queued:'Queued', pending:'Pending', waiting:'Waiting', requested:'Requested', completed:'Finished', cancelled:'Cancelled', skipped:'Skipped', timed_out:'Timed out', action_required:'Needs attention', neutral:'Not confirmed', stale:'Last observed'};
const symbols = {success:'✓', failure:'×', in_progress:'◉', queued:'○', pending:'○', waiting:'○', skipped:'–', cancelled:'–', timed_out:'!'};
let session = new URLSearchParams(location.hash.slice(1)).get('session');
try { if (session) sessionStorage.setItem('apolloSession', session); else session = sessionStorage.getItem('apolloSession'); } catch {}
history.replaceState(null, '', location.pathname);
let overview = null, selected = null, filter = 'all', following = true, busy = false, detailsBusy = false;
let detailFingerprint = '';
const openJobs = new Map();

function el(tag, cls, text) { const node = document.createElement(tag); if (cls) node.className = cls; if (text != null) node.textContent = text; return node; }
function put(id, ...nodes) { $(id).replaceChildren(...nodes); }
function text(id, value) { $(id).textContent = value; }
function status(value) { return value.status === 'completed' ? (value.conclusion || 'completed') : (value.status || 'pending'); }
function badge(value, label) { const known = Object.hasOwn(names,value) ? value : 'neutral'; return el('span','badge '+known,label || names[known]); }
function link(label, url, cls='text-link') { const a=el('a',cls,label); a.href = url.startsWith(GITHUB+'/') ? url : GITHUB+'/actions'; a.target='_blank'; a.rel='noopener noreferrer'; return a; }
function age(value) { if(!value)return 'Not observed'; const minutes=Math.max(0,Math.floor((Date.now()-Date.parse(value))/60000)); if(!Number.isFinite(minutes))return 'Time unavailable'; if(minutes<1)return 'Just now'; if(minutes<60)return minutes+'m ago'; if(minutes<1440)return Math.floor(minutes/60)+'h ago';return Math.floor(minutes/1440)+'d ago'; }
function date(value) { if(!value)return 'Not recorded'; const parsed=new Date(value); if(Number.isNaN(parsed.getTime()))return 'Time unavailable';return new Intl.DateTimeFormat('en-US',{month:'short',day:'numeric',hour:'numeric',minute:'2-digit',timeZone:'America/New_York',timeZoneName:'short'}).format(parsed); }
function duration(start,end) { if(!start || Date.parse(start)<100000)return ''; const seconds=Math.max(0,Math.round(((end?Date.parse(end):Date.now())-Date.parse(start))/1000)); if(!Number.isFinite(seconds))return '';return seconds<60?seconds+'s':Math.floor(seconds/60)+'m '+seconds%60+'s'; }
function sha(value) {return (value || 'unknown').slice(0,7);}
async function api(path, body) {
  if(!session)throw new Error('Open Apollo Control Room from the desktop shortcut to connect.');
  const options={headers:{'X-Apollo-Dashboard':session},cache:'no-store',signal:AbortSignal.timeout(45000)};
  if(body!==undefined){options.method='POST';options.headers['Content-Type']='application/json';options.body=JSON.stringify(body);}
  const response=await fetch(path,options);const result=await response.json();if(!response.ok)throw new Error(result.error || 'The dashboard could not load this result.');return result;
}
function rows(){if(!overview)return [];const combined=[...(overview.activity.data || []),...(overview.mainRuns.data || []),...(overview.deployments.data || [])];return [...new Map(combined.map(r=>[r.id,r])).values()].sort((a,b)=>b.id-a.id);}
function filtered(){return rows().filter(r=>filter==='all'||filter==='main'&&r.head_branch==='main'||filter==='pr'&&r.event==='pull_request'||filter==='deploy'&&['.github/workflows/backend-deployment.yml','.github/workflows/host-operations.yml'].includes(r.path));}
function setFollow(value){following=value;$('follow').setAttribute('aria-pressed',String(value));text('follow',value?'● Following latest':'Follow latest');}
function choose(id){selected=id;detailFingerprint='';renderRuns();loadDetails();}
function renderRuns(){
  const values=filtered();const container=$('runs');const position=container.scrollTop;container.replaceChildren();
  if(!values.length){container.append(el('div','empty',overview?.activity.error?'Activity is unavailable. The dashboard will retry.':'No recent runs in this view.'));return;}
  for(const run of values){
    const row=el('button','run-item'+(run.id===selected?' selected':''));row.type='button';row.setAttribute('aria-pressed',String(run.id===selected));
    const top=el('div','run-top');top.append(badge(status(run)),el('span','small',age(run.created_at)));
    const meta=el('div','run-meta');meta.append(el('span','branch','↳ '+run.head_branch),el('span','mono',sha(run.head_sha)));
    row.append(top,el('div','run-title',run.display_title || run.message || run.name),meta);
    row.addEventListener('click',()=>{setFollow(false);choose(run.id);});container.append(row);
  }
  container.scrollTop=position;
}
function renderSummary(){
  const current=overview.main.data;const main=(overview.mainRuns.data || []).find(r=>r.head_sha===current);
  text('main-title',current?sha(current):'Unavailable');$('main-title').classList.add('mono');
  text('main-sub',main?.message || 'Current source on main');
  if(overview.main.stale || overview.mainRuns.stale)put('main-check',badge('neutral','Status not current'));
  else if(main)put('main-check',badge(status(main)),link('View main checks ↗',main.url));
  else put('main-check',badge('queued','Awaiting checks'));
  const active=rows().filter(r=>r.status!=='completed');text('active-title',overview.activity.data?String(active.length):'—');text('active-sub',active.length?active.map(r=>r.name).filter((v,i,a)=>a.indexOf(v)===i).join(' · '):'No workflows currently running');
  if(overview.activity.stale)text('active-sub','Last observed · reconnecting to GitHub');
  const health=overview.health;
  text('health-title',health.stale?'Unconfirmed':health.data?.online?'Online':'Checking…');$('health-title').className='card-value'+(!health.stale&&health.data?.online?' green':'');
  text('health-sub',health.stale?'Last check could not reach the public service':health.data?`api.sleetvision.com · ${health.data.milliseconds} ms`:'api.sleetvision.com');
  const errors=['activity','main','mainRuns','deployments'].map(k=>overview[k]?.error).filter(Boolean);
  $('error').hidden=!errors.length;text('error',[...new Set(errors)].join(' '));
  put('connection',document.createTextNode(errors.length?'Reconnecting':'● Live'));$('connection').className='badge '+(errors.length?'waiting':'success');
  text('updated','Last observed '+date(overview.activity.observedAt));
  renderDeployment();
}
function renderDeployment(){
  const latest=[...(overview.deployments.data||[]),...(overview.hostOperations?.data||[])].sort((a,b)=>b.id-a.id)[0];const box=$('approval');box.replaceChildren();
  if(!latest){box.append(el('h3','',overview.deployments.error?'Approval history unavailable':'No approvals yet'));}
  else {const s=status(latest);box.append(badge(overview.deployments.stale?'neutral':s,s==='success'?'Request workflow passed':names[s]));box.append(el('h3','',latest.display_title||'Backend deployment controls'),el('p','',date(latest.created_at)+' · '+sha(latest.head_sha)));
    box.append(el('p','hint','A passed request workflow does not confirm that the host has installed the update.'));
    const button=el('button','quiet-button','Inspect this request →');button.addEventListener('click',()=>{setFollow(false);choose(latest.id);$('activity').scrollIntoView({behavior:'smooth'});});box.append(button);
  }
  renderHost(overview.host);
  if(typeof renderLiveHost==='function')renderLiveHost();
  if(typeof renderDesktopHost==='function')renderDesktopHost();
}
function facts(pairs){const dl=el('dl','host-facts');for(const [name,value] of pairs){dl.append(el('dt','',name),el('dd','',value));}return dl;}
function renderHost(receipt){
  const box=$('host-status');box.replaceChildren();
  if(!receipt||receipt.error){box.append(badge('neutral','Not connected'),el('h3','','Installed version unconfirmed'),el('p','',receipt?.error || 'Import the host agent’s receipt to see the installed commit, pause state, and queued schedule.'));return;}
  const s=receipt.status;box.append(badge('neutral','Imported snapshot'),el('h3','',s.installed?'Installed '+sha(s.installed.commit):'No installed commit in receipt'));
  box.append(el('p','',s.lastStatus),facts([['Host observed',date(s.lastPoll)],['Imported',date(receipt.importedAt)],['Install control',s.paused?'Paused':'Resumed'],['Pending',s.pending?sha(s.pending.commit):'No queued update'],['Installed at',date(s.installed?.deployedAt)]]));
  if(s.pending)box.append(el('div','schedule',schedule(s.pending)));
  box.append(el('p','hint','This is a saved observation. It does not automatically track later host changes.'));
}
function schedule(r){if(r.action!=='deploy')return 'Control operation: '+r.action;if(r.timing==='now')return 'Next successful host poll, subject to pause and safety checks.';if(r.timing==='at')return 'Scheduled: '+date(r.notBefore)+' (one-hour start window)';return `${r.windowStart}–${r.windowEnd} · ${r.timeZone} · ${(r.days||[]).join(', ')}`;}
function failurePanel(run,job){
  const result=job.failure;const data=result?.data;const panel=el('section','failure-summary');
  panel.append(el('p','eyebrow','WHAT FAILED'),el('h3','',data?.title || job.name+' failed'));
  panel.append(el('p','',data?.explanation || result?.error || 'The job reported a failure. Open its log to inspect the error.'));
  if(data&&result.stale)panel.append(el('p','hint','Log refresh unavailable; showing the last extracted error. '+(result.error||'')));
  if(data?.counts){const c=data.counts;panel.append(el('div','failure-counts',`${c.failed} failed · ${c.passed} passed · ${c.skipped} skipped (${c.total} tests)`));}
  if(data?.tests?.length){
    const tests=el('ul','failed-tests');for(const test of data.tests){
      let label=test;const flow=test.match(/NativeBrowserTests\.Chromium_form_submission.+flow: "([^"]+)"/);
      if(flow)label='Browser → Apollo sign-in ('+(flow[1]==='policy'?'consent-policy scenario':flow[1])+')';
      tests.append(el('li','',label));
    }panel.append(tests);
  }
  panel.append(el('strong','next-label','What to do'),el('p','',data?.nextAction || 'Keep this commit out of deployment. Inspect the failed job, fix the cause, then run verification again.'));
  const step=data?.steps?.[0] || job.steps.find(s=>['failure','timed_out','action_required'].includes(s.conclusion));
  const url=job.url+(step?.number?'#step:'+step.number+':1':'');
  const actions=el('div','failure-actions');const copy=el('button','button secondary','Copy failure report');
  const report=[`Apollo verification failure`, `Run: ${run.url}`, `Commit: ${run.head_sha}`, `Attempt: ${run.run_attempt}`, `Job: ${job.name}`, `Step: ${step?.name || 'See job log'}`,data?.title||'Job failed',...(data?.tests||[]),data?.counts?JSON.stringify(data.counts):'',data?.excerpt||result?.error||'Details unavailable. Open the job log.'].filter(Boolean).join('\n');
  copy.addEventListener('click',async()=>{try{await navigator.clipboard.writeText(report);copy.textContent='Report copied';}catch{const fallback=el('textarea','copy-report');fallback.value=report;fallback.readOnly=true;fallback.setAttribute('aria-label','Failure report to copy');panel.append(fallback);fallback.focus();fallback.select();copy.textContent='Select and copy report below';}});
  actions.append(copy,link('Open failed step ↗',url));panel.append(actions);
  if(data?.excerpt){const details=el('details','error-excerpt');details.append(el('summary','','Technical error and source location'),el('pre','',data.excerpt));panel.append(details);}
  return panel;
}
async function loadDetails(){
  if(!selected||detailsBusy)return;const id=selected;detailsBusy=true;
  try {const result=await api('/api/runs/'+id);if(id!==selected)return;renderDetails(result);}
  catch(error){if(id===selected){const notice=el('div','notice error detail-notice',error.message);$('run-detail').replaceChildren(notice,link('Open this run on GitHub ↗',GITHUB+'/actions/runs/'+id));}}
  finally {detailsBusy=false;if(id!==selected)loadDetails();}
}
function renderDetails(result){
  const fingerprint=JSON.stringify(result);if(fingerprint===detailFingerprint)return;detailFingerprint=fingerprint;
  const box=$('run-detail');box.replaceChildren();if(!result.data){box.append(el('div','empty',result.error || 'This run is not available.'));return;}
  const {run,jobs,request}=result.data;const header=el('div','detail-header');header.append(el('p','eyebrow',run.name+' / #'+run.run_number+' / ATTEMPT '+run.run_attempt));
  const heading=el('div','detail-heading');heading.append(el('h3','',run.display_title || run.message || run.name),badge(status(run)));header.append(heading);
  const meta=el('div','detail-meta');meta.append(el('span','','↳ '+run.head_branch),el('span','mono',sha(run.head_sha)),el('span','',date(run.run_started_at||run.created_at)));header.append(meta);
  const links=el('div','detail-links');links.append(link('Open run & live logs ↗',run.url,'button secondary'),link('View commit ↗',GITHUB+'/commit/'+run.head_sha));header.append(links);
  const steps=jobs.flatMap(j=>j.steps);const done=steps.filter(s=>s.status==='completed').length;
  const track=el('div','progress-track');const fill=el('div','progress-fill');fill.style.width=(steps.length?done/steps.length*100:0)+'%';track.append(fill);header.append(track);
  const progress=el('div','step-progress');progress.append(el('span','',`${done} / ${steps.length} reported steps finished`),el('span','','Jobs include builds, tests and packaging'));header.append(progress);box.append(header);
  if(result.stale)box.append(el('div','notice detail-notice','Connection interrupted. Showing the last observed result from '+date(result.observedAt)+'.'));
  for(const job of jobs)if(['failure','timed_out','action_required'].includes(job.conclusion))box.append(failurePanel(run,job));
  if(run.path==='.github/workflows/backend-deployment.yml'){
    const info=el('div','notice detail-notice','This workflow submits an owner-approved request. Installation is confirmed separately by the host receipt.');
    if(request?.data){info.append(el('p','schedule',`${request.data.action.toUpperCase()} · ${schedule(request.data)}`));}
    else if(status(run)==='success'){info.append(el('p','small',request?.error || 'This older run has no small schedule summary. Open the workflow to inspect its request.'));}box.append(info);
  }
  const jobList=el('div','jobs');
  for(const job of jobs){
    const key=run.id+':'+run.run_attempt+':'+job.id;const wrapper=el('details','job');const s=status(job);
    wrapper.open=openJobs.has(key)?openJobs.get(key):['in_progress','failure','timed_out','action_required'].includes(s);
    wrapper.addEventListener('toggle',()=>openJobs.set(key,wrapper.open));
    const summary=el('summary','');summary.append(el('span','job-name',job.name),el('span','job-time',duration(job.started_at,job.completed_at)),badge(s));wrapper.append(summary);
    const list=el('ul','steps');for(const step of job.steps){const state=status(step);const row=el('li','step '+state);row.append(el('span','step-symbol',symbols[state]||'○'),el('span','',step.name),el('span','step-duration',step.status==='queued'?'':duration(step.started_at,step.completed_at)));list.append(row);}
    if(!job.steps.length)list.append(el('li','step',s==='skipped'?'Skipped: this job did not run. Check its prerequisite jobs.':'Waiting for a runner or prerequisite job.'));
    wrapper.append(list,link('View this job’s live console ↗',job.url,'text-link job-log'));jobList.append(wrapper);
  }
  if(!jobs.length)jobList.append(el('div','empty','No job results yet. Waiting for GitHub to start the workflow.'));
  box.append(jobList);
}
async function refresh(){
  if(busy)return;busy=true;$('refresh').disabled=true;
  try {
    overview=await api('/api/overview');renderSummary();const visible=filtered();
    if(following&&visible.length)selected=visible[0].id;else if(!selected&&visible.length)selected=visible[0].id;
    renderRuns();await loadDetails();
  }catch(error){$('error').hidden=false;text('error',error.message);text('connection','Disconnected');$('connection').className='badge waiting';}
  finally{busy=false;$('refresh').disabled=false;}
}
for(const button of document.querySelectorAll('[data-filter]'))button.addEventListener('click',()=>{filter=button.dataset.filter;for(const b of document.querySelectorAll('[data-filter]'))b.classList.toggle('selected',b===button);setFollow(true);const values=filtered();selected=values[0]?.id||null;renderRuns();if(selected)loadDetails();else put('run-detail',el('div','empty large','No runs in this view.'));});
$('refresh').addEventListener('click',refresh);
$('follow').addEventListener('click',()=>{setFollow(!following);if(following){const values=filtered();if(values.length)choose(values[0].id);}});
$('receipt-help').addEventListener('click',()=>$('help').showModal());$('close-help').addEventListener('click',()=>$('help').close());
$('import-receipt').addEventListener('click',()=>$('receipt-file').click());
$('receipt-file').addEventListener('change',async()=>{const file=$('receipt-file').files[0];if(!file)return;try{if(file.size>32768)throw new Error('Choose a host status JSON file under 32 KB.');const value=JSON.parse((await file.text()).replace(/^\uFEFF/,''));const receipt=await api('/api/host-receipt',value);if(overview)overview.host=receipt;renderHost(receipt);text('receipt-message','Host snapshot imported. No deployment or service changes were made.');}catch(error){text('receipt-message',error.message);}finally{$('receipt-file').value='';}});
function clock(){text('clock',new Intl.DateTimeFormat('en-US',{weekday:'short',hour:'numeric',minute:'2-digit',timeZone:'America/New_York',timeZoneName:'short'}).format(new Date()));}
clock();setInterval(clock,30000);refresh();setInterval(()=>{if(!document.hidden)refresh();},20000);document.addEventListener('visibilitychange',()=>{if(!document.hidden)refresh();});
