# Historical SleetVision connector-only setup

This October 4 record describes the initial connector, not the current public
licensing configuration. For current hosting and deployment, use
[backend operations](backend-operations.md) and [backend deployments](backend-deployments.md).
Do not apply this catch-all-only setup over an existing public connector.

This runbook prepares a Windows Cloudflare connector, not a customer deployment.
Use the existing free services. Do not purchase a plan, forward router ports,
publish PostgreSQL, or route the owner dashboard as part of connector setup.
The ASP.NET Core/PostgreSQL deployment and its signing keys remain untouched.

## Installation boundary

The scripts in `server/scripts/tunnel` pin official cloudflared **2026.9.3** and
verify SHA-256 before execution:
`f096265ec2fcbe9bb6e2d64268db167ced3fcbb83d894bdb9e2fcdb26f2ea7e2`.
Windows updates are manual: review a new official release, update both checksum
pins, verify in CI, and schedule a connector-only maintenance window. Do not
silently replace an existing installation.

Read applicable repository instructions and inventory services, processes,
loopback listeners, health endpoints and protected configuration first. Record
private comparison evidence outside Git. An existing `Cloudflared` service or
installation directory must be reviewed; this installer deliberately refuses to
overwrite it. Inspect existing tunnels before creating `sleetvision-server`.
Do not attach this host to a remotely managed tunnel with unknown public routes.

From the repository, in ordinary PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/tunnel/Get-Cloudflared.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/tunnel/Connect-CloudflareAccount.ps1
```

Complete login/MFA in the browser opened by cloudflared, select `sleetvision.com`,
then click **Authorize**. Reaching the dashboard alone is not completion. A
successful login creates `%USERPROFILE%\.cloudflared\cert.pem`. Never paste this
certificate, login URLs, tunnel credentials or tokens into chat, logs or Git.
The helper consumes login output in memory instead of logging the authorization
URL. It times out after ten minutes; restart it if authorization did not finish.

An operator then lists tunnels using the official CLI, reuses an appropriate
route-free tunnel or creates `sleetvision-server`, and preserves the resulting
tunnel-specific JSON in the protected user credential directory. Capture CLI
output privately; it can contain account or connector details. Do **not** run
`tunnel route dns`, `tunnel route ip`, or add a dashboard application route.
Record existing DNS/routes before and after, using read-only account access.

In an explicitly approved administrator PowerShell window, invoke
`Install-TunnelService.ps1` with:

- `-TunnelId`: the selected tunnel UUID (not an account token).
- `-CredentialPath`: the absolute path to its existing JSON credential file.
- `-BinaryPath`: `%LOCALAPPDATA%\SleetVisionTunnel\cloudflared.exe` from the
  installing operator's profile; expand this before changing administrator user.
- `-OperatorSid`: that operator's Windows SID, not an unrelated elevated account.

No secret values are command-line arguments. Cancelled elevation performs no
service installation; inspect state before retrying any partially failed install.
Do not share raw credential-file contents when investigating an error.

The installer creates only:

- `%ProgramFiles%\SleetVisionTunnel\cloudflared.exe` (verified official binary).
- `%ProgramData%\SleetVisionTunnel\config.yml` and `tunnel-credentials.json`.
- `Cloudflared`, displayed as **SleetVision Cloudflare Tunnel**, using
  `NT AUTHORITY\LocalService`, delayed automatic startup, TCP/IP and DNS Client
  dependencies, and restart recovery after 10/30/60 seconds (reset after 24 hours;
  non-crash failure actions enabled).

Directory ACLs allow SYSTEM/Administrators full control and the installing
operator/LocalService read-execute only. The account-management certificate stays
in the operator's profile and is **not** copied to the service. The service has
only its tunnel credential. Its final config is assigned before first startup;
there is no initial unconfigured service run. No firewall rule is added.

The entire ingress configuration is a catch-all `http_status:404`: no hostname,
origin URL, backend port or private network route. Metrics/readiness listen only
on `127.0.0.1:20241`. Logging is warning-level and auto-update is disabled. A
healthy connector alone does not make Apollo accessible or ready for customers.

## Verification and controlled restart

Run the isolated, non-hardware checks from the repository root:

```powershell
.deps/ApolloPython/Scripts/python.exe -m unittest discover -s tests/tunnel -v
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/tunnel/Test-TunnelScripts.ps1
```

These parse the scripts, validate safe configuration inputs and check the real
official binary's ingress validation/matching. They also exercise hidden parent
directories (including Windows ProgramData), reject existing destinations and
reject a real temporary junction. They do not install a service,
authenticate, connect to a database or run desktop/GPU/Titan tests. The temporary
fixture contains no secrets. No application build is required.

After installation, check:

```powershell
Get-Service Cloudflared
Get-CimInstance Win32_Service -Filter "Name='Cloudflared'" |
    Select-Object Name, State, StartMode, StartName, ProcessId
