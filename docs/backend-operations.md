# Licensing/support staging, CI and recovery

## Local owner-report and product update - October 10

The owner dashboard now shows customer email and PC name, labeled hardware/app
fields, the observed IP at collection, and expandable device/record identifiers.
It defaults to the latest retained report per account/PC; Show report history
restores older snapshots. Email search and the existing hardware/version/script
filters are combined; lists remain bounded to 100 rows. The displayed device key
is an Apollo registration identity, not a hardware serial number. Private access,
MFA, retention and view auditing are unchanged.

Owner report, account, key and sign-in-check dates use America/New_York Eastern
time, e.g. `Oct 10, 2026 at 12:46 PM EDT`. Winter dates use EST and daylight-saving
transitions use the offset at the recorded instant. Database timestamps and
license deadlines remain UTC. No browser setting or fixed UTC-5 offset changes
security calculations.

Backend initialization now seeds Aim Engine and Auto Green alongside Auto Swing.
Keys, menu capabilities and run leases remain product-specific; see
[separate script licenses](licensed-products.md). This section describes local
source and tests only; the host will retain its old UI/catalog until the approved
backend deployment runs.

## Current host operation - October 8 public testing

Customer testing now uses `https://api.sleetvision.com/`; browser login is
`/account/login`. The owner dashboard remains private at
`https://localhost:7443/owner`, including the bounded `/owner/sign-in-checks`
diagnostic page. Public owner/health routes intentionally return 404.
Backend/admin, ingress and PostgreSQL still bind only to loopback; no firewall or
router exposure was added. The separate pre-existing private relay is retained
until the PROX native flow passes. The older foundation deployment was not changed.

The backend, database and tunnel have automatic Windows startup and restart
recovery (10/30/60 seconds, reset after 24 hours). A normal maintenance restart
from an elevated PowerShell uses `Restart-Service ApolloLicensingStaging`, then
checks `https://localhost:7443/health/live` and `/health/ready` for genuine
`ok`/`ready`. Restart only `Cloudflared` when applying a reviewed tunnel change;
check its loopback metrics `/ready`, the public account login/discovery, website,
and updater Access redirect afterward. Do not restart PostgreSQL unnecessarily.
Controlled backend and tunnel restarts passed; reboot/crash recovery is not claimed.

For emergency public rollback, remove only the new API ingress rule by restoring
the reviewed pre-change tunnel configuration, then restart Cloudflared and check
the updater. Any remaining API DNS then reaches the preserved catch-all 404.
The local reviewed `Apply-ReviewedTunnel.ps1 -Rollback` helper refuses to overwrite
an intervening tunnel change. Retain the compatible backend binary/additive schema
and existing keys; do not run Down migrations or restore an old database over
new writes. Private configuration rollback is a separate reviewed operation.

The one-time/private install and upgrade helpers must not be rerun against the
now-public-mode configuration. A guarded public-to-public upgrade process remains
to be implemented. Keep host-specific configuration, backup paths and keys out of
Git. The current public trust certificate expires December 31, 2026: renew the
origin TLS certificate/trust through a controlled operation before then; do not
rotate lease or account-signing keys as a side effect.

See [deployment evidence](backend-verification.md) and the
[PROX handoff](PROX-PUBLIC-LICENSING-HANDOFF.txt). Off-PC recovery is owner-deferred;
this is public testing, not approval to distribute an unfinished paid product.

## Public testing transition (October 8)

The owner now authorizes the customer-authenticated `api.sleetvision.com` route
and reports real email verification/reset plus authenticator enrollment. The
current rollout status/evidence must be read in
[public licensing hosting](public-licensing-hosting.md); authorization alone does
not mean deployment succeeded. Off-PC backup is explicitly deferred again for
this production-testing rollout, despite the usual launch checklist. Retain
fresh restore-tested host-local backups and flag the single-PC recovery risk.

After all candidate CI checks pass, publish to a new versioned directory, then
run `Backup-VerifyStaging.ps1` for that exact candidate. Do not reuse a snapshot
after accounts/MFA/keys/configuration change. Prepare the public origin with:

```powershell
./server/scripts/Enable-PublicLicensing.ps1 -Root <protected-root> -CandidateDirectory <new-published-candidate> -VerifiedBackup <fresh-verified-backup> -CheckOnly
# Review protected candidate and backup evidence. Run the same command elevated
# without -CheckOnly for the explicit owner-approved service transition.
```

