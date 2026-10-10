# Approved backend deployments

See [Host automation](host-operations.md) for the new reviewed PROX controls,
automatic reports and eligible maintenance. It needs a one-time v1-to-v2 agent
upgrade after CI; local edits do not activate it. The remainder documents the
legacy v1 agent and its separate schema-maintenance procedure.

Development and builds happen on PROX and GitHub-hosted CI. The hosting PC runs
Apollo and a small Windows scheduled task that downloads an approved package,
backs up local state, switches the application service and checks its health.

The host session reported successful agent installation, initially paused, with
no update queued. The workflow is now on `main`. That installation report is not
proof of the host's current pause state or installed commit: use its latest
`-Status` receipt before claiming an update was installed. Existing services and
account data remain subject to the safeguards below.

## Everyday controls from PROX

The [Apollo Control Room desktop dashboard](control-room.md) shows live CI
steps, deployment request history and public API reachability without a chat
session. It links to the controls below. Actual installation is shown only from
a separately imported host receipt; queued requests are never labeled deployed.

Open GitHub → this repository → Actions → **Backend deployment controls** →
**Run workflow**, selecting `main`. Only the repository owner can approve an
operation. No production credentials are entered in GitHub.

For an update, select `deploy`, paste the exact current `main` commit and the
successful **Apollo verification** main-push run ID. This action is the explicit
approval of that exact code; a push or successful test run alone is not approval.
The workflow verifies all three required jobs in that run, then queues its
already-built Windows server artifact. PR or arbitrary branch artifacts are
rejected. It does not build anything on the hosting PC.

| Timing | Behavior |
| --- | --- |
| `window` (default) | Install during a recurring off-hours window. Defaults to 02:00–03:00, every day, `Eastern Standard Time`. Change the times, time zone or days for each approval. |
| `at` | Install within the hour beginning at `not_before`, e.g. `2026-10-09T02:00:00-04:00`. Seconds and an explicit UTC offset or `Z` are required. If missed, the update stays queued until you submit a new schedule. |
| `now` | Install on the next successful host poll after preparation. Pause still takes precedence. |

For control operations, choose `pause`, `resume` or `cancel`; commit and run ID
can be empty. `pause` keeps the queued package, `resume` restores its existing
schedule, and `cancel` discards the pending request without changing the running
version. A new deployment approval replaces the pending version/schedule and
does not silently clear a pause. To reschedule the same code, approve it again
with different timing.

Windows' `Eastern Standard Time` ID follows daylight saving automatically.
An overnight window belongs to its opening day. A missing spring-forward hour
waits for the next eligible recurring window. A repeated fall-back hour does
not deploy the same approval twice. A window's end is the latest **start** time,
not a forced interruption of an install in progress. The agent checks the window
again after downloading and backing up. It also checks for newer owner commands
before switching. A command arriving after that final check takes effect on
the next poll; pause does not interrupt an application switch already underway.

Polling is once per minute. Downloads, backups and readiness checks add time.
One backend instance still has a brief interruption during its graceful service
stop/start. This provides control over disruption, not zero-downtime deployment.

## One-time host setup

First review/merge the prerequisite public-hosting and account/deployment code
into `main`, and wait for its verification checks to pass. The owner approval
workflow must exist on `main`. Current `main` predates that work, so this is a
real prerequisite, not evidence that automatic deployments are already active.

Transfer the reviewed `server/scripts/deployment/` directory plus these siblings
to the hosting PC, preserving the layout:

```text
scripts/
  deployment/*.ps1
  PublicHostingTransition.Common.ps1
  Test-PublicHostingPreflight.ps1
```

The development PC can supply the small bootstrap ZIP; the host needs neither
a Git checkout nor an SDK. It uses its existing installed PostgreSQL operational
tools for online backups. Keep the existing backend, database, tunnel, updater,
accounts, configuration, keys and owner administration boundary.