Get-ItemProperty HKLM:\SYSTEM\CurrentControlSet\Services\Cloudflared -Name DelayedAutoStart
sc.exe qfailure Cloudflared
sc.exe qfailureflag Cloudflared
curl.exe --fail --silent --output NUL http://127.0.0.1:20241/ready
```

In Cloudflare's **Networking > Tunnels**, confirm `sleetvision-server` is
**Healthy**. Alternatively read its status through the authenticated account API,
keeping credentials and account identifiers out of transcripts. Local readiness
is useful but is not independent evidence of Cloudflare's reported status.
Inspect the tunnel's routes and compare DNS with the baseline: no new public
application hostname or private network route should exist.

In administrator PowerShell, restart **only** this service:

```powershell
Restart-Service -Name Cloudflared
(Get-Service Cloudflared).WaitForStatus('Running', [TimeSpan]::FromSeconds(30))
```

Confirm the connector PID changes, local `/ready` returns HTTP 200 again, and
Cloudflare returns to Healthy. Compare the backend/PostgreSQL process identities,
loopback listeners, readiness results and protected-file hashes to the baseline.
Do not restart those applications to make the connector check pass. Configured
automatic startup is not evidence of a reboot test; configured recovery is not
evidence of a forced-crash test. No reboot or crash simulation is required here.

### Host verification record — 2026-10-04

Work started from main `c19cc744b90edde76257ed3411c1e44f7c8694b3` with a clean
worktree. Browser domain authorization completed. The official pinned binary
passed checksum verification; `sleetvision-server` was created as a locally
managed tunnel. No public route, DNS record, private network route, firewall rule
or router port was added by this work.

Verified on the host:

- `Cloudflared` is Running as LocalService, with delayed automatic startup,
  TCP/IP/DNS dependencies and restart actions at 10/30/60 seconds. The recovery
  reset period is 24 hours; non-crash failure actions are enabled.
- The installed config has exactly one 404-only ingress and loopback-only
  metrics. Protected directory/credential ACL principals were checked.
- Cloudflare's authenticated tunnel API reported **healthy** before and after a
  controlled service-only restart. The connector PID changed and local `/ready`
  returned HTTP 200 again. No reboot or forced-crash recovery test was performed.
- Existing backend/database process identities, loopback listeners, readiness
  responses and protected configuration/key-file hashes matched the baseline
  after installation and after the connector restart.
- Local isolated verification: **4 Python CI-scope tests passed; 22 PowerShell /
  real-cloudflared checks passed** using the exact commands above. Application,
  desktop/GPU/Titan tests and builds were not run for this operational change.

The first installation attempt failed before mutation because a PowerShell
directory lookup did not include hidden ProgramData. The shared destination
validator now handles hidden folders while retaining ancestor reparse checks;
the added regression checks passed before the successful installation.

The owner independently checked the Cloudflare dashboard and reported
**Healthy**, one replica, version **2026.9.3**, and **No routes** for this tunnel.
Together with the installed 404-only config and absence of route-writing commands,
this confirms the connector-only setup has no published application route.

Verification limitation: this login certificate can inspect tunnel health but
cannot list zone DNS records or private network routes through the attempted
read-only APIs. A separate account-wide before/after DNS/route audit is therefore
**not verified**. The owner's tunnel-dashboard confirmation is not a claim that
all unrelated account configuration was audited. Do not add a route or migrate
the local tunnel as part of this task.

Review and hosted verification: [PR #10](https://github.com/petetheprogrammer/cv/pull/10).
Its Checks tab identifies the tested commit and actual CI outcome. The initial
commit's [hosted run](https://github.com/petetheprogrammer/cv/actions/runs/37238188294)
passed its 4 scope tests and then-current 17 tunnel checks; subsequent destination
regressions raise the tunnel count to 22. Application jobs/release gate are
intentionally skipped, not passed, on this tunnel-only PR.

Baseline: the older loopback foundation server was ready (HTTP 200). The separate
licensing-staging process was live but **not ready (HTTP 503)**; its isolated
database listener was absent before any tunnel changes. Do not interpret this
pre-existing failure as a tunnel regression or silently repair it in this task.
The subsequently authorized [staging repair](licensing-staging-recovery.md)
recovered that existing database; its separate runbook supersedes the readiness
status above and records whether service handoff is complete. The connector's
no-public-route boundary remains unchanged.
Private paths, process IDs, account identifiers, credentials and file hashes are
not included in this record.

## CI and review

The October 9 consolidation retains the full current `verify.yml` pipeline:
Windows desktop/Python and backend verification, then cross-platform contracts
and the release gate. The tunnel/staging fixture suites also run in the Windows
job. No operational-file shortcut can skip required application checks.
`tools/ci/tunnel_scope.py` remains a tested historical classifier; the workflow
does not use it to select or skip jobs. All actions remain commit-pinned and CI
has no production credentials. Earlier run outcomes above describe only their
original commits.

## Historical next steps at the time of initial setup

1. Restore readiness of the existing isolated staging deployment separately,
   preserve its keys/database and verify backups. Establish a security-supported
   Windows/update baseline, reliable power/network and application/database
   startup/recovery. A connector service does not make the user-level backend
   start automatically after reboot.
   See the [separate recovery/service verification](licensing-staging-recovery.md)
   for completed work and remaining handoff checks; do not recreate the database.
2. Before creating any public hostname, configure a Cloudflare Access self-hosted
   application for a proposed `staging.sleetvision.com`, default-deny with an
   explicit owner identity allow policy. Use an appropriate MFA-capable identity
   provider; email OTP alone must not be described as MFA. Do not add Everyone or
   Bypass rules. Use only available free features; ask before any plan change.
3. Require Access token validation at the connector/origin. Initially route an
   isolated harmless test origin, then prove owner access succeeds while unsigned
   requests and a different account are denied. Only after that review should a
   new approved route target licensing staging. Keep the database unpublished.
4. Use a loopback-only HTTPS origin with the correct trusted CA/server name;
   never use `noTLSVerify`. Review the ASP.NET public HTTPS issuer, explicit trusted
   proxy/forwarded-header settings, secure cookies and browser PKCE callbacks.
   Update the desktop's public issuer and pinned public lease key for that
   environment without regenerating private signing keys. Native API traffic
   also needs an Access-compatible owner test flow; do not embed a shared Access
   service token in the customer client.
5. Verify public TLS, Access denial, sign-in, health, lease expiry, redaction,
   backup/restore and service recovery. Public paid launch remains blocked by the
   unfinished commercial engine, identity hardening, billing, delivery/updater
   and other requirements in [backend operations](backend-operations.md).

Official references: [Windows service setup](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/do-more-with-tunnels/local-management/as-a-service/windows/),
[locally managed tunnel creation](https://developers.cloudflare.com/tunnel/features/locally-managed-tunnels/create-local-tunnel/),
[configuration](https://developers.cloudflare.com/tunnel/features/locally-managed-tunnels/configuration-file/),
[downloads and Windows updates](https://developers.cloudflare.com/cloudflare-one/networks/connectors/cloudflare-tunnel/downloads/),
[Access self-hosted applications](https://developers.cloudflare.com/cloudflare-one/access-controls/applications/http-apps/self-hosted-public-app/).
