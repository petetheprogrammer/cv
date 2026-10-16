# Customer activity and Apollo versions

The private `/owner/users` page lists each customer's reported Auto Swing trigger
total and last reported Apollo version per registered PC. Search by email/account
or exact version; pagination preserves both filters. Open a customer for totals
per PC. Times use the existing America/New_York formatter, including DST.
Unknown versions say **Not reported**. Report timestamps describe observations,
not online presence or proof of the software currently running. Diagnostic
uploads from old builds also refresh the version, and retained pre-migration
diagnostics are a fallback. Revoked registrations are explicitly labeled.

## What one trigger means

The customer desktop counts a unique APSW scheduled action only after
`NativeBridge::submitFeedback` accepts it. Both Titan Two and PS5 Remote Play use
this path. Repeated frames for the same engine session/action, neutral packets,
PCI movement, stops, disabled output and rejected submissions do not increment
the counter. The recording callback performs only in-memory work.

This measures **triggered/scheduled commands**, not console acknowledgements,
full swings, contact, hits or a specific in-game batter. A queued command later
cancelled by stopping or losing the connection can still be counted. Manual
controller swings and owner-development execution are excluded. Historical
swings cannot be reconstructed. These are client-reported analytics, not a
tamper-proof billing or anti-cheat record.

## Delivery and licensing boundaries

`POST /api/activity` uses the existing bearer token and single-use P-256 device
proof with purpose `activity`. The account comes from authentication; the device
must belong to that account and match its proof key. Incrementing a counter
requires a current Auto Swing lease for the active device/assignment, active
entitlement and registered non-retired script package. Aim Engine / Auto Green
leases cannot substitute. Version-only reports require no paid script. Reporting
does not issue or modify any entitlement, assignment or lease.

Each client session has a random counter ID and cumulative total. PostgreSQL's
existing account row lock serializes updates; retries and lower/out-of-order
snapshots cannot add the same triggers twice. Totals sum across counters/devices.
Counts are bounded at 1,000,000 per counter and 1,000 new counters/account/day;
existing API limits also apply. Owner read authorization, MFA, private-ingress
denial, no-store responses and audit logging remain in force.

The account timer saves changed totals approximately every 500 ms using atomic
files and a short nonblocking directory lock. Each process writes its own file;
acknowledgements cannot remove a newer persisted total. Unsent numeric totals
survive normal exit, restart and temporary network errors, and are retried only
under the same server-registered device/account with valid Auto Swing access.
No email, token, lease, model, input stream or raw gameplay data is saved in the
queue. Abrupt power loss before a timer save, disk failure, deletion of local
settings or losing the device registration can lose unreported counts. This
best-effort metric must not be represented as exact physical gameplay evidence.

Pending totals normally upload every 30 seconds, with backoff on failure. Versions
report on signed-in startup and at least every ten minutes while connected.
On an older server, an unsupported activity endpoint backs off for ten minutes.
Errors leave normal licensing and output untouched. Account/profile withdrawal
stops collection, clears the observed local queue and deletes server aggregates
and version fields along with diagnostics. Aggregate totals and last version
are otherwise retained; diagnostic attachments retain their existing 30-day
policy. The signup disclosure and Discord download notice describe the new
aggregate fields. No anonymous/pre-sign-in uploads were added.

## Rollout and verification

Apply the additive `CustomerActivity` migration before deploying this backend.
It adds nullable version fields to `DeviceRegistrations` and the `SwingActivities`
table. It does not change existing accounts, password hashes, licenses, keys,
device assignments or script package identities. Rolling back the migration
deletes this new reporting data; rollback of the app alone can leave the additive
schema in place. Use the normal reviewed host migration/deployment procedure;
source implementation is not an applied production migration.

Publish a customer desktop build containing the reporting callback after the
backend is ready. Existing desktops continue to work and can report versions
through diagnostics, but cannot supply historical swing totals. No new signed
script descriptor is required solely for this host-side counting callback.

Local coverage includes real PostgreSQL idempotency/concurrency, authentication,
cross-account/device rejection, per-script licensing, expiry/revocation, sharing
deletion, legacy-version fallback and owner search; Chromium renders/searches the
real owner pages on desktop/mobile; native tests exercise command deduplication,
durable retries, account isolation and signed CNG activity upload. Physical
console/output acceptance and a live production upload remain separate checks.

The full local run `261016200312-22c4d8` at `1548313` passed all 21 stages:
2,015 Python tests (five optional skips), 89 CTests and 280 backend tests. The
owner approved local-test deployment on October 16. Customer release preparation
uses version 0.4.6 and the pinned encrypted MLB model; that final release bundle
must pass its own exact-source packaging checks before publication. The current
host agent still requires GitHub artifacts, so this is a one-time reviewed local
transfer, not a change to the agent's normal approval rules. Neither the source
version nor the owner's approval alone means the release is live.

Release snapshot `187a03c` passed all 22 local stages in
`261016204838-27ec6d`, with the same 2,015/89/280 passing test totals and five
optional Python skips. The first attempt hit a Windows sharing violation while
replacing its progress JSON. Its original receipt/logs remain retained; a reviewed
continuation revalidated the clean commit/tree, prior stage commands and pinned
model inputs, then reran cache preparation, the interrupted build and every later
stage. Only progress replacement gained bounded retries. No application source,
test assertions or pass criteria were changed to obtain the pass.

The one-time host transfer includes a fixed-commit deployment/recovery wrapper,
the exact EF-generated migration inside serializable history/data-preservation
guards, and five passing isolated PostgreSQL checks: initial application,
idempotence, partial-schema refusal, unknown-history refusal and rollback of an
injected data mutation. The host must still restore/rehearse against its protected
backup before applying that exact SQL, then verify actual service/publication
completion. Remote shell access is not configured; the current computer-use skill
does not allow executing terminal commands through Chrome Remote Desktop. This
leaves one host-session execution, rather than a claim of automatic local-only
deployment. No live migration, backend switch or desktop publication is claimed
by these preparation results.

Prepared and uploaded the reviewed transfer to private draft release `415383668`
on October 16. The 85,518,014-byte archive has SHA-256
`14198fc0885b19c0886f922e0b4eed43873d49e9d6898d4dfbb0fc5cc427ecb9`;
a complete GitHub read-back matched. The signed desktop publication is version
0.4.6 / sequence 7 and reconstructs the exact tested installer/package from the
approved 0.4.5 base. The first reconstruction rehearsal rejected a template's
incorrect expected-base hash before writing outputs; the corrected pinned script
passed exact reconstruction and wrong-base refusal before upload. The source is
saved at `releases/local-activity-0.4.6-187a03c`, not merged into main. No GitHub
Actions, host execution or customer publication occurred. The Desktop handoff
`Apollo-0.4.6-Host-Deploy.txt` points to the private draft and reviewed operation;
the one-time approval expires October 18, 2026 at 00:00 UTC.
