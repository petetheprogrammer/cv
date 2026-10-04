# Licensing/support staging, CI and recovery

Updated 2026-10-04. See [verification evidence](backend-verification.md) for what
actually ran. This is not authorization to expose a public service or promote
an untested customer build.

The separate [SleetVision tunnel-host runbook](cloudflare-tunnel-host.md) covers
connector-only setup and its actual verification status. It neither deploys the
backend nor adds a public route. A running connector does not resolve application
readiness, backend/database automatic startup or customer-release blockers.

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
and `-o "-h 127.0.0.1 -p 15432"`. No automatic service is installed.

## Test customer sign-in and tickets

1. Read the public issuer and lease SPKI printed by New-Staging. Configure the
   desktop with `cmake --preset windows-local -DAPOLLO_AUTH_ISSUER=https://localhost:7443/
   -DAPOLLO_LEASE_SPKI=PUBLIC_BASE64_SPKI`, then build. These are PUBLIC values;
   never put a private key or database password into CMake. Each customer release
   must pin the production issuer/key explicitly, not trust a downloaded key on
   first use. A default build with no issuer blocks paid execution safely.
2. Start Apollo without --connect. Open **Account / Support**, choose sign-in,
   then create a customer account in the browser. Read/check the technical-profile
   disclosure. Browser code exchange uses Qt NetworkAuth S256 PKCE and a loopback
   callback on 127.0.0.1:52891. Cancelling/timing out cannot activate a device.
3. In a separate browser profile, sign in as Owner at https://localhost:7443/owner.
   Test grants register a version, 1–31 days and a SHA-256 digest. For commercial
   packages this must be the complete signed package digest, NEVER a Python source
   hash. Package publishing/native Auto Swing execution are unfinished: customer
   execution is blocked even for a valid grant. The automated suite issues real
   signed leases using disposable fixtures, without claiming a working engine.
4. In the desktop choose **Activate this PC**. It should display access status
   and its account-linked Device ID/HWID. No Titan connection or output is started.
   The same Device ID appears in the customer's support portal.
5. Submit a ticket from Apollo. It refreshes the technical profile in the
   background first, then attaches the latest successful report. If collection
   or upload fails, the latest retained report (possibly none) is used; the portal
   always displays collection time. Owner dashboard filters by GPU, driver,
   Windows build, Apollo version and script, and permits comparing collected rows.
6. Use a second customer account to verify the ticket URL returns 404. Revoke
   sharing/delete reports; old ticket attachments disappear and subsequent uploads
   are rejected. Ticket text remains. New activation/leases are denied until the
   customer explicitly accepts policy apollo-profile/2 again. Issued leases keep
   their original expiry; upload failures do not withdraw acceptance.
7. To test transfer, sign in on another Windows user/PC with its own protected
   key. Choose Transfer and confirm. The account's default cooldown is 24 hours;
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

An exact operational-file allowlist routes tunnel-only changes to CI-scope tests
and Windows tunnel-script/configuration checks. Staging-operations changes also
run Windows staging checks and backend/PostgreSQL integration/migration/backup
tests, with builds limited to two jobs. Operational runs skip desktop tests and
the release gate, and produce no promotable application artifact. Mixed or
unknown changes and manual dispatch still require full application verification.
The complete application checks below remain mandatory for release promotion;
do not count intentionally unrun tests as passing.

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
