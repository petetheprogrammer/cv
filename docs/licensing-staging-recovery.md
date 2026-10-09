# Historical licensing-staging recovery and service operation

This October 4 incident record predates public licensing, additional accounts
and later migrations. Its counts and deployment status are historical evidence,
not the current host inventory. Use [backend operations](backend-operations.md)
and [backend deployments](backend-deployments.md) for current procedures.

This is local staging maintenance, not public deployment. Do not initialize a
replacement cluster, reset accounts, run `--initialize`, regenerate certificates
or signing keys, add Cloudflare routes, or change router/firewall exposure.

## Incident and evidence — 2026-10-04

The exact deployment was identified locally before changes: its protected
`apollo-staging.json` pointed to the existing PostgreSQL 17.11 cluster under
`D:\ApolloLicensingStaging\pgdata`, database/role `apollo_staging`, and
`127.0.0.1:15432`. The already-published backend was release
`dd49e35d01b246c90a8e534905a0abac464cd423`, listening only on
`127.0.0.1:7443` with the original localhost HTTPS certificate. This repair does
not upgrade that release to current main or resolve its commercial limitations.

Proven failure: `/health/live` returned `{"status":"ok"}` with HTTP 200, but
`/health/ready` returned 503 because the configured database listener was absent.
The postmaster recorded in `postmaster.pid` no longer existed; PostgreSQL control
data still said `in production`, indicating an unclean stop. The last old log
entry, October 3 at 22:16 America/New_York, reported Windows shared-memory
reservation error 487. Available logs did **not** establish the exact reason the
postmaster subsequently disappeared. Do not label this proven RAM exhaustion,
disk corruption, an ASLR defect, or a Cloudflare regression.

The operational cause of the prolonged outage was an unsupervised user-level
PostgreSQL process, without a Windows startup/recovery service. The backend was
also user-level. The isolated port and loopback binding were launch arguments,
not the defaults in `postgresql.conf`; restarting without those arguments could
conflict with the older foundation database. The service configuration below
retains these explicit arguments and monitors the actual child processes.

Before recovery, a protected cold copy of **1,403 cluster files** was checked
against SHA-256 hashes, alongside the original configuration, certificates,
lease key and cookie-protection keys. The existing cluster was then started with
its original binaries, data directory and `-h 127.0.0.1 -p 15432`. PostgreSQL
completed normal WAL crash recovery and readiness became genuine HTTP 200.
No lock file was manually deleted; no `initdb`, `pg_resetwal`, schema migration,
account reset or replacement database was used on the deployment.

Preservation checks compare original key/configuration hashes and PostgreSQL's
cluster system identifier, plus all **26 public tables** and their row-content
fingerprints. There are **four existing seeded rows**: one desktop OAuth client,
one product and two migration-history rows. There are currently no customer
accounts. This is the same original cluster, not a newly created empty substitute.
Applied migrations match the deployed schema:

- `20261002044804_InitialSchema`
- `20261002124708_LicensingAndSupport`

The old foundation server/database and Cloudflared process identities, readiness
and protected files are separately compared; they are never restarted here.
All five relevant listeners remain IPv4 loopback-only.

### Current verification checkpoint

Database recovery, both genuine staging health bodies, configuration/key/record
preservation, and a real staging backup/restore comparison have passed locally.
The administrator installation prompt ended without approval at this checkpoint:
the proposed services have **not yet been installed or restart-tested**. Staging
currently runs manually. Do not claim automatic recovery until the approved
handoff and service checks below have actually completed.

## Service design and installation

`server/scripts/staging/Install-StagingServices.ps1` consumes the existing root,
release and PostgreSQL installation. It refuses existing service names or install
directories, unsupported cluster versions, public/default database ports,
non-loopback HTTPS, escaping paths, reparse points, and conflicting persistent
environment overrides. No secret values are returned in a service plan.

Two distinct Windows-managed virtual identities are used:

| Service | Windows identity | Writable deployment areas |
| --- | --- | --- |
| `ApolloLicensingDatabase` | `NT SERVICE\ApolloLicensingDatabase` | Existing `pgdata` and its own service logs |
| `ApolloLicensingBackend` | `NT SERVICE\ApolloLicensingBackend` | Cookie-key directory, package storage and its own service logs |

The backend gets read-only access to its original protected configuration and
PFX/lease files, and read-execute access to its existing release. The database
identity is not granted access to application signing keys or the saved DPAPI
administrator password. Existing operator/SYSTEM permissions are preserved;
original ACLs are saved privately before changes. No service-account password is
stored in XML, arguments or Git: Windows manages virtual-account credentials.