On GitHub create a fine-grained token limited to this repository, with **Actions:
read** and **Contents: read** (plus implicit Metadata read), using an appropriate
expiry. Enter it only into the installer's masked prompt on the hosting PC.
Never paste it into chat or a command line. The task uses it only for outbound
HTTPS reads. GitHub documents artifact metadata/digests and these read permissions
in its [Actions artifact API](https://docs.github.com/en/rest/actions/artifacts?apiVersion=2022-11-28).

From administrator PowerShell on the **hosting PC**, after verifying the actual
existing paths:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\deployment\Install-BackendAgent.ps1 -Root D:\ApolloLicensingStaging -PostgresRoot C:\Users\kaitl\AppData\Local\ApolloServer\PostgreSQL\17.11\pgsql
```

`-StartPaused` is optional. Setup performs read-only service/configuration/health
checks and registers `ApolloBackendDeployment`; it does not restart Apollo.
The installed scripts and machine-DPAPI encrypted read-only token live in
`<Root>\deployment-agent`, restricted to SYSTEM and Administrators. The task runs
as SYSTEM so it can switch the existing service and read protected backup state.
It is a fixed deployment program, not a general CI runner. Approved packages
cannot replace these installed agent scripts. Updating the agent itself is a
separate reviewed maintenance operation.

Submit a **new** owner approval after setup. Historical approvals from before
installation are ignored. For initial acceptance, observe a scheduled update,
confirm the installed commit, try login/email verification from PROX, and check
the existing private owner dashboard. Live task installation, GitHub artifact
download and a real service switch remain to be verified on that host.

## Recoverable owner-key schema rollout

`20261009185257_RecoverableOwnerKeys` adds one nullable `ProtectedKey` column to
`RedemptionKeys`. It does not replace existing hashes, accounts, grants or signing
keys. Old keys remain redeemable; only keys issued after the upgraded app starts
have encrypted recovery copies. The migration and browser flow are exercised
against disposable PostgreSQL in the backend tests.

The normal host agent only installs packages whose migration inventory already
matches the database. This version therefore needs a separately reviewed schema
maintenance step before automatic installation; do not bypass
`AUTO_SCHEMA_CHANGE_BLOCKED`. Builds remain on PROX/CI. Generate the bounded SQL
from the approved checkout's `server` directory on PROX:

```powershell
dotnet tool restore
dotnet ef migrations script 20261007063026_ManualKeysAndAccountMail 20261009185257_RecoverableOwnerKeys --project Apollo.Server --configuration Release --idempotent --output ../artifacts/owner-keys-migration.sql
```

Review the generated SQL: it must add only the nullable column and the migration
history entry. During the separately approved maintenance window:

1. Pause installs and confirm the actual installed version, pending requests and
   database migration history. Verify the database ends at `ManualKeysAndAccountMail`.
2. Take and restore-test a fresh protected database/configuration/key-ring backup.
   Preserve `encrypt.pfx` and the complete `cookie-keys` directory; both are required
   to reveal saved keys after a restore. Record hashes/counts of existing row fields.
3. Apply the reviewed SQL using the host's existing protected PostgreSQL connection
   and stop-on-error behavior. Compare all original row fields, excluding the new
   nullable column, and verify exactly one new migration history entry. The legacy
   staging upgrade script's whole-row JSON comparison is not suitable unchanged:
   adding a nullable column changes its row hashes even when old values are preserved.
4. While paused, approve the exact successful main-push artifact to replace any
   older pending package, then resume installs. Confirm
   the host's installed receipt, sign-in/redemption, owner email display and reveal
   of a newly generated test key. Keep owner routes private.

Application rollback should retain the added column and migration history. Do not
run the down migration on live data: that would erase encrypted recovery copies.
An older app can ignore the nullable column, but the current agent rejects an older
artifact's migration inventory, so a rollback also needs reviewed host maintenance.
These are rollout instructions, not evidence that production has been migrated.

## Status and recovery

A successful GitHub control workflow means **queued**, not **deployed**. The
authoritative receipt remains on the host; its read-only token cannot write a
GitHub deployment status. Read it in administrator PowerShell:

```powershell
powershell -NoProfile -File D:\ApolloLicensingStaging\deployment-agent\deployment\Invoke-BackendAgent.ps1 -AgentHome D:\ApolloLicensingStaging\deployment-agent -Status
```

The JSON shows pause state, pending commit/schedule, installed commit, last poll
and safe failure status. Protected backup folders contain deployment receipts.
No credentials or account contents are included in the agent's status output.

Before a switch the agent independently validates owner/run provenance, checks
the GitHub artifact digest, package and individual-file hashes, the exact public
configuration/service identity, and the existing database migration history.
Application-only updates are supported. A different schema pauses the request
with `AUTO_SCHEMA_CHANGE_BLOCKED` and needs a separate reviewed migration plan.
The agent never invokes migrations or restores a production database.

It makes a consistent online database dump and copies configuration, keys and
cookie protection state into a protected backup. Listing the dump is an archive
check, **not** a restore rehearsal; the existing backup/restore maintenance and
off-PC recovery work remain separate. Packages/data outside the application
release directory stay in place. Backups and old releases are retained; review
disk space and retention during normal host maintenance.

Only `ApolloLicensingStaging` is gracefully stopped and started. Afterward,
readiness, loopback listeners, denied public owner routes, lease authority,
unchanged configuration/keys and adjacent service process IDs are checked. An
unhealthy switch attempts to restore the previous executable, preserves the
database and pauses further installations. A durable journal also lets the next
poll recover an interrupted switch before contacting GitHub. Failed recovery
retains that journal and requires local inspection; it is never reported as a
successful deployment. The fixed scheduler will not kill an install until its
15-minute task limit, leaving the journal for recovery if needed.

Transient GitHub read failures before installation leave the running service
alone and retry. A deployment/preflight failure pauses installs for review. Use
GitHub `resume` only after addressing its cause. Rotate an expiring token locally
by protecting its replacement for the same task; never grant repository write
or host login credentials to PR workflows. Keep agent installation files/state
and the last working release when servicing the task.

This pipeline deploys the licensing backend. Desktop distribution still uses
its existing release acceptance and commercial-engine gate.
