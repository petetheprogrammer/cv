'use strict';
let localBusy = false;
async function loadLocalVerification() {
  if (localBusy) return;
  localBusy = true;
  try {
    const state = await api('/api/local-verification');
    const labels = {not_started:'No local run yet', running:'Running on PROX', passed:'Passed locally', failed:'Needs attention'};
    const coverage = state.mode === 'development' ? `Development · ${state.scope || 'all'}` : 'Release verification';
    text('local-title', (labels[state.status] || 'Status unavailable') + (state.commit ? ' · ' + coverage : ''));
    text('local-message', state.message || 'Open Apollo Local Tests to test the committed version on this PC.');
    text('local-source', state.commit ? `Commit ${sha(state.commit)} · ${date(state.updatedAt)}` : 'No Actions minutes or artifact uploads');
    const stages = state.steps || [];
    const done = stages.filter(s => s.status === 'passed').length;
    $('local-progress').max = Math.max(1, stages.length);
    $('local-progress').value = done;
    text('local-count', `${done} / ${stages.length} stages passed`);
    text('local-directory', state.directory || 'Logs and tested packages stay on PROX.');
    const rows = stages.map(stage => {
      const row = el('p', 'small');
      row.append(el('strong', '', stage.status + ' · '), document.createTextNode(stage.name));
      return row;
    });
    $('local-stages').replaceChildren(...rows);
    text('local-output', state.output || 'Stage output will appear here.');
  } catch (error) {
    text('local-title', 'Local status unavailable');
    text('local-message', error.message);
  } finally { localBusy = false; }
}
$('local-refresh').addEventListener('click', loadLocalVerification);
loadLocalVerification();
setInterval(loadLocalVerification, 5000);