Service supervision uses official **WinSW 2.12.0, NET461 build**, running on the
installed Windows .NET Framework, not an obsolete bundled .NET Core runtime.
The SHA-256 pin is
`b5066b7bbdfba1293e5d15cda3caaea88fbeab35bd5b38c41c913d492aadfc4f`,
recorded from the official HTTPS release download. Review version/pin updates
deliberately; no automatic wrapper download runs inside the service.

The PostgreSQL wrapper supervises `postgres.exe` directly and uses `pg_ctl -m
fast -w` for clean service stops. This matters: PostgreSQL 17's native `pg_ctl
runservice` reports a successful stop even when its postmaster disappears, so
SCM failure actions on that wrapper alone would miss that class of child failure.
WinSW propagates a child's nonzero exit to SCM. Deliberate clean exits/stops are
not crashes. No forced-crash test on the real cluster is part of this procedure.

The application wrapper runs the **existing executable** as a console child,
with its original working directory and `APOLLO_SERVER_CONFIG` path. No database
password is copied into XML. Bounded stdout/stderr logs use 10 MiB rotation with
five retained rolls per stream in protected `service-logs\database` and
`service-logs\backend`. Raw logs and backups must never become CI artifacts.

The installer copies only the existing PostgreSQL `bin`, `lib` and `share`
directories to `%ProgramFiles%\ApolloLicensingStaging\pgsql`, verifying file hashes.
This gives the service a stable executable location without changing the binaries
used by the old foundation cluster. It does not copy pgAdmin or replace pgdata.
Both wrappers and their generated XML also live under that protected installation.

Prepare a protected recovery baseline first. Then download/verify the wrapper in
ordinary PowerShell:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/staging/Get-WinSW.ps1
```

Run `Install-StagingServices.ps1` in an explicitly approved administrator shell
with `-Root`, `-ReleaseDirectory`, `-PostgresRoot`, `-WinSWBinary`,
`-RecoveryDirectory` and `-OperatorSid`. These are local paths and the installing
operator's SID, never passwords. Expand operator-profile paths before switching
administrator accounts. The recovery directory must contain the privately
recorded `baseline.json`. Review any partially failed installation; do not blindly
delete directories or overwrite a service to retry it.

Installation deliberately leaves services **manual and stopped**. Before handoff:

1. Positively identify the old staging backend by PID, executable path, creation
   time and HTTPS listener. Stop only that process. Never stop all processes by
   executable name: the foundation uses the same executable name.
2. Identify the staging postmaster using its data directory, PID file, process
   executable and port. Stop only that cluster with its original `pg_ctl -D
   <existing-pgdata> -m fast -w -t 60 stop`.
3. Start `ApolloLicensingDatabase`, verify `pg_isready` on the isolated loopback
   port, then start `ApolloLicensingBackend`. SCM dependency ordering is not
   itself a readiness check; verify the real HTTP bodies below.
4. Once both are healthy, set both services to delayed automatic startup:
   `sc.exe config ApolloLicensingDatabase start= delayed-auto` and
   `sc.exe config ApolloLicensingBackend start= delayed-auto`.

Both services have restart recovery at 10/30/60 seconds, a 24-hour failure-count
reset and non-crash failure actions enabled. Backend depends on the database and
TCP/IP; database depends on TCP/IP. This is staging supervision, not a guarantee
against every possible hang, disk fault or Windows failure.

## Health, restart and preservation

Use the original public certificate; never disable TLS validation:

```powershell
curl.exe --fail --cacert D:\ApolloLicensingStaging\https-public.pem https://localhost:7443/health/live
curl.exe --fail --cacert D:\ApolloLicensingStaging\https-public.pem https://localhost:7443/health/ready
```

Require HTTP 200 with `status=ok` and `status=ready`, respectively. Readiness
checks the real database, storage and pending migrations; a running process or
open TCP port alone is not success. Verify `sc.exe qfailure`, `qfailureflag`,
`DelayedAutoStart`, actual service identities/dependencies and loopback listeners.

Controlled service tests, in administrator PowerShell:

```powershell
Restart-Service ApolloLicensingBackend
# Wait for genuine HTTPS readiness before the next test.
Stop-Service ApolloLicensingBackend
Restart-Service ApolloLicensingDatabase
# Wait for PostgreSQL readiness, then:
Start-Service ApolloLicensingBackend
```

Confirm the intended service/child PIDs change and both health bodies recover.
Check existing record fingerprints, migrations and original key/config hashes
again. Do not run initialization to make readiness pass. Foundation/PostgreSQL
and Cloudflared PIDs must remain unchanged. No reboot is needed; configured
startup is not evidence of a reboot test.

For rollback of service registration, stop only these services gracefully first.
Preserve the original cluster, release, keys and backups; use the old binaries and
explicit loopback/port arguments for an owner-approved manual restart. Restore
saved ACLs only after reviewing new files and access requirements. Do not run
migration Down, restore over the live cluster, or remove the original deployment.