This uses the unchanged private upgrade helper first, then a separate guarded
public configuration transition. It preserves existing database/signing material
and verifies loopback health, public issuer, ingress rejection, controlled
restart and neighboring services. Its receipt is `public-origin.json` under the
protected backup. It changes neither DNS nor tunnel rules. Add only the approved
hostname to the existing tunnel *after* origin verification, preserving the
updater's Access rule and catch-all 404. Use HTTPS origin 127.0.0.1:7444, verified
localhost TLS and a copy of the public certificate as connector `caPool`; never
give the connector the PFX. Keep owner/admin on 7443 and PostgreSQL on loopback.

Preserve the existing endpoint **name**, not just its URL: the host uses
`LocalHttp` for its HTTPS admin listener because it overrides the bundled
default of that name. Renaming it to `Admin` leaves the default in ASP.NET's
merged configuration. Public startup correctly rejects that third listener.
The transition now retains the name and checks the candidate's shipped
`appsettings.json`; unreviewed environment-specific JSON is rejected. No
listener/security guard is relaxed.

If public tests fail, remove/disable only the new hostname rule first, then
restore the protected private config and compatible binary. Do not reverse
schema migrations destructively, rotate signing keys, or remove the existing
private PROX relay until public native testing succeeds. New native builds need
the final issuer and unchanged lease SPKI; production mode never enables owner
bypass. The commercial native engine remains a separate release blocker.

Sign-in support: older desktop builds expose a random support reference and fixed
result codes in Privacy & device details. The current local build removes that
dialog, so those diagnostics have no desktop entry point. Never ask for
credentials or callback URLs.
Match it at local `/owner/sign-in-checks` (owner/MFA required when configured,
public ingress denied). Its transient buffer is not an account/profile database.
It expires after 20 minutes and holds at most 128 outcomes; restarts clear it.

---

