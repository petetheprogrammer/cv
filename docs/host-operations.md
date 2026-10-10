# Host automation from PROX

Status: the owner authorized push, CI, review and production rollout on October
10; the PROX shortcut has been updated. Host-agent activation still requires the
one-time upgrade below and a fresh report. Merge/CI approval alone does not
activate it. This is backend automation, not a customer desktop updater or a
production-readiness declaration.

## Routine controls

Open **Apollo Control Room → Host controls** on PROX. Choose deploy, register
native packages, pause, resume, cancel, or request status. Deploy/register can
run **Now**, during a daily Eastern maintenance window (default 2–3 AM), or at
a one-time Eastern date. The date picker rejects skipped/repeated DST times;
choose an unambiguous time. Requests contain an explicit UTC instant.

**Review operation** reads current main and all four successful jobs in its
latest matching main-push verification. It shows the exact target commit, run,
host state, timing, schema approval and package hashes. **Approve reviewed
operation** dispatches only host-operations.yml on main. A preview expires in
five minutes, is consumed once, and is checked again before dispatch.
Polling never dispatches. The helper cannot merge, push, evaluate arbitrary
commands/SQL, or automatically retry an uncertain dispatch.

The approval workflow independently checks owner identity, exact current main,
main-push verification and tested artifact inventory. The host repeats provenance
checks before use. A successful approval workflow does not prove installation.

The host posts observations through GitHub deployment statuses. These records
cannot authorize execution; only the validated workflow artifact can. Reports
update on state changes and every five minutes. Control Room polls every 20
seconds and marks reports older than ten minutes stale. UI approvals need a fresh
report. Imported legacy receipts remain explicitly labeled snapshots.

Reports compare the service path and executable/DLL hashes with the verified
release and check private liveness/readiness. An offline or identity-changed
report displays the **last verified version**, not proof of current running
files. Network/reporting failures do not restart the backend or undo a successful
deployment. Public sign-in reachability is checked independently.

Pause preserves the queue; resume preserves its schedule; cancel clears only the
queue. A new approval replaces the queued operation without clearing pause.
In-progress transactions/switches finish or roll back before later controls take
effect. A single backend still has a brief stop/start interruption.

## Database and package operations

Schema changes require the deployment's explicit compatible-additions checkbox.
Compiled migrations must extend the installed sequence. Only nullable columns
without defaults/computation and non-unique indexes are eligible. SQL/data edits,
drops, renames, alterations, new tables, unknown history, downgrade and
nontransactional commands are blocked for separate review.

Every v2 deploy/register operation takes a protected PostgreSQL dump and
table/column/row fingerprints from the same exported snapshot, plus backups of
configuration, certificates and the cookie key ring. It restores into a new
loopback PostgreSQL cluster, compares fingerprints, rehearses the operation,
repeats it to check idempotence, then stops that cluster. No application copy,
mail worker or bootstrap starts. Timing/newer approvals are rechecked before
live writes.

Live maintenance uses a bounded serializable transaction and write locks.
Comparison preserves original columns/rows, excluding only new history,
release and audit records. PostgreSQL sequence counters are not claimed
transactional. Busy/large databases can exceed the limits and need a separately
planned maintenance window. Application rollback never restores an old database
over intervening customer activity. Allowed additions remain compatible with
the previous executable.

Up to three public signed native APKG descriptors can be selected. The host
validates canonical manifest, payload hash, engine contract and P-256 signature
against its locally pinned publisher. The publisher and lease authorities are
different keys. Registration records a Beta release and an audit attributed to
the configured enabled, email-verified, MFA owner. Exact repeats are no-ops;
conflicting/retired metadata rejects the transaction.

Registration requires the exact installed current-main version, cannot migrate
schema and does not restart the backend. It does not upload public artifacts,
issue keys/grants, restore revoked access, change entitlements or prove gameplay.

Durable journals cover rehearsals, database operations and service switches.
The next poll stops only its isolated rehearsal cluster and recovers an
interrupted service switch through the existing rollback path. Interrupted DB
work pauses: review/reapprove the operation, then resume. Retries are idempotent;
no automatic database restoration occurs. Protected logs/backups stay on-host.