## Backup/restore verification

`Test-StagingBackup.ps1` uses the existing application's credential in a child
process environment, not arguments/logs. It takes an actual `pg_dump -Fc`, creates
a separate randomly named cluster on an ephemeral loopback port under the
operator/SYSTEM/Administrators-only recovery directory, restores with
`pg_restore --exit-on-error --no-owner --no-privileges`, and compares every public
table's row count/content fingerprint (including migration history). It then
rechecks the source and stops the temporary cluster. It never drops or initializes
the source database. The local run compared **26 tables / four rows**, not merely
the generic three-row CI backup fixture.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/staging/Test-StagingBackup.ps1 -Root D:\ApolloLicensingStaging -ReleaseDirectory D:\ApolloLicensingStaging\releases\EXISTING_COMMIT -PostgresRoot "$env:LOCALAPPDATA\ApolloServer\PostgreSQL\17.11\pgsql" -RecoveryDirectory PROTECTED_EXISTING_RECOVERY_DIRECTORY
```

Retained cold copies, real database dumps, temporary restored data and comparison
evidence are private recovery material outside Git. Local ACL protection is not
off-machine disaster recovery or backup encryption. Add encrypted off-machine
copies and owner-reviewed retention/deletion (normally no more than 30 days for
diagnostic-containing backups) before public use. The test does not prove a
complete second-host restoration of Windows service identities or certificate
trust. Hash-preserved private keys are retained separately from the database dump.

## Automated verification and next steps

Baseline: **28 backend tests passed, zero failures/skips**, with a disposable
PostgreSQL cluster and the existing three-row backup fixture. Build parallelism
was capped at two through an isolated command wrapper before modifying scripts.
The working tree was clean at `1f542400ff0348f87b567fe935134a0923a36266` on the
unmerged tunnel branch; this repair is a separate, stacked review branch.
The normal backend test script now accepts `-MaxBuildJobs` in the range 1–2 and
defaults to two. Exact repeatable commands:

```powershell
.deps/ApolloPython/Scripts/python.exe -m unittest discover -s tests/tunnel -v
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/staging/Test-StagingScripts.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/tunnel/Test-TunnelScripts.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -MaxBuildJobs 2 -Results artifacts/staging-repair-final
```

Final local checkpoint: **28/28 backend tests, 7/7 CI-scope tests, 35 staging
operation checks and 22 tunnel checks passed**. The backend TRX is retained at
`artifacts/staging-repair-final/backend.trx`; its emitted contract fixture is in
the same directory. That fixture was not run through the desktop verifier in
this service-only task. Generic backup fixture: three rows passed. Separately,
the actual private staging backup matched 26 tables/four rows after restore.
There are no application/desktop/GPU/Titan build or hardware-test claims here.

Staging-script checks use inert temporary settings, XML fixtures and a real
junction, plus the pinned official WinSW binary. They do not install services or
touch existing databases. A Windows inherited-pipe hang found in the first real
restore-test attempt was fixed: successful `pg_ctl start` must not wait for a
long-lived descendant to close inherited output handles. The isolated test
cluster was stopped and the real backup test rerun successfully. WinSW's version
probe also requires an inert XML alongside its temporary executable; it never
starts the fixture application.

The October 9 consolidation runs these inert staging and tunnel checks inside
the full Windows verification job. The current workflow always requires desktop,
backend, same-run contracts and release-gate success. The historical path
classifier is not used to skip any jobs. Local host recovery evidence and hosted
CI are distinct; CI never connects to this host or receives its credentials or
backups.

Before owner-restricted HTTPS staging, complete the service handoff if pending,
then configure owner-only Cloudflare Access **before** a hostname route; verify
Access token enforcement, origin CA/server name, trusted proxy handling, public
issuer, cookies and native PKCE flow. Keep PostgreSQL unpublished. Establish a
supported OS/security-update baseline, recovery monitoring and off-machine
backups. The existing old release still needs separately reviewed application
upgrades; commercial engine, billing, identity hardening and other customer-
release requirements remain unfinished. See [tunnel staging steps](cloudflare-tunnel-host.md).

References: [PostgreSQL pg_ctl](https://www.postgresql.org/docs/17/app-pg-ctl.html),
[PostgreSQL Windows service implementation](https://github.com/postgres/postgres/blob/REL_17_STABLE/src/bin/pg_ctl/pg_ctl.c),
[WinSW configuration](https://github.com/winsw/winsw/blob/v2.12.0/doc/xmlConfigFile.md),
[Windows virtual service accounts](https://learn.microsoft.com/en-us/windows/win32/api/winsvc/nf-winsvc-createservicea).