MLB menu update: deploy the matched desktop/backend to private staging before
testing Auto Swing. No migration, key rotation or public route is required.
Use the guarded backup/restore and staging upgrade procedures below; an older
backend without `/api/menus/authorize` leaves the new menu locked. After sign-in,
redeem an owner-issued Auto Swing key for this PC in Account, then
click Auto Swing. Existing active entitlements also work. Do not grant test
access by changing real database rows or enabling a release bypass. Menu access
is short-lived UI authorization, not permission to run the unfinished native
engine; see [the exact contract](commercial-package-boundary.md#licensed-mlb-menu).

Public hosting/manual-key preparation now has its own
[deployment and acceptance guide](public-licensing-hosting.md). New source supports
Identity email/recovery/MFA and manual redemption, now upgraded on the private
loopback-only deployment, not externally accepted. The free sending domain is
verified and protected mail activation/restart passed; real inbox delivery,
owner MFA acceptance and deferred second-PC backups remain unfinished. Preserve
the private deployment. Private-only service scripts must not be
used to bypass the new public-hosting transition checks.

Updated 2026-10-07. See [verification evidence](backend-verification.md) for what
actually ran. This is not authorization to expose a public service or promote
an untested customer build.

The optional [SleetVision Discord integration](discord-community.md) is disabled
by default. Its additive migration/background worker neither deploys nor enables
billing. Preserve its role-removal queue when rolling back a future deployment.

For preserving and repairing an existing licensing deployment, use the
[staging recovery/service runbook](licensing-staging-recovery.md). Do not run
`New-Staging.ps1` against an existing deployment or use a fresh empty database to
work around a failed readiness check. That runbook records actual host status,
service handoff requirements and a restore test of the real staging backup.

## Prepare separate staging on Windows

Use the installed .NET 10.0.401 SDK and PostgreSQL 17.11 binaries. From the repo:

```powershell
$dotnet = "$env:LOCALAPPDATA\Microsoft\dotnet\dotnet.exe"
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/New-Staging.ps1 -Root D:\ApolloLicensingStaging
```

The target must be NEW. This provisions a separate loopback PostgreSQL cluster
on 15432, least-privilege application login, schema, native OAuth client, separate
signing/encryption/lease keys, and a 90-day development HTTPS certificate. It
does not modify the older D:\ApolloServer database, its running executable,
firewall rules, services, or certificate trust. The generated JSON contains the
staging database password and must stay under its current-user/SYSTEM ACL; the
PostgreSQL administrator password is additionally stored using current-user DPAPI.
Do not copy this directory into Git, artifacts, or a customer's installation.

To use the local browser flow, inspect the development certificate fingerprint
and explicitly approve importing ONLY https-public.cer into the current user's
Trusted Root Certification Authorities. Never import a downloaded server's
private PFX or disable certificate verification. The desktop uses normal Windows
HTTPS validation and a separately pinned lease-signing public key.

Provision your owner account locally without typing a password into chat/logs:

```powershell
$env:APOLLO_SERVER_CONFIG = 'D:\ApolloLicensingStaging\apollo-staging.json'
$ownerCredential = Get-Credential -Message 'Staging owner email and NEW password (12+ characters with upper/lower/digit/symbol)'
$env:Bootstrap__OwnerEmail = $ownerCredential.UserName
$env:Bootstrap__OwnerPassword = $ownerCredential.GetNetworkCredential().Password
try { & $dotnet run --project server/Apollo.Server -c Release --no-launch-profile -- --initialize }
finally { $env:Bootstrap__OwnerEmail=$null; $env:Bootstrap__OwnerPassword=$null; $ownerCredential=$null }
```

This operator command can elevate an existing account to Owner. Never expose it
as an HTTP endpoint. A normal account cannot select its own role. It does not
change an existing owner's password. Email verification, recovery, and owner
MFA must be completed before public use.

Publish an immutable version directory, then start it without replacing any
existing server process:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Publish-Server.ps1 -OutputPath D:\ApolloLicensingStaging\releases\TESTED_COMMIT
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Start-Staging.ps1 -Root D:\ApolloLicensingStaging -ReleaseDirectory D:\ApolloLicensingStaging\releases\TESTED_COMMIT
curl.exe --fail --cacert D:\ApolloLicensingStaging\https-public.pem https://localhost:7443/health/ready
```

Replace TESTED_COMMIT with the actual 40-character tested Git SHA. The launcher
prints its PID; verify its executable path before stopping that exact process.
Restart PostgreSQL after reboot using pg_ctl with this staging pgdata directory
and `-o "-h 127.0.0.1 -p 15432"` only for manual deployments. The hosting PC now
uses the automatic services below; do not start a second manual copy beside them.

## Automatic staging startup and desktop shortcuts

### PROX private Admin shortcut

On November 6, PROX's **Apollo Admin** shortcut was repaired to open
`https://localhost:7443/owner/models`. This is the private host dashboard through
the existing Tailscale/TCP relay, not a public owner route. The host's relay rule
existed after boot but had no listener; refreshing that exact existing mapping
restored it without changing the firewall, TLS trust or service processes.

The PROX launcher first checks normal HTTPS. If unavailable, it uses PROX's
existing pinned SSH connection and a guarded helper to restore only the reviewed
relay mapping, then checks HTTPS again before opening the browser. Unexpected
addresses/rules fail with a visible error instead of changing access. Owner
sign-in and MFA still apply. The launcher is under
`%LOCALAPPDATA%/ApolloProject/HostAccess/Open-ApolloAdmin.ps1`; the previous
shortcut and repair evidence are retained privately beside it. This is separate
from the host-side service shortcuts below.

### Host service shortcuts

The hosting PC now has two automatic Windows services:

- `ApolloLicensingStagingDb`: the existing PostgreSQL 17 cluster, loopback 15432.
- `ApolloLicensingStaging`: the existing backend, loopback HTTPS 7443, with a
  dependency on the database service.

They run as separate passwordless `NT SERVICE\<service-name>` virtual accounts,
not the desktop user or LocalSystem. The database has modify access to its cluster
and read/execute access to its binaries. The backend can read its existing
configuration/keys/binaries and modify package/cookie-key storage. Neither is
granted access to the other's private data. The operator's DPAPI database
credential stays private. Recovery restarts are configured after 10, 30 and 60
seconds, resetting the failure counter after a day, including non-crash failure
exits. This is process recovery, not a watchdog for a hung process or failed disk.

- **Apollo Admin** desktop shortcut opens https://localhost:7443/owner and starts
  stopped services after administrator approval when necessary.
- **Restart Apollo Server** requests administrator approval, stops the backend
  before its database, restarts both, checks readiness, then opens the dashboard.

Closing PowerShell/browser does not stop the services. Automatic services do not
require Windows sign-in. Keep the PC powered, awake and connected; AC idle sleep
was already disabled, and no power settings were changed. To intentionally stop,
use an elevated shell: `Stop-Service ApolloLicensingStaging`, then
`Stop-Service ApolloLicensingStagingDb`. Deliberate stops are not crashes. Use
the Admin shortcut to start again; automatic startup still applies next boot.

For another reviewed **existing** staging deployment, first validate read-only:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Install-StagingServices.ps1 -Root D:\ApolloLicensingStaging -ReleaseDirectory D:\ApolloLicensingStaging\releases\TESTED_COMMIT -PostgresRoot C:\PATH\TO\pgsql -CheckOnly
```

Run elevated without `-CheckOnly` to install. Add `-AdoptRunningProcesses` only
when deliberately moving verified manual processes into services; this briefly
interrupts staging. Existing services, unexpected port owners, redirected paths,
non-loopback settings and missing config/keys are rejected. No deployment,
database initialization/migration, account creation, key generation, certificate
trust, firewall/DNS/tunnel change is performed. Partial failures preserve data
and registrations for diagnosis. Use Services and Application events locally;
do not post raw configuration or logs. The launcher is
`server/scripts/Open-StagingAdmin.ps1 -Root EXISTING_ROOT` (optional
`-Action Restart`). The installed launcher copy is under the staging root's
`management` folder; it does not depend on the repository's current branch.

References: [PostgreSQL service registration](https://www.postgresql.org/docs/17/app-pg-ctl.html),
[Microsoft virtual service accounts](https://learn.microsoft.com/windows-server/identity/ad-ds/manage/understand-service-accounts),
[service recovery](https://learn.microsoft.com/en-us/previous-versions/windows/it-pro/windows-server-2012-r2-and-2012/cc742019%28v%3Dws.11%29).

### Initial service adoption, 2026-10-07 (historical)

The original database/backend were stopped and had no automatic services. The
existing cluster and original release `dd49e35d01b246c90a8e534905a0abac464cd423`
were restored to operation, then adopted into services. **This did not deploy
newer repository fixes or promote a customer release.** Both migrations in that
release were present; at initial adoption the database contained zero accounts.
The owner subsequently created an account and explicitly approved its Owner role.
Do not rerun bootstrap/reset that existing account merely to test sign-in.

Verified: both services Running/Automatic, dependency/recovery configuration,
loopback-only listeners, real `/health/live` and `/health/ready` HTTP 200,
login HTTP 200, and unauthenticated `/owner` redirect to sign-in. The existing
localhost public certificate was trusted in the owner's CurrentUser root store
with explicit approval, and normal Windows TLS validation succeeds. It expires
in late December 2026 and needs reviewed renewal before then. Configuration and
all existing signing/encryption/lease/HTTPS key bytes match their pre-change
hashes. Cloudflared and the update service retained their original running PIDs;
their readiness endpoints return 200 and 204 respectively.

The follow-up UAC prompt for restart/crash-recovery testing was cancelled.
**Controlled service restart, automatic crash recovery, and reboot/logoff
acceptance are not claimed as tested.** Initial service startup and the
already-running launcher's readiness path were verified. No reboot was attempted.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-StagingServiceSetup.ps1 -OutputDirectory artifacts/staging-service-preflight-01
```

Result: **10 passed, 0 failed, 0 skipped**. Local ignored evidence:
`artifacts/staging-service-preflight-01/results.json`. Inert fixtures cover valid
paths and rejection of public/additional listeners, remote/wrong-port databases,
outside/redirected releases, missing keys, outside writable storage and mismatched
cluster versions. No desktop/GPU/Titan tests, backend rebuild, CI or production
deployment was performed for this host-only change. Public staging/proxy
security, current reviewed backend deployment, owner authentication hardening
and backup/restore operations remain separate requirements. Do not expose this
old backend just because local health passes.

### Private staging upgrade and recovery

The initial deployment was still the old policy-v1 backend while the desktop
expected policy v2. A successful login was therefore not evidence that native
technical-profile collection worked. Upgrade the reviewed staging version; do
not bypass acceptance or edit stored policy versions to hide the mismatch.

`Backup-VerifyStaging.ps1` takes a protected full-schema/data dump plus existing
configuration, signing/encryption/HTTPS/lease keys, cookie keys and packages. It
restores into a **new isolated PostgreSQL cluster on an ephemeral loopback port**,
compares every original table's row count/content digest, applies the candidate
migrations only to the restored copy, and checks candidate and previous-binary
readiness against that migrated copy. Only migration history and the public OAuth
client upsert may differ; original account/device/support rows must be unchanged.
Private dumps/logs/snapshots stay under the deployment's protected backups folder,
never Git/CI artifacts. This is a local protected backup, not encrypted off-machine
disaster recovery. Retention/deletion replay below still applies.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Publish-Server.ps1 -OutputPath D:\ApolloLicensingStaging\releases\REVIEWED_VERSION -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Backup-VerifyStaging.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\REVIEWED_VERSION
# Substitute the protected backup directory printed by the successful check:
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Upgrade-StagingService.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\REVIEWED_VERSION -VerifiedBackup D:\ApolloLicensingStaging\backups\VERIFIED_BACKUP -CheckOnly
```

After explicit operator review, run the last command elevated without `-CheckOnly`.
It refuses changed candidate/dump/rows/keys, stops **only** the staging backend,
applies the already-restored/tested migrations, grants the existing backend virtual
account read/execute permission on the new release, changes its executable and
verifies a controlled backend restart. The database, update origin and Cloudflare
service must retain their running PIDs. Both health bodies and loopback bindings
are checked. On failure it attempts the previously tested binary without running
destructive Down migrations or replacing the database. Inspect private logs if
recovery does not become healthy; never substitute an empty cluster.

Public hosting is unchanged. Email verification/recovery, owner MFA, reviewed
reverse-proxy/IP handling, certificate renewal and off-machine recovery remain
requirements before exposing even owner-restricted licensing HTTPS staging.

October 7 execution: the owner approved upgrading to the locally tested private
`20261007-onboarding-candidate` release. Full restore/migration and previous-binary
compatibility checks passed, then both live health endpoints and a controlled
backend restart passed. Existing account/Owner role, configuration/key bytes and
original data rows were preserved; only additive migrations/public OAuth metadata
changed. Database, Cloudflare and update service PIDs were unchanged. The first
cancelled elevation and later stale-backup refusal made no deployment changes.
Crash/reboot acceptance, off-machine recovery and real-PC profile upload remain
unverified; the owner must explicitly accept the current policy during sign-in.
See the current verification section rather than the historical adoption results.

The later owner-approved account-UI installation deploys code `8832ab9` to the
private `8832ab9-account-ui` backend release and replaces only the local generated
desktop bundle. Guarded preflight and controlled backend restart passed; original
rows/configuration/keys and adjacent service PIDs were preserved. Desktop settings
were unchanged, every installed bundle file matched the tested package, and
isolated installed startup/layout-restart checks passed without hardware/output.
The previous desktop bundle remains under ignored `artifacts/previous-bundles/`.
The existing Apollo desktop shortcut still targets `dist/Apollo/Apollo.exe`.
Open Account and start sign-in from Apollo, then return after the browser
completes it; the desktop should show the account email. Native tokens are not
persisted, so signing in again after replacing/restarting the app is expected.
This is an explicit private test installation, not a passed hosted release gate
or automatic customer update. Commercial execution remains blocked.

## Test customer sign-in and tickets

### Browser sign-in versus desktop connection

The website cookie and Apollo's in-memory native session are separate. A native
sign-in deliberately requests `prompt=login` so device actions have recent
authentication. Even with an existing website cookie, the user must submit the
new password form and finish any authenticator/profile step. Do not remove this
check to work around a confusing success message.

Pending login, registration, MFA and policy pages suppress the website-account
banner/navigation. Native login says **Connect the Apollo app**, not that sign-in
has completed. Normal account pages say **Signed in to the website** and do not
claim the desktop is connected. These messages are presentation only; validated
return URLs, state, PKCE, antiforgery, MFA and device proofs remain unchanged.

Successful native-flow password, registration, MFA and policy POSTs now return
a **Connecting Apollo** page. Its same-origin `/native-signin.js` starts a fresh
GET to the validated local authorization URL, with a **Continue to Apollo** link
if JavaScript is unavailable. This breaks the POST redirect chain: Chromium
otherwise enforces `form-action 'self'` on the final cross-origin loopback hop
and can leave the original form unchanged despite a successful website login.
The strict form policy is retained; password forms are never permitted to POST
to loopback or external origins. The exact static script path is allowlisted for
future public ingress; this change enables no listener, hostname or public route.

To connect: open Account in Apollo, choose Sign in / create account,
submit **Sign in and connect Apollo**, and finish any remaining browser step.
Keep Apollo open. The browser should reach **Return to Apollo**; the app first
verifies the response and registers its protected device key, then shows the
signed-in account. Only then can Use license key submit a draft. A browser
response alone is not authorization and never starts scripts or controller output.
If the three-minute sign-in times out or a standalone website tab was used,
start a fresh sign-in from Apollo; do not reuse the old browser tab. Cancel
sign-in clears the pending draft. No credentials or native tokens are persisted
by this UI correction.

The **Return to Apollo** page is generated by the desktop application's local
callback handler, not by the licensing website. Its presentation lives in
`src/licensing/signin_callback_page.h`: a responsive dark layout with the existing
Apollo icon, a browser-to-app illustration, Account instructions and a retry note.
The icon is embedded from the app resource when available; test executables
without branding resources retain the Apollo wordmark. All styles and images
are included in the response because the callback listener closes after sign-in.
No external asset requests, JavaScript, account details or callback parameters
are included in the page. Receipt of the response does not establish successful
sign-in or a valid script license; Apollo remains responsible for that status.

This is a desktop change and requires a new reviewed desktop build/release to
reach existing customer installs. Backend deployment alone cannot restyle it.
Local checks covered compilation of the changed AccountClient translation unit,
the real Qt callback with synthetic code/state, and Chromium rendering at desktop,
320px width and 200% CSS zoom with JavaScript disabled. These presentation checks
do not claim a new end-to-end live-account sign-in or customer release acceptance.

### Owner user directory

Open `https://localhost:7443/owner/users` (or **Owner dashboard → Users & accounts**)
with your existing owner account. The directory shows every account, including
users who have not activated a PC or created a report. Search email (case-insensitive
literal text) or full account ID, with stable 50-account pages. Disabled and legacy
accounts remain visible; legacy accounts without an Identity login are labeled.
Each account page shows email/verification, role/status, creation time, authenticator
enabled status (never its key), current temporary lockout, profile acceptance,
linked Discord user ID, and the latest 50 licenses, devices and tickets. Device
last-seen time is not a last-login timestamp. Account access is not an execution
lease and does not complete the native commercial engine.

These pages project only named display fields. Password plaintext is never stored
or recoverable; password hashes, security stamps, authenticator/recovery secrets,
session/mail tokens and full redemption keys are never displayed. Direct customers
to `/account/request-email` for confirmation or a reset delivered to their own
verified inbox. Viewing an account neither sends an email nor resets a password,
changes access, assigns a device or silently accepts diagnostics.

Both routes recheck the current non-disabled Owner role and required owner MFA;
public ingress is rejected even for an owner. Responses are no-store, browser rate
limits apply, and `users.list`/`users.read` audit events record the actor plus page
number/target account ID, without email/search terms or credential data. There is
no user-data export or customer-accessible account enumeration API. No migration
is required for this directory; existing accounts and credentials are retained.

### Customer walkthrough

1. Read the public issuer and lease SPKI printed by New-Staging. Configure the
   desktop with `cmake --preset windows-local -DAPOLLO_AUTH_ISSUER=https://localhost:7443/
   -DAPOLLO_LEASE_SPKI=PUBLIC_BASE64_SPKI`, then build. These are PUBLIC values;
   never put a private key or database password into CMake. Each customer release
   must pin the production issuer/key explicitly, not trust a downloaded key on
   first use. A default build with no issuer blocks paid execution safely.
2. Start Apollo without --connect. Open **Account**, choose sign-in,
   then create a customer account in the browser. Read/check the technical-profile
   short disclosure/expandable details. Registration continues without a second
   password prompt. Existing old-policy accounts must explicitly accept the
   current policy; already-current acceptance does not prompt again. Browser
   code exchange uses Qt NetworkAuth S256 PKCE and a loopback
callback on 127.0.0.1:52891. Cancelling/timing out cannot activate a device.
3. In a separate browser profile, sign in as Owner at https://localhost:7443/owner.
   Test grants register a version, 1–31 days and a SHA-256 digest. For commercial
   packages this must be the complete signed package digest, NEVER a Python source
   hash. Package publishing/native Auto Swing execution are unfinished: customer
   execution is blocked even for a valid grant. The automated suite issues real
   signed leases using disposable fixtures, without claiming a working engine.
4. In the revised desktop use **My account → Use license key**. Redemption and PC
   assignment are atomic; an existing active account license is linked on sign-in.
   It displays the signed-in email and license status. Device ID/HWID remains in
   the customer's browser support portal; the current desktop no longer exposes
   its Privacy & device details dialog. No Titan connection or output is started.
5. The current desktop no longer submits tickets; customer support is handled in
   Discord. The existing browser ticket route attaches the latest retained report
   (possibly none) and displays its collection time. Desktop background collection
   continues under existing acceptance. Owner dashboard filters by GPU, driver,
   Windows build, Apollo version and script, and permits comparing collected rows.
6. Use a second customer account to verify the ticket URL returns 404. Revoke
   sharing/delete reports; old ticket attachments disappear and subsequent uploads
   are rejected. Ticket text remains. New activation/leases are denied until the
   customer explicitly accepts policy apollo-profile/2 again. Issued leases keep
   their original expiry; upload failures do not withdraw acceptance.
7. To test transfer, sign in on another Windows user/PC with its own protected
   key. In **Account**, choose the contextual **Move my license
   to this PC** and confirm. It only appears when another PC is linked. The
   account's default cooldown is 24 hours;
   new paid execution waits until all outstanding old-PC leases expire (at most
   15 minutes). No exact-IP, RAM, GPU, or driver match is used for licensing.

Browser-only ticket submission attaches the most recent retained profile but
cannot collect PC diagnostics. Use the desktop for a fresh report. A browser
login does not itself grant native execution or activate hardware.

## Licensing contract and owner development

- Identity passwords/cookies use ASP.NET Identity. OpenIddict handles codes,
  PKCE, encrypted access tokens, persisted token status and refresh rotation.
  Access tokens last 30 minutes; refresh sessions have an eight-hour absolute
  lifetime. Refresh-token reuse leeway is zero; a lost rotation response requires
  sign-in again. Native tokens stay in memory, not account.ini or support logs.
- Registration/activation/transfer need authentication within five minutes.
  Challenges last two minutes, bind purpose, account, device public-key digest,
  payload digest and bearer-token digest, and are consumed transactionally.
  Account row locks serialize simultaneous activation/transfer/sharing changes.
- Leases are ES256, at most 900 seconds, clipped to entitlement expiry, and bound
  to account, device key/registration, product, reviewed digest, generation and ID.
  Renewal normally occurs every five minutes. Revocation/subscription expiry is
  an authorization decision, NEVER dependent on daily telemetry delivery.
- The desktop verifies against a build-pinned authority, issuer/audience, device,
  product/package digest, expiry and maximum lifetime. Both UTC and monotonic deadlines
  limit clock rollback. Leases are not persisted across restarts. Outages permit
  only the remaining already-signed time. Withdrawal/policy-required responses
  preserve the original signed deadline while blocking renewal. Other authorization
  rejection or expiry disarms output,
  cancels pending work and stops the paid worker. Reconnection never auto-arms.
- Capture/free scripts/model selection/native compilation and slot programming
  are not gated. Local custom scripts remain trusted code, not a sandbox. The
  filename/source-hash licensing classifier has been removed. Commercial product
  selection uses a signed native-package container and mandatory execution boundary;
  no commercial package can fall back to the Python worker at start/live switch.
  The native engine is unfinished and ALL commercial execution fails closed.
  See [commercial boundary](commercial-package-boundary.md). This is not a working
  paid Auto Swing release or a claim of an uncrackable client.
- Owner development uses a separate Debug build with
  `-DCMAKE_BUILD_TYPE=Debug -DAPOLLO_DEVELOPMENT=ON`. Configuration rejects this
  option for Release/RelWithDebInfo/other builds. The UI labels the bypass.
  No environment variable enables commercial execution. Debug owner builds retain
  the unchanged editable Auto Swing prototype; it is not a protected paid product.
  Release build/install bundles exclude it and its swing_*.py helpers and contain
  an inert placeholder instead. Prior source copies cannot be made secret or
  revoked retroactively. Owner grants do not bypass the unfinished native engine.

## CI and artifacts

.github/workflows/verify.yml runs on PRs and main pushes. Hosted runners do not
connect to the production server. PR jobs have read-only repository permission,
no production secrets and no persisted checkout credentials. Actions are pinned
to commit SHAs; PostgreSQL is pinned by image digest; .NET packages have lockfiles;
CPU-only Python test dependencies and Qt/MinGW/build-tool versions are pinned.

Backend tests also require the pinned Microsoft.Playwright package and its
matching Chromium headless shell. `Test-Backend.ps1` performs locked build and
browser installation before creating its disposable PostgreSQL cluster. The
Linux CI job installs Chromium/system dependencies explicitly. Missing browsers
fail tests rather than skip coverage. Browser fixtures use fresh profiles,
temporary certificate trust inside that context only, and isolated Kestrel/HTTP
callback listeners on ephemeral loopback ports; they never connect to 7443 or the
real desktop callback. `-Filter` is for focused local diagnosis only, not full
verification; only an unfiltered run requires both signed contract artifacts and
performs the separate backup/restore roundtrip.

Backend integration tests use a disposable PostgreSQL container and include
migration down/up preservation. The server emits a test-only signed lease
contract; Windows verifies it with the actual CNG desktop verifier. Windows runs
all CTest targets, every Python test file independently, and a deployed-bundle
smoke test without connecting hardware. XML/TRX reports, SHA-labelled ZIPs and
SHA-256 sidecars are retained for 30 days. Packaging uses CMake's explicit install
list and rejects secrets, model weights, recordings, local INI files and logs.
The bundle excludes Python environments; install its documented runtime separately.
The contract path is absolute under github.workspace, checked nonempty before
upload, downloaded by exact backend-tests SHA name, and required at
artifacts/backend-contract/lease-contract.json before native verification.

Required checks are `Windows desktop and Python`, `Backend and PostgreSQL
migrations`, and `Release gate`. Owner promotion preparation is workflow_dispatch
only, verifies the exact current main SHA and successful verification run, accepts
checks only from GitHub Actions, downloads that run's artifacts and checks their
hashes. It also refuses customer promotion while the package manifest says
commercialEngineAvailable/customerReleaseReady=false (the current state).
It does NOT contact or deploy to production. Manual hardware acceptance,
identity/public-hosting hardening and backup verification still block promotion.

GitHub inspection on 2026-10-02: petetheprogrammer/cv is a private, personal repo;
authenticated account has admin permission; Actions enabled; no rulesets or
environments; main protection endpoint returns 404 (unprotected). The API did
not expose the subscription plan, and the owner was unsure. Enforced private-repo
branch protection therefore remains UNVERIFIED/unconfigured. GitHub documents
private protected branches for Pro/Team/Enterprise, and required environment
reviewers on Free/Pro/Team for public repos only. See
[protected branches](https://docs.github.com/en/repositories/configuring-branches-and-merges-in-your-repository/managing-protected-branches)
and [environment restrictions](https://docs.github.com/en/actions/reference/workflows-and-actions/deployments-and-environments).
Check account Settings → Billing and repository Settings → Rules before claiming
enforcement. If available, require the three checks, block force push/deletion,
and include administrators. Do not require a second reviewer on this solo project.

## Controlled deployment, backups and rollback

1. Owner selects an artifact from the successful exact-SHA verification run and
   completes the manual checks below. Never deploy a PR artifact to production.
2. Back up PostgreSQL with pg_dump custom format using a protected PGPASSFILE,
   without putting credentials in arguments/logs. Also back up package storage,
   encryption/data-protection keys, lease/signing keys and protected configuration.
   Encrypt backups, keep access separate from the public service, and maintain an
   off-machine copy. Local D: storage is not a disaster-recovery backup.
3. Restore to a NEW isolated database/host. Use `pg_restore --exit-on-error
   --no-owner`, run migrations at the backed-up version, compare row counts and
   representative entitlements/tickets, then test /health/ready and sign-in.
   `Test-BackupRestore.ps1` proves a three-row fixture roundtrip; it is not evidence
   of restoring the live customer database. Perform the full staging restore
   before public launch and regularly thereafter.
4. Stage the new binary in a new versioned directory. Review generated migration
   SQL; use a dedicated migration role and explicit --initialize during a maintenance
   window. The steady-state service role should not have DDL privileges. Verify
   health/readiness and customer flow before switching traffic. Configure public
   TLS, trusted proxy handling (do not blindly trust X-Forwarded-For), service
   accounts, monitoring, certificate rotation and off-machine backups separately.
5. Roll back the binary only when its schema compatibility is explicitly tested.
   This milestone's migration is additive over the foundation; its Down removes
   Identity/OpenIddict/support tables and diagnostic columns. Do NOT run Down on
   customer data to roll back a binary. If incompatible, stop writes and restore
   the verified pre-upgrade backup into a new database, then switch both app and
   connection together. Account for writes since backup and obtain owner approval.
6. Keep backup retention aligned with diagnostic deletion: recommended encrypted
   backup lifetime at most 30 days; after recovery rerun expiry cleanup and replay
   deletion requests from the separately preserved audit ledger before admitting
   traffic. Automated off-machine backup rotation/deletion replay is not implemented.

Manual acceptance still required: browser trust/callback cancellation, real TPM
provision/reopen after reboot, software-fallback transfer, offline old-PC transfer,
live capture/CUDA/model performance, Titan receiver cancellation/no queued output,
native compiler/slot installation on real hardware, upgrade/recovery on production-
like Windows services. There is no installer/elevation flow in this milestone;
setup is user-level and refuses existing destinations. Certificate trust is an
explicit owner action. Remote-control or driver/system changes are not implemented
and must not be inferred from diagnostic-profile acceptance.