## One-time activation after review and CI

1. When the owner requests it, push/review this branch, merge, and pass resulting
   main-push verification. PR/unverified artifacts cannot be installed.
2. Update PROX using tools/Install-ControlRoom.ps1. Existing Git Credential
   Manager credentials stay in helper memory. Controls require the owner's
   Actions dispatch permission; monitoring needs read access. No browser token.
3. Download scripts from that exact reviewed commit to the host once, preserving
   server/scripts/deployment plus sibling PublicHostingTransition.Common.ps1
   and Test-PublicHostingPreflight.ps1. No SDK, build or CI runner is installed.
4. Run Upgrade-HostAgent.ps1 in administrator PowerShell with:
   - AgentHome: existing D:\ApolloLicensingStaging\deployment-agent
   - Commit and VerificationRun: the exact verified main and main-push run
   - PublisherSpki: existing trusted public package publisher, not lease key
   - AuditOwnerId: existing enabled MFA owner's account GUID
5. Enter a repository-restricted fine-grained token into its masked local
   prompt: **Actions read, Contents read, Deployments read/write**, plus implicit
   Metadata read. No source write, workflow-dispatch permission, DB credential
   or public owner route is needed on the host. Never paste this token in chat.

Setup requires v1 state with no pending operation or recovery journal. It holds
the agent lock, checks health, matches operational scripts byte-for-byte to
verified main, and compares the running release to its original tested artifact.
If that artifact expired, establish running identity separately; setup does not
guess. Old scripts, DPAPI token, settings/state and task XML are retained.
It installs a versioned task action and starts **paused**, without restarting
application services. Token storage remains machine-DPAPI under protected ACLs.
Reporting permission is checked before replacing the old task; a failed switch
restores its previous configuration.

Confirm a fresh paused report, approve Resume, then review/approve deployment.
Observe approval and host completion separately. Check fresh login and the
existing private owner dashboard. These live acceptance steps remain outstanding.
V2 consumes only Host operations; the legacy Backend deployment controls workflow
no longer controls the upgraded host. Future agent-code upgrades remain reviewed
host maintenance; routine backend/schema/registration operations need no handoff.

## XPS at the other house — proposal, not configured

Separate power/internet is useful for recovery. Keep the current host primary
initially. Inventory XPS disks/RAM and use a supported Linux installation if
suitable. This agent is Windows-specific; a Linux service/deployment implementation
and recovery test are separate work. A dual-boot standby must remain booted into
its server OS to be available.

Start with encrypted off-site backups of PostgreSQL, configuration, certificates,
signing keys, cookie key ring and required artifacts. Restore in isolation and
verify accounts, saved keys and device-bound licensing. Backup frequency sets
possible lost recent changes; a standby does not replace retained backups.

Use controlled takeover first: isolate the failed primary, restore/promote the
standby, verify data/authority/health, then route traffic. Maintain **one writable
licensing database**. Two independent writable copies behind the same tunnel
are not safe failover. Automatic takeover needs replication, fencing and an
independent coordinator, with partition and old-primary rejoin tests.

References: [PostgreSQL failover](https://www.postgresql.org/docs/17/warm-standby-failover.html),
[archive recovery](https://www.postgresql.org/docs/17/continuous-archiving.html),
[GitHub deployments](https://docs.github.com/en/rest/deployments/deployments),
[deployment statuses](https://docs.github.com/en/rest/deployments/statuses).

## Validation boundaries

Local tests cover the real poller with inert transport/service adapters,
browser preview/approval flows with fake GitHub, and real disposable PostgreSQL
dump/restore/rehearsal. They do not prove SYSTEM-task installation, production
service switching, off-site recovery or customer gameplay.

Local results on October 10: 206 backend tests passed, one optional native-client
fixture skipped; real backup/restore checks passed. Fifty-two PowerShell
deployment/operation/poller checks, 40 Control Room/operation unit tests,
14 CI policy tests and browser acceptance passed. The Windows CI job additionally
requires the real native-client and maintenance-wrapper results without skips.
