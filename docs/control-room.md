# Apollo Control Room on PROX

Open the **Apollo Control Room** desktop shortcut to monitor GitHub CI without
keeping a Codex chat open. It runs a small local Python helper and a browser UI;
there are no AI calls or AI token costs. GitHub Actions still has its normal
runner usage. Closing the page stops its polling, while GitHub jobs and the
existing host deployment agent continue independently. Reopening the shortcut
reuses the helper or starts it again after a reboot.

## What it shows

**Local tests** in the left sidebar shows builds and tests started on PROX,
including the selected desktop checks, progress and current output. Expand
**Stages and current output** to see individual build/test stages. It refreshes
every five seconds independently of GitHub. **Workflow activity** and the top
**Checks in progress** card describe GitHub workflows; **Desktop releases**
describes customer publication, not local desktop test execution.

**Desktop releases** separately reviews and schedules Apollo Beta publications,
with pause/resume/cancel and host-reported completion. This needs the one-time
[desktop delivery setup](desktop-delivery.md); backend approvals do not update
customer desktops. Preparing a first-host artifact does not install or publish it.

- Current main commit and its matching main-push verification result.
- Recent workflows, filtered by main, pull requests, or deployment controls.
  Following latest selects a newly started run automatically. Selecting a run
  pins the detail view until following is turned back on.
- Live job/step status, duration, failures and reported step progress. Counts are
  workflow steps, not individual test cases. **Open run & live logs** and each
  job's console link open GitHub's detailed, streaming output.
- Failed jobs include a **What failed** panel with named failing tests, result
  counts, an error/source excerpt, an **Open failed step** link and a **Copy
  failure report** button. The report includes the exact run, commit and attempt
  so it can be handed to a developer without guessing which run failed. A
  timeout is described as a timeout, not a proven application defect. Skipped
  dependent jobs are shown as not run. If logs are unavailable, the GitHub link
  and next action remain available.
- Public sign-in API reachability using its HTTPS OpenID discovery document.
  This does not establish database readiness or the installed backend commit.
  The private health and owner routes remain private.
- Deployment control workflow history and schedule summaries. A passed request
  workflow means queued, not installed. New control runs publish a small
  `backend-control-RUN_ID` artifact containing only the already-validated request.
  The dashboard verifies its GitHub artifact digest and reads it without
  downloading the server package. Older deploy runs may lack this small summary;
  their GitHub links and status remain available.
- An optional imported host receipt with installed commit, pause state, pending
  request and host observation time. This is clearly labeled a snapshot. It is
  never inferred from a green workflow or an online API.

The UI refreshes every 20 seconds while visible. API reads have a 20-second
cache, and the public endpoint check has a 30-second cache. Hidden tabs pause
refreshing. If a source becomes unreachable, its last observation remains
visible with a stale/error label. **Host controls** now supports reviewed owner
approvals for deploy/register/pause/resume/cancel/status, with immediate, recurring
Eastern or scheduled timing. Single-use previews bind the exact checked main.
Polling never dispatches; the helper cannot merge/push source.
See [Host automation](host-operations.md) for the required agent upgrade,
permissions, safeguards and activation status.

When a verification run fails, keep that commit out of deployment. Read the
failure panel and open the failed step or copy its report for investigation.
After the cause is fixed, verification must pass again before deployment can be
approved. Restore, compilation, browser setup, tests and migration consistency
now have separate backend workflow steps, so a failed restore is not labeled a
test failure. Failure explanations are extracted locally from GitHub's logs by
fixed parsing rules; they do not make AI requests. Failed job logs are bounded
to 16 MiB and cached for five minutes by job ID, separate from rerun attempts.

## Install or update

Requires Windows, Python 3.12+ with `pythonw.exe`, and the user's existing Git
Credential Manager sign-in with read access to this private repository. Approvals
also require the owner's Actions dispatch permission. No new
PAT is entered in the UI. From the reviewed development checkout:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/Install-ControlRoom.ps1
```

The installer copies the allowlisted UI/helper files into a new version folder
under `%LOCALAPPDATA%\ApolloProject\ControlRoom`, restricts the directory to the
current Windows user, SYSTEM and Administrators, and creates the shortcut on
the actual Windows Desktop (including redirected Desktop locations). It opens
the dashboard by default; use `-NoLaunch` to install only. It does not modify
Apollo, Windows services, host deployment state, or GitHub credentials. Previous
UI version folders are retained. Close old dashboard tabs when updating.

The helper listens only on an ephemeral `127.0.0.1` port. Its local session
secret arrives in the launch URL fragment, is removed from the URL, and stays in
the browser's session storage. Private API requests require that secret and
validate Host and Origin. No cross-origin access, framing, arbitrary file reads
or arbitrary network proxying is supported. GitHub credentials stay in helper
memory and are never put in the browser, disk cache, URL or logs. Redirected
artifact and job-log downloads receive no GitHub authorization header. The public API check
receives no GitHub credential either.

## Host receipt

The legacy agent has a read-only GitHub token and cannot report automatically.
The upgraded agent uses limited Deployments write permission. Fresh owner-authored
reports replace routine imports; stale reports are labeled and block approvals.
Until upgrade, **How to get it** shows the read-only legacy import command.
Only a bounded, allowlisted subset is retained; backup paths, configuration and
extra properties are discarded. Importing a receipt performs no host or GitHub
operation. Its original `lastPoll` and import time are shown separately so an
old receipt cannot be mistaken for a current heartbeat.

## Verification

```powershell
python tests/unit/control_room_tests.py
python tests/unit/ci_policy_tests.py
# Optional UI verification environment; not a runtime dependency:
python -m pip install playwright==1.63.0
python -m playwright install chromium --only-shell
python tests/integration/control_room_browser.py --output artifacts/control-room-ui
```

The standard CI Python test discovery includes `control_room_tests.py`. It uses
isolated temporary state and mocked GitHub responses: cache/stale behavior,
rerun-attempt isolation, digest checks, credential isolation, local-origin/session
protection, rejected deployment endpoints and host receipt redaction. Browser
acceptance covers live steps, filters, schedule display, snapshot imports,
offline labels, actionable failures, copied reports, unavailable logs, HTML
escaping and narrow layouts with no GitHub/host connection. Clipboard writes
are intercepted in the browser test so the user's clipboard is not changed.

GitHub's [workflow jobs API](https://docs.github.com/en/rest/actions/workflow-jobs)
provides job/step state; the [workflow runs API](https://docs.github.com/en/rest/actions/workflow-runs)
provides run history. Detailed live console streaming remains in GitHub's UI.
