# Backend, licensing and support verification

## PostgreSQL registry fallback - October 13, 2026

Main run `38352810805` failed during GitHub's automatic container initialization:
ECR Public returned `toomanyrequests: Data limit exceeded`. No backend tests ran.
The subsequent missing-artifact error was a consequence of failing before the
checkout and test steps, not a second artifact-download defect.

`tools/ci_postgres.py` now starts the database in a named workflow step after
checkout and evidence selection. It tries ECR Public and then Docker Hub, once
each with a 180-second pull timeout. Both references use the existing PostgreSQL
17.11-bookworm index digest and `linux/amd64`; no mutable-tag or alternate-version
fallback is allowed. Docker verifies the content when
[pulling by digest](https://docs.docker.com/reference/cli/docker/image/pull/#pull-an-image-by-digest-immutable-identifier).
The helper also checks the inspected digest, container ownership, health and
reported server version before exposing the container ID to backup/restore.

The container publishes PostgreSQL only on `127.0.0.1:5432` and uses a fresh
anonymous data volume. An `always()` cleanup step collects bounded container
logs and deletes only this run/attempt's named, labeled container and volume.
It never attaches to a host database, mounts a host directory or prunes Docker.
The helper refuses non-hosted, non-Linux or non-disposable environments.

Startup/cleanup JSON and command logs live under
`artifacts/verification/backend/` alongside test results, including on registry
failure. If both registries fail, the job and release gate still fail with an
explicit infrastructure error; tests are not skipped to publish a release.
Main evidence reuse still starts a database for newly issued licensing contracts.
Full PR tests, migration checks and backup/restore remain required as before.

Local validation: 53 tests and 134 subtests passed, covering throttled pulls,
timeouts, both registries failing, wrong digests, readiness/version failure,
cleanup ownership, saved failure evidence, CI policy and evidence reuse.
TLS-verified reads from both registries matched the pinned index and its
`linux/amd64` manifest digest
`sha256:91eb910c44c7ed13f7f1a4ccadaa9ca72ef14cddc04cacb6e070e48eb44731a3`.
These local checks simulate Docker behavior; actual container startup and the
backend suite must pass on the hosted runner. No production migration, service
restart or credential change is involved. This supersedes the earlier
single-registry ECR mitigation recorded later in this document.

## Owner-key date regression

Owner pages display Eastern time while stored expiry and `<time datetime>` values
remain UTC. A visible-date assertion must not assume those dates are the same:
`2026-11-19T02:42:00Z` displays as `Nov 18, 2026 at 9:42 PM EST`.
The key-association test checks each key row's UTC expiry (30 and 37 days after
redemption). Separate rendered list/detail fixtures assert literal Eastern text
for winter/summer date rollover and the two autumn 1:30 AM occurrences. Fixtures
set only disposable entitlement dates, leaving real authentication clocks alone.

For run 38337756486, the original owner-key test was reproduced failing locally
before the correction. The corrected OwnerKeysTests and OwnerReportsTests passed
16/16 with no skips against a disposable loopback PostgreSQL cluster, which was
stopped afterward. This is focused local validation; the full hybrid CI and
release gate still need to pass. No production behavior or live data changed.

## Parallel verification and dependency caches

**Check for identical tested source** first selects full verification or eligible
PR evidence. The Windows desktop/Python and Linux backend/database jobs then run
in parallel. **Desktop and backend compatibility** downloads the Windows contract
runner and newly issued backend lease/menu fixtures from the current workflow
run. It executes the native signature, device-binding and replay checks.
**Release gate** requires the selection, Windows, backend and compatibility jobs
to succeed; failed, canceled, skipped or missing jobs block it. Existing owner
approval, exact-main-commit verification and deployment timing remain required.

### Reuse passing PR verification after an identical merge

PR runs always build and test fully. A push to `main` can reuse that result only
when the complete Git tree (all tracked source, tests, dependency locks and CI
configuration) matches the tested PR **merge commit**. GitHub's PR run `head_sha`
identifies the feature head, while `GITHUB_SHA` identifies its temporary merge;
comparing only the feature head would not prove what was tested. See GitHub's
[PR event documentation](https://docs.github.com/en/actions/reference/workflows-and-actions/events-that-trigger-workflows#pull_request).

`tools/ci_verification.py` checks the exact merged PR, same repository, workflow
identity, most recent run and attempt, all five successful jobs, the merge's
parent/head identity, and the actual source trees through GitHub's read-only API.
All required PR artifacts must be unexpired, from the current attempt, and have
GitHub-provided SHA-256 digests. The run must be at most seven days old. Each
reusing job rechecks eligibility before and after downloading; downloaded ZIPs
must match those digests and pass safe extraction checks. Credentials never
follow the artifact storage redirect. GitHub documents the digest and run
association in its [artifact API](https://docs.github.com/en/rest/actions/artifacts).

For eligible merges:

- Windows reuses the fully tested desktop ZIP, native contract runner and test
  evidence. The desktop ZIP stays byte-for-byte identical; its outer name and
  manifest associate it with `main` and record the original tested commit, tree,
  run, attempt and artifact digests. Hardware/customer-release readiness flags
  remain unchanged. This avoids repeating Qt/Python setup, C++ compilation,
  CTest, updater/restart, browser sign-in and the other passed Windows checks.
- Backend reuses the full regression/migration/backup evidence. It still restores
  locked dependencies, compiles, runs the two real lease/menu contract tests
  against disposable PostgreSQL, and publishes/inventories a fresh server with
  the exact `main` `SourceRevisionId`. Prior test reports and fixtures stay under
  `pr-evidence/`; old fixtures cannot satisfy the fresh-contract checks.
- The native runner verifies those freshly issued contracts, and the existing
  Release gate and owner deployment checks still run. Main artifacts retain the
  names and manifests expected by the installed host agent. No host-agent upgrade
  or automatic deployment is introduced.

GitHub job summaries link the source PR run and explain whether each suite was
reused or executed fully. A successful reuse job is an explicit evidence check;
its expensive test steps appear skipped. Those tests passed in the linked PR run,
not again in the main run. Evidence artifacts include a `reuse.json` receipt.

Changed trees, forks, direct pushes without an eligible merged PR, failed/newer
runs, partial reruns, missing/expired/malformed artifacts or unavailable APIs use
full verification instead. A download or digest failure also falls back before
any reused outputs are published. An error during final file publication fails
the job, avoiding mixed output. Manual **Run workflow** always tests fully; as
before, a manual run does not replace the main-push run required for deployment.
Old runs without the new selection job are ineligible. No results are inferred
from a dependency-cache hit, and main reuse runs are never reused recursively.

Local validation on October 11: 40 focused CI/reuse/host-control tests and 128
subtests passed; actionlint 1.7.12 passed. The two filtered backend contract tests
passed in disposable PostgreSQL, then the real previously passed PR's downloaded
native runner passed all 14 contract assertions against those fresh fixtures.
Actual GitHub artifact downloads passed digest/extraction checks, and a local
promotion rehearsal preserved the desktop ZIP's bytes and readiness flags.
The owner authorized PR/CI to adopt this as the standard workflow after local
validation. Activation requires passing verification and merge; hosted timing
savings remain unmeasured. No host, live schema or customer update changed.

CI caches pip downloads, NuGet packages, the pinned Qt/MinGW SDK, Chromium and
verified Windows tool downloads. Dependency files and setup-script hashes
invalidate the relevant caches; explicit SDK/tool/browser caches also include OS
and architecture and have no fallback keys. Setup, locked restore, binary hash
checks, browser system dependencies, compilation and every test still run on
cache hits during full verification. App binaries, Python virtual environments,
test results, database contents and credentials are not cached. The contract
runner is a per-run test artifact, separate from the customer package.

The first run or a changed dependency set may be cold. Later runs can reuse the
downloads; GitHub may evict caches, which only causes a normal reinstall. This
reduces redundant setup and scheduling delays, not test coverage. Actual savings
must be measured from completed cold and warm hosted runs.

### C++ compiler cache and test progress

Windows verification shows separate **Build desktop**, **Run complete CTest
suite**, and **Assemble tested desktop bundle** steps. Each must succeed before
the next runs; packaging, native sign-in, updater and cross-job compatibility
checks remain required. `tools/build.ps1 -Deploy` retains the local build, test,
then bundle workflow. CI calls its `-Stage Build`, `-Stage Test`, and `-Stage Bundle`
phases in order; the Bundle phase assumes the preceding verification succeeded.

The compiler launcher is the official Windows x64 **ccache 4.14.1**, with both
the release ZIP and executable checked against pinned SHA-256 digests before use.
Only `.tools/compiler-cache` is saved, with a 500 MB local size limit. Its GitHub
cache key includes OS, architecture, compiler/setup/configuration pins and commit;
fallback restoration is limited to that exact toolchain prefix. This compiler
cache is the exception to the dependency caches' no-fallback rule. Ccache checks
compiler contents, source, included headers and compilation options before reuse;
no relaxed checking or remote cache service is configured. Linked executables,
build directories, test evidence and deployment packages are still created fresh.
GitHub's normal cache scope separates pull-request writes from `main` caches.

The build log and workflow summary show hits, misses and size. An empty/evicted
cache builds normally and may take the old amount of time. On full verification,
a warm cache should reduce compilation time, but linking and tests still run.
The 500 MB limit is per cache snapshot; GitHub retention/eviction and repository
storage limits still apply across snapshots.

CTest runs at most two tests at once (`-MaxTestJobs 1` restores sequential local
execution). Tests have separate Ultralytics settings folders, and numerical
libraries use one worker thread per test. Qt window/focus/layout tests share the
`desktop_display` resource lock; protocol and Python tests can run alongside
them. The smoke-test fixture still gates layout restart, so failed setup cannot
be counted as a successful restart. No test selections or assertions were removed.

Regression fixtures exercise a cold/warm compile and changed source, header and
flags; tampered downloads/executables; build/test failure propagation; and actual
CTest overlap with desktop locking and distinct writable settings.

Local Windows validation on October 9: a clean warm rebuild took **10.7 seconds**
with **155/155 cache hits**, after an initially empty-cache build of approximately
**142 seconds**. The warm run cleaned generated build outputs and relinked the
executables; it was not an incremental no-op. These are local measurements, not
promised GitHub runner timings or whole-workflow durations.

For an optional local compiler cache, set these process-local variables before
running the normal build script (CMake and Ninja must already be on PATH):

```powershell
$env:CMAKE_CXX_COMPILER_LAUNCHER = ./tools/Get-CompilerCache.ps1
$env:CCACHE_DIR = "$PWD/.tools/compiler-cache"
$env:CCACHE_CONFIGPATH = "$PWD/tools/ccache.conf"
./tools/build.ps1 -Deploy
& $env:CMAKE_CXX_COMPILER_LAUNCHER --show-stats
```

Clear `CMAKE_CXX_COMPILER_LAUNCHER` to return to ordinary compilation on the next
configure. See the [ccache manual](https://ccache.dev/manual/4.14.1.html) and
[CTest resource locks](https://cmake.org/cmake/help/latest/prop_test/RESOURCE_LOCK.html).

## Public testing route connected - October 8, 2026

Hosted [run 37841760445](https://github.com/petetheprogrammer/cv/actions/runs/37841760445)
completed successfully for `cde924c1e889b0855de47c8d7447e603ee31780b`:
backend **164 passed / 0 failed / 1 Windows-only test not executed**; the separate
Windows actual Qt/native registration test **1 passed / 0 failed / 0 skipped**;
CTest **61/61**; Python **755 passed / 0 failed / 3 optional-fixture skips**;
preflight **11/11**, transition **19/19**, encrypted backup **21/21**, mail setup
**24/24**, update Access build boundary **3/3**. Real updater/restart, package
smoke, and real ASP.NET-to-desktop lease/menu contract steps also passed. All
three jobs, including Release gate, succeeded. The skips were not counted as passes.

Latest local correction checks: backend **165/0/0**, isolated three-row restore,
Python **755/0/3**, preflight **11/11**, transition **19/19**, CI-policy **8/8**,
actual signed contract **14 passed**, and no pending EF model changes. The full
local CTest/packaging checks recorded below remain applicable: the correction
changed configuration tooling and tests, not production C++ or C# app code.

The fresh protected host backup restored all **30 source tables**, preserved row
fingerprints, and passed candidate migration and rollback readiness. Corrected
public origin activation and controlled backend restart succeeded. The running
backend is `59eb98f58d222063673f5c8daf4fabdad427ed6a`; operational helper source is
`cde924c1e889b0855de47c8d7447e603ee31780b`. Original records/signing/encryption/lease/
TLS key bytes were preserved. No new empty database, destructive migration, or
key regeneration was used.

At **21:12 UTC**, the API route was connected after the owner enabled HTTPS
redirects. Public verification: **17/17** checks plus **5/5** encoded/traversal
owner denials, using normal certificate validation. OIDC endpoints/key matched,
anonymous protected requests were denied, and owner/health/unknown routes were
hidden. Cloudflared restarted successfully with four connected edges; automatic
startup and 10/30/60-second recovery remain configured. Database/backend/updater
PIDs were unchanged by tunnel restart. Website returned 200; updater remained
Access-protected (302). Backend live/ready returned genuine ok/ready locally.

Evidence: `artifacts/public-host-20261008/public-edge.json`,
`artifacts/public-host-20261008/config-merge/ci-backend.zip` and `ci-desktop.zip`.
The host-specific reviewed route helper, rollback copy, current database backup,
configuration and detailed receipts stay local/protected, not in uploaded artifacts.
Public checks were run with `powershell -NoProfile -ExecutionPolicy Bypass -File
artifacts/public-host-20261008/Test-PublicEdge.ps1`; encoded paths used
`curl.exe --path-as-is` with normal TLS validation. The safe client handoff is
`docs/PROX-PUBLIC-LICENSING-HANDOFF.txt`.

Unverified: the affected real PROX native session, observed forwarded-IP rate-limit
attribution, reboot/crash and hardware acceptance, automated origin-TLS renewal,
off-PC restore (owner-deferred), and paying-customer readiness. A denied normal-user
read of the connector's protected public trust file was not counted as a hash
verification; successful external origin access with the reviewed TLS-validating
configuration verifies the operational TLS path. No claim of fixing the unknown
PROX failure is made from the browser callback alone.

## Public-mode configuration merge correction (October 8)

Candidate `59eb98f` passed hosted verification in
[run 37836360286](https://github.com/petetheprogrammer/cv/actions/runs/37836360286).
The PR merge tree was checked byte-for-byte against the candidate source tree.
Hosted backend: 162 passed, 0 failed, 1 Windows-only native test not executed;
the separate Windows native test executed and passed (1/1). Windows CTest:
61/61; encrypted backup: 21/21; packaging and actual lease/menu contract passed.
Full local Python: 755 passed, 0 failed, 3 existing optional-fixture skips.
Exact-commit local backend: 163/163 plus isolated three-row restore; actual
ASP.NET lease/menu contract: 14/14. Local versioned ZIP and checksum are under
`artifacts/release/Apollo-59eb98f58d222063673f5c8daf4fabdad427ed6a.*`.

A fresh host-local database/key backup restored correctly. The guarded private
upgrade and restart succeeded, preserving original records/keys and adjacent
service PIDs. The subsequent public-mode activation failed safely: Windows
recorded `Public hosting requires exactly two loopback HTTPS endpoints`.
The helper restored private configuration and genuine readiness. No DNS or
tunnel mutation had occurred. Do not describe this attempt as a public success.

Cause: ASP.NET merges endpoint dictionaries. Renaming the protected `LocalHttp`
listener to `Admin` retained the bundled default `LocalHttp` HTTP endpoint.
Fix: preserve the existing endpoint name; preflight the actual published
defaults as well as protected JSON. New regressions exercise the real shipped
JSON through ASP.NET configuration merging and reject unreviewed environment
settings. The exact-two-loopback-listener guard remains unchanged. The updated
PowerShell preflight has 11 checks and transition construction has 19 checks.
The PostgreSQL download also suppresses PowerShell's progress rendering and has
a ten-minute timeout; the official version/checksum checks remain unchanged.
Local correction verification: backend **165 passed / 0 failed / 0 skipped**,
isolated three-row restore passed, preflight **11/11**, transition **19/19**,
and CI-policy tests **8/8**. Evidence is under
`artifacts/public-host-20261008/config-merge/`. This does not count the rejected
live activation as successful; a fresh snapshot and controlled retry are needed.

Off-PC recovery remains owner-deferred. The earlier foundation port was absent
in this turn's pre-change checks; that deployment was not started or modified.
Public deployment and live PROX acceptance still require their own evidence.

## Public rollout preflight and actual native sign-in (October 8)

Started from clean `39beea7d7f1894d71c8f45c74f1d26122eef6211`, on
`feat/mlb-licensed-menu`; work branch `fix/public-host-native-preflight`.
No applicable AGENTS.md was present. Host-local live/ready returned genuine
success; existing sign/encrypt/lease files matched the pre-task backup. A full
protected backup restored successfully in isolation and preserved original row
fingerprints, candidate migration compatibility and prior-binary readiness.
Owner enrollment was initially absent, then the owner completed it; a read-only
query confirmed one active verified/MFA-enabled owner. Real verification/reset
mail success is **owner-reported**, not an automated mailbox check. Off-PC
recovery was explicitly deferred again and is not passed.

Baseline: backend **156 passed / 0 failed / 0 skipped** plus disposable three-row
backup/restore; focused licensing/account CTest **2/2**; local encrypted fixtures
**13/0/0**. Existing hosted run 37810843470 failed encrypted backup archiving.
Setting Console.InputEncoding to BOM-bearing UTF-8 reproduced that failure
locally. Windows PowerShell's Process stdin text wrapper emits an encoding
preamble even when callers write through its BaseStream. The fix sets no-BOM
encoding only while starting each child and closes binary streams directly.
Both UTF-8 and UTF-16 regression cases now pass with existing allowlist,
short-alias, overwrite, hash, changed-dump and redirected-path assertions.

The new real Qt/Chromium/ASP.NET/CNG test passed even before sign-in behavior
changes: the reported PROX failure was **not reproduced**, and its exact cause
must not be inferred from browser callback success. The new bounded diagnostic
reference/status view prepares a safe fresh-session investigation. It is not a
claim that the affected live PROX session now works.

Intermediate failures: the first new outcome callback accessed a disposed
request service provider (96 test failures); capture the singleton before
response completion instead. One subsequent fixture incorrectly demanded an
exact `no-store` header although MVC also correctly adds `no-cache`; assert the
required NoStore directive while preserving stronger caching restrictions.
No authentication/authorization assertions were removed.

Latest completed local checks at this entry: backend **163/0/0**, native CTest
**61/61** (104.09 seconds), actual ASP.NET-issued lease/menu contract **14 passed**,
encrypted backup **21/0/0**, public candidate construction **18/0/0**, public
preflight **8/0/0**, focused CI-policy Python **8/0/0**. Hardware/GPU/Titan and
live PROX acceptance are not passed by these isolated tests. Full Python,
packaging, final candidate CI and actual public deployment evidence are recorded
separately when completed; no public route is claimed by this entry.

Commands (repository root, Qt/MinGW and `.tools/bootstrap/Scripts` on PATH;
`APOLLO_TEST_NO_HARDWARE=1`, `CUDA_VISIBLE_DEVICES=''` for desktop checks):

```powershell
./tools/Get-PostgresTestTool.ps1
cmake --preset windows-local
cmake --build build --parallel 2
$env:APOLLO_TEST_NATIVE_CLIENT = "$PWD/build/native_signin_fixture.exe"
./server/scripts/Test-Backend.ps1 -PostgresRoot "$PWD/.tools/postgres-test/17.11/pgsql" -Results artifacts/public-host-20261008/verified/backend -MaxBuildJobs 2
ctest --test-dir build --output-on-failure --parallel 2 --output-junit public-host-full.xml
./build/licensing_tests.exe --contract artifacts/public-host-20261008/verified/backend/lease-contract.json
./server/scripts/Test-EncryptedBackup.ps1 -AgeDirectory .tools/age-v1.3.2/age -Results artifacts/public-host-20261008/final/encrypted-backup
./server/scripts/Test-PublicHostingTransition.ps1 -Results artifacts/public-host-20261008/verified/public-transition
./server/scripts/Test-PublicHostingSafety.ps1 -Results artifacts/public-host-20261008/final/preflight
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/public-host-20261008/verified/python
```

Evidence is under those ignored artifact paths and `build/public-host-full.xml`.
The full backup, private candidate configuration, restore logs and signing keys
remain in protected deployment storage, never in Git or uploaded CI artifacts.

---

## Chromium POST-to-loopback repair (October 8, 2026)

Starting clean commit: `5eff35b07cacdbb7a6703fc7e6c7713fb176fe84`.
The preceding banner/progress correction did **not** fix the actual Chromium
redirect failure. HTTP-only tests followed redirects but did not enforce browser
CSP. Real Chromium now reproduces the failure: successful password/registration
POSTs followed by the loopback authorization redirect violate `form-action 'self'`
and leave the form in place. This matches the user's observed unchanged page.
See [browser form-action behavior](https://developer.mozilla.org/en-US/docs/Web/HTTP/Reference/Headers/Content-Security-Policy/form-action).

The fix returns a normal 200 continuation document after successful native-flow
POSTs, then a self-hosted script (or manual link) starts a separate local GET.
No password POST is permitted off-origin; CSP, state, PKCE, recent authentication,
MFA, consent, proof of possession and expiry rules remain enforced. Invalid
external return URLs fall back to `/support`. Only the exact new static script
path is added to the future public-ingress allowlist; hosting is not enabled.

New tests run real Chromium against actual ASP.NET Kestrel responses and native
callback capture on isolated ephemeral loopback listeners, followed by real
OpenIddict code exchange and signed device registration. Five cases cover an
existing website cookie, first registration, MFA, withdrawn-profile acceptance
and JavaScript-disabled manual continuation. They use synthetic credentials,
temporary browser profiles and test certificates only; no customer credentials,
real desktop callback or real account/database is used. Test-only certificate
handling does not change Windows trust or disable browser CSP. Browser package
`Microsoft.Playwright 1.63.0` and its lockfile pin the required browser revision.

Evidence under `artifacts/signin-csp/`:

- Initial harness development: `baseline-browser` and `baseline-kestrel` each
  had **145 passed, 2 failed**. Those were test-transport/endpoint setup errors,
  not evidence of the CSP cause. The final harness uses explicitly isolated
  Kestrel endpoints and does not mock redirect responses.
- `old-redirect-reproduction`: temporarily restored the old POST redirect
  behavior locally; **0 passed, 2 failed**, both explicitly reporting Chromium
  `form-action` blocking the native callback. Restored the fix afterward. This
  negative control is not a passing verification run.
- `browser-focused`: corrected login/signup behavior **2 passed, 0 failed**.
- `backend-final`: expanded suite **153 passed, 0 failed/skipped**, including all
  five browser cases, migration tests and three-row disposable backup/restore.
- `verified`: final suite including exact public-asset boundary checks:
  **156 passed, 0 failed, 0 skipped** (2m07s), with migration and three-row
  disposable restore verification. Locked build: zero warnings/errors.
- Unchanged desktop account/licensing CTest: **2 passed, 0 failed/skipped**;
  actual final ASP.NET lease/menu fixtures through native verification:
  **14 checks passed**. No desktop source or installed binary changed.

```powershell
# Focused diagnosis only; not sufficient for complete verification:
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/signin-csp/browser-focused -Filter FullyQualifiedName~NativeBrowserTests -MaxBuildJobs 2
# Full verification; browser is required, not conditionally skipped:
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/signin-csp/verified -MaxBuildJobs 2
$env:APOLLO_TEST_NO_HARDWARE='1'
ctest --test-dir build -R '^(account_dialog|licensing)$' --output-on-failure --parallel 1 --output-junit signin-csp-desktop.xml
./build/licensing_tests.exe --contract artifacts/signin-csp/verified/lease-contract.json
```

The test runner and CI install the matching Chromium headless shell, with Linux
system dependencies in CI. Missing browser support fails verification. No
desktop/GPU/Titan/capture implementation changed. Existing hosted Windows
encrypted-backup failures remain separate from this browser correction; no
customer-release readiness is claimed.

## Browser/native sign-in handoff correction (October 7, 2026)

Installation, October 8: the owner closed Apollo and explicitly requested the
private installation of `166857a639d03f3af627eb2c27deee8736acd7a0`. Rechecked the
candidate/backup hashes, original database rows and configuration/key material
against the successful isolated full restore. Guarded preflight passed. Windows
elevation completed, the backend upgrade and controlled restart succeeded, and
both real HTTPS health endpoints returned their expected success bodies. The
installed website and native-login pages returned 200 with the corrected text.
Database/Cloudflare/update service PIDs were unchanged; database/backend listeners
remain loopback-only. The update origin's `/health/ready` returned 204.

Rebuilt with `--parallel 2` (no source recompilation needed) and reran the seven
listed CTest suites: **7 passed, 0 failed/skipped**, plus **14 contract checks**.
Only `dist/Apollo/Apollo.exe` was replaced; its SHA-256 matches the tested build,
and all four existing user INI files retained their hashes. Rollback executable:
`artifacts/previous-bundles/Apollo-before-signin-handoff-c7b9f2d.exe`.
Installed `--smoke-test` and `--verify-layout` both exited 0 using
`artifacts/signin-handoff/installed-smoke-20261008` and
`APOLLO_TEST_NO_HARDWARE=1`; no real settings, capture, sign-in or output used.
The actual customer's browser-to-app login remains the manual acceptance step.

Hosted [verification for the installed code](https://github.com/petetheprogrammer/cv/actions/runs/37721972585)
completed with backend/PostgreSQL **success**, Windows **failure** at
`Encrypted backup roundtrip (inert fixtures only)`, and release gate **skipped**.
The same step failed on the preceding `c7b9f2d` run. It remains unresolved and is
not counted as passing. This owner-approved local private installation is not
a customer-release promotion or a successful full CI run.

Clean baseline: `c7b9f2d52aae59bf396a12163f191114a247a111` on
`feat/mlb-licensed-menu`. The existing website cookie caused the shared layout
to claim sign-in was complete even above a fresh `prompt=login` password form
or unfinished MFA/profile step. That banner was not evidence of a native token
exchange. Pending pages now suppress it and unrelated navigation; normal pages
identify only the website session. Desktop progress distinguishes waiting,
verification and device registration. Authentication/authorization decisions,
callback/state/PKCE handling and key redemption are unchanged.

Baseline: **139 backend tests passed, 0 failed/skipped**, plus **2/2** native
account/licensing suites. Final commands (existing Qt/MinGW on PATH):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/signin-handoff/backend-verified -MaxBuildJobs 2
$env:APOLLO_TEST_NO_HARDWARE='1'
cmake --build build --parallel 2 --target Apollo account_dialog_tests licensing_tests
ctest --test-dir build -R '^(account_dialog|licensing|app_updates|app_update_access|desktop_smoke|layout_restart|internal_tools_boundary)$' --output-on-failure --parallel 1 --output-junit signin-handoff-final.xml
./build/account_dialog_tests.exe
./build/licensing_tests.exe
./build/licensing_tests.exe --contract artifacts/signin-handoff/backend-verified/lease-contract.json
```

- Backend: **145 passed, 0 failed, 0 skipped** (1m31s); migrations and a three-row
  backup/restore roundtrip passed in disposable PostgreSQL. Six added cases
  exercise existing-cookie native login, wrong-password retry preserving the
  rendered form, real authorization-code/PKCE exchange and device proof, replay
  rejection, four incomplete pages and website-only status. Synthetic accounts,
  keys and mail transport only; no production data or real email submission.
- Initial post-edit backend run: **144 passed, 1 failed**, because one existing
  account-experience assertion expected the old banner. Replaced that expectation
  with explicit website-only wording; retained account identity/logout assertions
  and added the no-desktop-confirmation assertion. No security check was relaxed.
- Desktop: **7/7 suites passed**, zero failures/skips; **53 account UI checks**
  and **65 licensing checks** passed. Pending state, cancellation and timeout are
  UI-state fixtures, not claims of an automated real-browser login. Offscreen
  clipboard/temporary settings; no persistent device provisioning or output.
- Cross-language contract: **14 checks passed** using the real ASP.NET-issued
  lease/menu fixtures from this final backend run in the desktop verifier.
- Python, GPU, capture and physical Titan acceptance were not rerun for this
  presentation/progress-only change. The real Windows browser-to-installed-app
  sign-in remains a user acceptance check after installation. Tests do not
  guarantee absence of all regressions or finish commercial release protection.

Reports: `artifacts/signin-handoff/baseline/backend.trx`,
`artifacts/signin-handoff/backend-final/backend.trx` (intermediate failure),
`artifacts/signin-handoff/backend-verified/backend.trx`, and
`build/signin-handoff-final.xml`. CI and installation evidence are recorded
separately; local passing tests alone are not a release promotion.

## License-key paste correction (October 7, 2026)

Clean starting revision: `7b3fdbe4c31250787163daa18666a1bf6fc9863a`. The account UI
disabled the key field while signed out/busy and cleared it on signed-out
refreshes. The masked draft is now editable independently of authorization, with
an explicit Paste key button. Submission still requires sign-in and the existing
device-bound server checks. Refreshes preserve the draft; submission, dialog
closure, explicit cancel/sign-out and authenticated session loss clear it.
Enter cannot accidentally trigger the dialog's default sign-in button.

Baseline account/licensing CTest: **2 passed, 0 failed**. After the fix:

```powershell
# Existing Qt/MinGW on PATH; APOLLO_TEST_NO_HARDWARE=1.
cmake --build build --parallel 2 --target Apollo account_dialog_tests
ctest --test-dir build -R '^(account_dialog|licensing|app_updates|app_update_access|desktop_smoke|layout_restart|internal_tools_boundary)$' --output-on-failure --parallel 1 --output-junit license-paste-final.xml
./build/account_dialog_tests.exe
```

**7/7 suites passed**, zero failures/skips; **43 account UI checks passed**.
Paste tests use synthetic strings and an offscreen clipboard, never the user's
Windows clipboard, real keys, sign-in, database, device provisioning or output.
Report: `build/license-paste-final.xml`. Backend/Python suites were not rerun for
this UI-only correction. Real Windows clipboard paste remains a user acceptance
check; the automated checks exercise Qt Ctrl+V and explicit paste behavior.

After the user closed Apollo, only `dist/Apollo/Apollo.exe` was replaced with the
hash-matching tested build. Four existing settings files retained their hashes.
Rollback executable: `artifacts/previous-bundles/Apollo-before-license-paste-7b3fdbe.exe`.
No backend/database/service, public route, key-validation rule or dependency changed.

## Licensed MLB menu (October 7, 2026)

Started with a clean tree at `375a5818d7a85217cc8b5185f5dca574a3b141fd`;
implementation is `cb0f6c974c5288d5b9b86f126b860518317c4b07`, on
`feat/mlb-licensed-menu`, stacked on the owner-directory branch. No AGENTS.md
applied. Existing settings, source scripts, capture/vision processing and native
Titan transport were not replaced. See the
[menu authorization contract](commercial-package-boundary.md#licensed-mlb-menu).

Commands (Qt/MinGW and the existing local SDK on PATH; hardware disabled):

```powershell
$env:APOLLO_TEST_NO_HARDWARE='1'
$env:CUDA_VISIBLE_DEVICES=''
cmake --preset windows-local
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --parallel 2 --output-junit mlb-menu-baseline.xml
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/mlb-menu/baseline -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/mlb-menu/backend-final -MaxBuildJobs 2
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/mlb-menu/python
ctest --test-dir build --output-on-failure --parallel 1 --output-junit mlb-menu-complete.xml
./build/licensing_tests.exe
./build/licensing_tests.exe --contract artifacts/mlb-menu/backend-final/lease-contract.json
# From server:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
```

- Initial existing-test run: backend **135 passed, 0 failed, 0 skipped**;
  desktop **60/61 passed**, Data Studio's initial playback-speed fixture failed.
  Backend initialization/build overlapped additive endpoint implementation, so
  this is not asserted to be a pristine pre-edit backend build.
- Final backend: **139 passed, 0 failed, 0 skipped**, 1m53s. New disposable
  PostgreSQL cluster, migration tests and three-row isolated backup/restore passed.
  No pending model changes or new migration. First new-test run had two assertion
  errors: nanosecond equality against PostgreSQL microsecond timestamps and
  expecting 409 instead of the existing 403 replay rejection. Corrected those
  test expectations; no server security checks were weakened.
- Python: **754 passed, 0 failed/errors, 3 skipped** (757 total). Skips are
  absent optional image fixtures, not successful GPU/hardware checks.
- Final complete CTest: **61 passed, 0 failed, 0 skipped**, 194.07s. Intermediate
  runs had one CV input-timing failure and one native smoke/internal-tools failure;
  both passed unchanged on recheck and in the final full run. These intermittent
  results are retained, not evidence of zero regressions or a diagnosed flake fix.
- Native licensing: **65 checks passed**. Actual ASP.NET-generated execution and
  menu contracts: **14 checks passed** using Windows CNG. CI now requires both
  `lease-contract.json` and `menu-contract.json`; missing evidence is fatal.
- Isolated encrypted-backup fixture: **13 passed, 0 failed, 0 skipped**, including
  short/full Windows aliases, denied redirection and allowlist verification. This
  does not verify an off-PC backup.

Reports: `artifacts/mlb-menu/{baseline,backend-final}/backend.trx`,
`artifacts/mlb-menu/python/summary.json`, `build/mlb-menu-*.xml`. The test-only
authorized menu screenshot, `artifacts/mlb-menu/menu.png`, was visually reviewed.
It uses temporary settings and a test callback, not a production bypass. The
menu test also checks expiry/sign-out, denied/direct completion, all four sidebar
pages, cancellation of late approval, and preservation of the existing capture
process. No physical device or actual controller output was used.

Packaging used `cmake --install build --prefix artifacts/mlb-menu/bundle`, the
pinned `windeployqt` release flags from `tools/build.ps1`, bundled notices/licenses,
and `tools/package-verified.ps1 -Commit cb0f6c974c5288d5b9b86f126b860518317c4b07
-BundleRoot artifacts/mlb-menu/bundle`. Both distribution allowlists and the
packaged no-hardware smoke test passed. The generated-plugin sync script correctly
refused the artifact destination; the clean CMake-installed allowlist was used
without broadening that guard. Artifact and checksum:
`artifacts/release/Apollo-cb0f6c974c5288d5b9b86f126b860518317c4b07.zip{,.sha256}`.

Private installation: publish to the separate `cb0f6c9-mlb-menu` backend release;
`Backup-VerifyStaging.ps1` restored the full protected snapshot, verified candidate
migrations/original rows and previous-binary readiness. Guarded CheckOnly passed;
the owner-approved `Upgrade-StagingService.ps1` exited **0**. Its protected receipt
confirms controlled restart, preserved keys/configuration/records, unchanged
adjacent database/Cloudflare/update services and loopback bindings. Independent
HTTPS checks returned exact live/ready bodies; update readiness remained **204**.
No public route, key rotation, account reset or off-PC transfer occurred.

After the user closed Apollo, the previous desktop was preserved at
`artifacts/previous-bundles/Apollo-before-mlb-cb0f6c9`; the tested bundle replaced
`dist/Apollo`. **112 installed files** match the verified bundle, and **four user
settings files** retain their hashes. The additional post-copy smoke command was
blocked by tool policy and was not run; the pre-copy package smoke succeeded.
Normal launch, real-account sign-in/key redemption and visual menu acceptance
remain manual checks. No production account/key was created merely to test this.

[PR #19](https://github.com/petetheprogrammer/cv/pull/19) contains this change.
At the recorded check, [code-run CI](https://github.com/petetheprogrammer/cv/actions/runs/37716098160)
had a successful backend/migration job; Windows was still installing pinned tools.
This is not a passing overall CI/release gate. Parent PR CI had already failed its
encrypted-backup step even though that fixture passes locally. Consult the latest
PR checks separately from local results. Commercial native execution, package
publishing, customer-release readiness and physical/GPU acceptance remain blocked
or unverified; unlocking settings does not remove those limitations.

## Private staging/onboarding synchronization (October 7, 2026)

Started at `a70f6b2ada31dbb443dd6a650eeef2ffc32ec679` on
`feat/customer-update-integration`, with existing uncommitted staging-service
scripts/docs preserved. No applicable AGENTS.md was found. The installed desktop
expected policy v2 but the running dd49e35 backend still supplied policy v1.
This work streamlines the disclosed acceptance flow; it does not remove consent,
silently enroll existing accounts, publish a customer release or route the backend.

Baseline: backend **81 passed**, Python **751 passed / 0 failed / 3 optional
image-fixture skips** (754 total). Initial CTest had **57 passed / 2 failed /
1 dependency not run**. Desktop smoke/internal-tool subprocesses timed out at
shutdown: a read-only debugger trace showed the discovery future waiting in
`HidD_GetProductString`. Smoke/layout/no-hardware modes now omit real HID discovery
and reject `--connect`/`--hardware-report` before settings are created. This is a
test-isolation fix, not evidence that the actual hardware driver's behavior changed.

Post-change local results:

- **84 backend passed / 0 failed / 0 skipped**, including real PostgreSQL migrations,
  browser/PKCE signup, old/withdrawn-policy gating, CSRF, local-return protection,
  report isolation/deletion/redaction and expiry/outage tests. The three-row
  disposable backup/restore check passed. EF reports no pending model changes.
- **60/60 CTest targets passed**, both the parallel verification run and the later
  complete build/deploy run. The local desktop bundle was refreshed; the previous
  generated bundle remains recoverable under `artifacts/previous-bundles/`.
- **3/3 real ASP.NET-issued lease contract checks passed** in the desktop verifier.
- Full Python rerun: **751 passed / 0 failed / 3 unchanged optional-fixture skips**
  (754 total), `artifacts/sync-final-python/summary.json` and per-file reports.
- **10/10 inert service-preflight tests** and **4/4 upgrade safety checks** passed;
  no real service/database is touched by these fixture tests.
- A protected snapshot of the actual staging database restored into an isolated
  cluster with every original table's contents/count matching. Candidate migrations
  preserved original rows; candidate and previous binaries both became ready on
  that migrated copy. Read-only upgrade preflight passed against the live service.
  The first backup attempt hit inherited process-pipe waiting; it was stopped only
  for its exact isolated cluster and corrected, not reported as a successful restore.

The first new backend test run was **79 passed / 5 failed**: old tests expected a
second login after signup, and one new old-policy fixture omitted SaveChanges.
Expectations were updated for direct signup sign-in while retaining local-URL,
state/verifier and authorization checks; the fixture now saves its intended state.
The failed TRX is retained separately from the passing final run.

Commands from the repository root (local Qt/MinGW/bootstrap paths on PATH,
`QT_QPA_PLATFORM=windows`, `APOLLO_TEST_NO_HARDWARE=1`, `CUDA_VISIBLE_DEVICES=''`):

```powershell
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/sync-baseline-python
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/sync-final-python
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/sync-backend-final -MaxBuildJobs 2
cmake --preset windows-local
cmake --build --preset windows-local --parallel 2
ctest --preset windows-local --parallel 2 --output-junit ../artifacts/sync-final-ctest.xml --output-on-failure
./build/licensing_tests.exe --contract artifacts/sync-backend-final/lease-contract.json
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Deploy -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-StagingServiceSetup.ps1 -OutputDirectory artifacts/sync-staging-preflight
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-StagingUpgradeSafety.ps1 -OutputDirectory artifacts/sync-upgrade-safety
# In server/ with the per-user .NET SDK on PATH:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
```

Reports: `artifacts/sync-backend-final/backend.trx`, its `lease-contract.json`,
`artifacts/sync-final-ctest.xml`, `build/test-results.xml`, Python summary/per-file
reports, and the two staging-safety `results.json` files. Real backup snapshots,
logs and verification receipts contain private account data and remain **only**
under protected staging storage, never uploaded as CI evidence.

The first upgrade administrator prompt was cancelled. After renewed owner
approval, the stale-backup check correctly refused an added dashboard audit row;
a fresh backup/restore preserved that row too. The owner-approved upgrade then
**succeeded**, including the additive Discord schema migration (integration stays
disabled), actual health bodies and a controlled backend-service restart. The
database, Cloudflare and update service retained their running PIDs. Configuration,
all original key bytes and pre-existing account/application rows were preserved
(apart from the documented public OAuth upsert/migration history). No new public
route, owner/account reset, customer promotion or physical hardware operation.

The running private candidate is `20261007-onboarding-candidate`, published from
the locally tested source in this change; its DLL hash is in the protected restore
receipt. It is not a signed, promoted or GitHub-CI-produced customer artifact.
Genuine desktop sign-in, explicit acceptance and ticket/report upload are still
required to verify the real-PC collection flow. No diagnostic profile was silently
uploaded for the user. Hosted CI is separate from these local results. Hardware/TPM,
public hosting, installer acceptance, signing and commercial-engine limitations
remain applicable.

## Review corrections after dd49e35 (October 2, 2026)

Started from clean main at dd49e35d01b246c90a8e534905a0abac464cd423;
fetch confirmed origin/main had no newer fix. No applicable ancestor/nested
AGENTS.md was found. Work is on fix/licensing-policy-paths-contract, not a
production deployment. No physical Titan/controller/capture operation was run.

Fresh pre-edit local baseline: 55 CTest targets passed; Python 689 passed,
0 failed, 3 optional-fixture skips; backend 27 passed and disposable three-row
backup/restore passed. Evidence is in artifacts/review-baseline. The historical
[main CI run 37026687625](https://github.com/petetheprogrammer/cv/actions/runs/37026687625)
had Python 682 passed, 7 failed, 3 skipped: six compiler/import failures and one
model-history path assertion. Its backend passed, but its uploaded evidence lacked
lease-contract.json. These are real CI failures, not successful checks.

Current local verification: **56/56 CTest**, **700 Python passed / 0 failed / 3
skipped** (703 total), **28 backend passed / 0 failed / 0 skipped**, and **3/3
real ASP.NET-to-desktop lease contract checks**. The CTest licensing executable
includes 43 assertions, with real signed native-package fixtures and software CNG
keys. Native engine execution is unavailable by design, NOT a passed engine test.

Commands from the repo root (prepend the same local tools/Qt/MinGW paths described
below; set QT_QPA_PLATFORM=windows, APOLLO_TEST_NO_HARDWARE=1, CUDA_VISIBLE_DEVICES=''):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Deploy
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/review/python
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/review/backend
./build/licensing_tests.exe --contract artifacts/review/backend/lease-contract.json
./.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/path_security_tests.py tests/unit/gpc2_compiler_tests.py tests/unit/model_data_tests.py tests/unit/commercial_boundary_tests.py tests/unit/ci_policy_tests.py -q -p no:cacheprovider --junitxml=artifacts/review-focused.xml
# From server/:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
# After committing the verified source; substitute its actual 40-character SHA:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package-verified.ps1 -Commit TESTED_COMMIT
```

Reports: build/test-results.xml, artifacts/review-build-deploy.log,
artifacts/review/python/summary.json and per-file XML/text,
artifacts/review/backend/backend.trx and lease-contract.json,
artifacts/review-backend.log, artifacts/review-focused.xml. Final archives and
checksums are under artifacts/release, named for the tested commit. The dedicated
fix PR's GitHub Actions run is required before merging; local results alone are
not remote CI evidence. The completion report links the inspected PR/run.

The first fix-PR run (37036943996) passed Python 700/0/3 and backend 28/0/0,
but CTest reported 53 passed, 2 failed (native maximized layout and desktop
smoke), and 1 dependent restart not run. The captured layout and exact smoke
geometry require a sufficiently large native Windows display. CI now provisions
and verifies 1920x1080 on the disposable hosted runner before running the same
unmodified UI assertions, and uploads smoke JSON/screenshots on failure. The
helper refuses changes outside GitHub-hosted runners; local `-CheckOnly` only
queries the display. No local customer display configuration is changed. See
Microsoft's [dynamic display-mode API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-changedisplaysettingsw).
After that CI-only change, full local CTest (56/56), Python (700/0/3), backend
(28/0/0), backup/restore and the real lease contract (3/3) passed again. Commands:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/prepare-ci-display.ps1 -CheckOnly
ctest --preset windows-local --output-junit ../artifacts/review/ctest-after-ci-display.xml --output-on-failure
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/review/python-after-ci-display
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/review/backend-after-ci-display
./build/licensing_tests.exe --contract artifacts/review/backend-after-ci-display/lease-contract.json
```

Both the PowerShell wrapper and native helper also rejected non-CI change
requests as intended. The complete logs are artifacts/review-*-after-ci-display.log.

Regression details:

- Real GetShortPathNameW aliases compile the same bytes and preserve model/dataset
  identity. Component-by-component lstat rejects actual junctions, symlink/reparse
  metadata and traversal before alias resolution. In-source redirects are denied,
  as are redirected programmer paths. The model-history test now requires both
  the canonical expected path AND samefile identity, not literal alias spelling.
  See Microsoft's [file attributes](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getfileattributesw).
- Missing publisher/signature, edited manifest/payload, wrong product, copied
  devices, expiry, direct/native invocation and live protected switching fail
  closed. Renamed packages retain their signed identity. Customer placeholders
  have no commercial implementation to recover by editing/renaming; ordinary
  custom Python still runs. The actual release CMake configuration is tested to
  reject development bypasses. Native signing/encryption does not make historical
  editable source copies uncopyable; see commercial-package-boundary.md.
- Policy apollo-profile/2 is required for activation and lease renewal. Tests
  cover withdrawal/deletion, old/missing policy, explicit reacceptance, unchanged
  issued expiry, no-upload/failed-upload/unknown-field cases, and owner revocation.
  Existing outage/clock rollback/controller cancellation checks remain enabled.
  A new test initially compared a 100-nanosecond CLR timestamp with PostgreSQL's
  microsecond storage. It now compares the exact stored expiry/token digest before
  and after withdrawal; the equality assertion is retained, not relaxed.
- Contract output uses an absolute workspace path, is required before upload and
  after extraction, and is checked by the real Windows CNG verifier. Test fixture
  keys/databases are disposable. No hand-authored substitute token is used.

Commercial Auto Swing engine/ABI, protected device-possession integration and
native output boundary are unfinished and blocked, as are customer promotion
flags. TPM/hardware/manual browser/public-deployment/recovery limitations below
remain applicable. Old generated bundles are retained in artifacts/previous-*
and are not included in the new customer artifact.

## Original milestone evidence (historical dd49e35)

Baseline started October 2, 2026 on the second Windows PC.
Commit: `43f8f99faa1af00c9d41fdc38924769e24221170`.
`git status --short --branch`: `## main...origin/main` (clean).
No applicable AGENTS.md or existing GitHub Actions workflows were found.

The baseline has CTest C++/Qt executables and Python unittest files, but no backend
test project. `dotnet test` on the web project is not evidence of backend tests.
The Python runner runs test files in separate processes to avoid conflicting
module names in the existing worker/annotation tests. All result files go under
ignored `artifacts/`; CTest smoke settings go under ignored `build/smoke/`.

Hardware: no automatic physical Titan connection/programming or controller
output is permitted. Live capture, CUDA performance, hardware TPM provisioning,
Titan firmware compatibility and console behavior require separate manual
acceptance. Fixture tests do not count as those hardware checks.

## Baseline results (before implementation)

| Command / report | Passed | Failed | Skipped / not run |
| --- | ---: | ---: | ---: |
| `dotnet build server/Apollo.Server -c Release` | Build succeeded, 0 warnings | 0 | No backend tests existed |
| `python tools/run-python-tests.py --output artifacts/baseline/python` | 651 | 32 | 3 |
| Same runner after installing missing CPU-only dependencies, output `artifacts/baseline/python-equipped` | 682 | 1 | 3 |
| `cmake --preset windows-local`; `cmake --build --preset windows-local --parallel 4` | Build succeeded | 0 | GPU/hardware not exercised |
| `ctest --preset windows-local --output-junit ../artifacts/baseline/ctest.xml --output-on-failure` (offscreen) | 38 | 3 | 1 dependency not run |
| Native-window rerun below | 3 | 0 | 0 |

31 initial Python failures were missing training/annotation/Pillow/Torch/etc.
dependencies. The remaining failure was the existing GPC evidence hash check:
core.gpc/types.gpc expected original CRLF bytes but the global checkout policy
converted them to LF. Their explicit .gitattributes CRLF entries preserve the
original documented hashes. No expected digest or assertion was changed.

Offscreen Qt caused workspace_layout_native and desktop_smoke to fail, and
layout_restart was not run because its fixture failed. The rerun used
QT_QPA_PLATFORM=windows and:

```powershell
ctest --preset windows-local -R 'workspace_layout_native|desktop_smoke|layout_restart' --output-junit ../artifacts/baseline/native-window.xml --output-on-failure
```

The three skips are existing optional source-frame tests in green_meter_tests,
not successful hardware checks. After creating the test-only training/annotation
runtime junctions, CMake registers their existing tests too: the final count is
55 targets, not the original 42. The new licensing target is included.

## Completed-suite commands and evidence

Use PowerShell from the repo root. On this PC, prepend .tools/bootstrap/Scripts,
.deps/Qt/Tools/mingw1310_64/bin and .deps/Qt/6.10.3/mingw_64/bin to PATH; use the
installed per-user .NET executable when dotnet is not already on PATH.

```powershell
$env:QT_QPA_PLATFORM = 'windows'
$env:APOLLO_TEST_NO_HARDWARE = '1'
$env:CUDA_VISIBLE_DEVICES = ''
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Deploy
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/final/python
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1
./build/licensing_tests.exe --contract artifacts/backend-tests/lease-contract.json
# In server/:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
```

Recorded successful results: **55/55 CTest targets**, **689 Python passed / 0
failed / 3 skipped** (692 total), **27 backend passed / 0 failed / 0 skipped**,
and **3/3 cross-language contract checks**. Backend includes 17 integration tests
and 10 profile-policy cases. No pending EF model changes. .NET builds have zero
warnings. Qt reports optional Vulkan headers unavailable; this is not a tested
Vulkan/CUDA backend and did not fail the existing build.

Reports: build/test-results.xml, artifacts/final-build-deploy.log,
artifacts/final/python/summary.json and per-file XML/text reports,
artifacts/backend-tests/backend.trx, artifacts/backend-tests/run.log. An earlier
complete CTest run is also in artifacts/final-ctest.xml (55 passed). The baseline
reports remain separate. Test settings are isolated under artifacts; Python
imports are configured offline, without automatic dependency installation.

New tests initially caught/fixed an incorrectly typed OAuth auth_time claim,
test-host configuration order, refresh-token replay grace, and a backup-command
PowerShell argument bug. These were implementation/test-harness failures, not
baseline regressions. Assertions were retained; refresh reuse is explicitly
configured to zero leeway.

First-time account creation now preserves the pending native PKCE return URL
through registration and validation errors. An end-to-end browser/token test and
three external-return-URL rejection cases cover this path.

A later full run exposed an existing timing-test flake in
`test_latest_wait_times_out_without_a_value`: Python 3.12's coarse Windows
monotonic clock and floating-point deadline subtraction can ask Condition.wait
for slightly more than 0.01 seconds after a wakeup. The baseline worker source
was unchanged. The test now advances the condition's clock deterministically
past the deadline, retaining its real wait and all assertions. No capture-worker
behavior was changed for this test. The failed run is preserved as
artifacts/pre-final-timing-failure.log; the final run is reported separately.

Publishing now declares the Windows runtime in the project lockfile and uses
locked restore. A publish followed by a locked test restore was verified not to
change that lockfile. Single-file publishing is not enabled; the versioned server
artifact contains the complete self-contained Windows publish directory.

Additional checks:

- Test-Backend invokes Test-BackupRestore: pg_dump/pg_restore into two freshly
  generated databases, with all three fixture rows recovered. No customer backup
  was restored; real-data recovery remains a manual release condition.
- `cmake --preset windows-local -B .tools/release-bypass-check
  -DAPOLLO_DEVELOPMENT=ON` rejects RelWithDebInfo with the explicit Debug-only error.
- New-Staging prepared D:\ApolloLicensingStaging on loopback port 15432 without
  touching the pre-existing 5432/5078 deployment. Setup refused a second invocation
  on that directory and left the protected configuration hash unchanged.
- Local read-only collector returned schema 1 with known CPU/GPU/package metadata;
  no report was uploaded and no capture/USB/GPU computation was started.
- Native protected-software-key tests create a uniquely named throwaway CNG key,
  check signing/persistence/export policy, and delete only that test key. They do
  not provision or claim a tested TPM key.
- Packaging smoke uses a new temporary settings directory, no --connect argument,
  and no controller output. Archives/checksums/manifests live in artifacts/release;
  their filenames identify the source commit. Dist/Apollo is the installed bundle,
  not a copy of the repository or personal runtime/data folders.

GitHub-hosted runs/protection enforcement are not verified merely by passing
these local commands. See backend-operations.md for the inspected plan limits and
owner promotion gate. No production promotion, service registration, certificate
trust change, physical Titan programming, or real customer database test occurred.

## Remaining manual acceptance / unimplemented release work

Browser UX and callback cancellation with an explicitly trusted local certificate;
owner credential setup; genuine TPM provisioning/reboot behavior; two physical-PC
transfer; live capture/GPU performance and physical Titan/controller/slot/compiler
behavior; deployed Windows-service identity/ACLs; public TLS/domain/proxy behavior;
full-schema/data backup recovery and encrypted off-machine retention.

No installer/elevation flow exists here, so UAC cancellation is **not applicable,
not passed**. Existing-directory refusal is tested. Billing, hardened paid packages,
marketplace/updater, email verification/recovery/MFA and automatic remote-control
tools are not implemented. Tests reduce regression risk; they do not prove zero
regressions, hardware compatibility, or an uncrackable client.
# Public-hosting/manual-key preparation, October 7, 2026

Baseline: `5a88c3d1891e62e76a349551915bd062c0f1bd50`, clean working tree on
`fix/frictionless-private-onboarding`. New work is isolated on
`feat/public-licensing-readiness`; no live service/configuration/key or DNS changes.
The owner deferred Resend enrollment and second-PC backup connectivity. Public
hosting and customer rollout remain unverified/disabled; see
[actual setup and remaining gates](public-licensing-hosting.md).

Local commands (repository root unless noted; builds limited to two jobs):

```powershell
./server/scripts/Test-Backend.ps1 -Results artifacts/https-manual-keys/baseline -MaxBuildJobs 2
./server/scripts/Test-Backend.ps1 -Results artifacts/https-manual-keys/reviewed -MaxBuildJobs 2
# From server/, with the installed .NET SDK on PATH:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release
# From root, with .tools/bootstrap/Scripts and project Qt/MinGW bins on PATH:
cmake --build build --parallel 2
# APOLLO_TEST_NO_HARDWARE=1; CUDA_VISIBLE_DEVICES empty:
ctest --test-dir build --output-on-failure --parallel 2 --output-junit https-manual-keys.xml
./build/licensing_tests.exe --contract artifacts/https-manual-keys/reviewed/lease-contract.json
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/https-manual-keys/python
./tools/Get-AgeTestTool.ps1
./server/scripts/Test-EncryptedBackup.ps1 -AgeDirectory .tools/age-v1.3.2/age
./server/scripts/Test-PublicHostingSafety.ps1
./server/scripts/Test-StagingServiceSetup.ps1 -OutputDirectory artifacts/https-manual-keys/staging-service
./server/scripts/Test-StagingUpgradeSafety.ps1 -OutputDirectory artifacts/https-manual-keys/staging-upgrade
```

Baseline backend: **84 passed / 0 failed / 0 skipped**, plus PostgreSQL fixture
backup/restore of all three rows. Baseline native licensing CTest passed (1/1).
New coverage includes concurrent/replayed redemption, expiry/revocation, account
isolation, rate limits, CSRF, additive migrations, trusted-proxy/socket boundaries,
mail encryption/retries/idempotency, verified-email enforcement, password-reset
session invalidation and owner MFA/recovery. Backend verification uses uniquely
named isolated clusters, never the live database.

The first expanded backend run had **104 passed / 5 failed / 0 skipped**: a new
email-test parser was wrong, authenticator setup invalidated its own cookie, and
the existing Discord migration test assumed it was the last migration. Fixed the
parser; refreshed the correctly password-authenticated setup session after Identity
changed its stamp; selected the named migration/predecessor while preserving its
data-preservation assertions. The next run passed all 109 tests. Additional public
boundary/redemption tests expanded this to 117 (final results below).

C++ build succeeded. CTest **60 passed / 0 failed suites**. Python **751 passed /
0 failed / 3 skipped** (754 total); optional captured/reference images absent.
CTest's aggregate pass does not erase those Python skips. No physical Titan,
capture-card, GPU inference or TPM provisioning acceptance was performed.

Encrypted-backup tests use only inert files/throwaway test identity: 13 checks,
including encryption/decryption, exact archive allowlist, no overwrite, changed
dump/tool rejection, junction rejection, and an actual Windows short-path alias
producing the same archive members. The first implementation encountered
a Windows PowerShell/.NET Framework nonseekable ZIP-stream error; the exporter
now streams Windows tar directly into pinned age without a plaintext archive.
No real backup was transferred, and off-PC disaster recovery is not claimed.

Live read-only observations: existing licensing live/ready returned their genuine
200 JSON bodies, the update origin returned 204, and licensing/database/cloudflared/
update Windows services were Running/Automatic. No service restart, Cloudflare
dashboard health check, public hostname creation, certificate replacement or live
database migration was performed for this change.

Evidence stays under ignored `artifacts/https-manual-keys/` and
`build/https-manual-keys.xml`; only fixture test reports belong in CI artifacts.
Do not upload generated test identity files, any real snapshot, or service config.
GitHub results and final local command results are recorded separately below.

Final local results for this source revision: backend **117 passed / 0 failed /
0 skipped** (`reviewed/backend.trx`), PostgreSQL fixture backup/restore passed,
native server-issued lease contract **6 checks passed**, encrypted export **13
passed / 0 failed / 0 skipped**, public-host preflight **8/0/0**, existing staging
service safety **10/0/0**, existing upgrade safety **4/0/0**. Locked restore and EF
pending-model check passed. The initial preflight harness stopped on expected
child-process stderr; it now checks a sanitized status plus exit code, with all
rejection assertions retained. GitHub-hosted CI is a separate subsequent check.

Review follow-up preserves verification/logout access for a pre-rollout unverified
browser session without allowing protected support/API access. Backup member names
are built from directory entries, not offsets across 8.3/full path spellings.

Additional local packaging/recovery evidence for code commit
`f0770e3a6c6d2a1c91570aedb7ec99b8d2b8de9c` (before that small review follow-up):

```powershell
cmake --install build --prefix artifacts/https-manual-keys/bundle
# Run project windeployqt against that isolated bundle, then:
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package-verified.ps1 -Commit f0770e3a6c6d2a1c91570aedb7ec99b8d2b8de9c -BundleRoot artifacts/https-manual-keys/bundle
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Publish-Server.ps1 -OutputPath artifacts/https-manual-keys/server-f0770e3 -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Backup-VerifyStaging.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory C:\Users\kaitl\Desktop\Apollo\artifacts\https-manual-keys\server-f0770e3
```

Allowlisted desktop packaging/smoke passed; archive, metadata and SHA-256 are in
`artifacts/release/Apollo-f0770e3a6c6d2a1c91570aedb7ec99b8d2b8de9c.*`.
Self-contained backend publish passed. The actual existing staging snapshot was
restored into an isolated PostgreSQL cluster: original rows matched; candidate
migrations preserved them; candidate and previous binary both passed readiness on
the migrated copy. The source database/keys/service remained unchanged. Sensitive
backup/config/logs stay inside the protected staging backup directory, not Git/CI.
This verifies local recovery, **not transfer or restoration on the second PC**.

PR: https://github.com/petetheprogrammer/cv/pull/16 (stacked on #15). Initial GitHub
run https://github.com/petetheprogrammer/cv/actions/runs/37584039959 passed the
backend/migration job; Windows verification was still running when the review
follow-up was prepared. Do not treat that as final head-commit CI success.

The follow-up run [37584630084](https://github.com/petetheprogrammer/cv/actions/runs/37584630084)
passed all 117 backend tests, migrations, fixture restore and server publish.
Windows failed after its safety suites reported 10/4/8 passing cases: the final
expected rejected child process left `LASTEXITCODE=1`, which Actions propagated.
The safety harnesses now explicitly return success only after every assertion.
Six focused CI-policy tests pass locally, including execution through the actual
PowerShell runner epilogue and an intentionally inverted fixture assertion that
must still produce a failing process. This does not claim the rest of that failed
Windows run executed; a new hosted run is required.

### Resend sender preparation (same date, after provider signup)

The owner subsequently created a free Resend account and approved the sending-only
subdomain `mail.sleetvision.com`. Its three exact DKIM/sending records were added
without changing the nine existing DNS records. Public DNS resolution matches the
provider values, Resend reports Verified, and the owner selected Enforced TLS.
Receiving remains disabled; tracking was not configured. No key or private message
is recorded in this repository. Off-PC backup setup is still explicitly deferred.

`powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-AccountMailSetup.ps1`
passed **12/0/0** inert checks: DPAPI roundtrip/no plaintext, owner/SYSTEM-only ACL,
unchanged existing config, no credential overwrite, and invalid/redirected path or
key rejection. Evidence: `artifacts/verification/mail-setup/summary.json`. The six
CI-policy tests also pass with this harness included in the Actions-epilogue check.
These tests send nothing and touch no live services; the interactive helper stages
a credential and offers an explicit provider simulation, not mailbox acceptance.
Real mail activation/verification/reset and public HTTPS remain separate checks.
The owner subsequently entered the key in the masked local helper; its protected
receipt records provider HTTP **200 / accepted** for `delivered@resend.dev` only.
No real customer/owner message or backend configuration was used in that test.

The optional owner-approved private activation helper adds six configuration
preservation/rejection checks: the mail fixture suite now passes **18/0/0**.
An additional local snapshot of current staging restored/migrated successfully;
the guarded upgrade and mail-activation **CheckOnly** passed without changing
services/configuration. The first administrator launch did not complete, so this
is not yet live activation evidence.

Hosted run [37590404567](https://github.com/petetheprogrammer/cv/actions/runs/37590404567)
passed backend and Windows safety suites, confirming the exit-code fix. Python
reported **752 passed / 1 failed / 3 skipped**: the new nested PowerShell test
inherited PowerShell 7's `PSModulePath` through Python, so Windows PowerShell could
not find its built-in `Get-FileHash`. Child test processes now let Windows
PowerShell construct its own module path. Seven focused policy tests pass locally,
including a foreign-module-path regression and the asserted failure-path check.
No path-security or other assertion was removed. A subsequent hosted run is still
required; the desktop build/contract/packaging stages did not run in that failed run.

### Private mail activation and recovery (same date)

The owner explicitly approved private upgrade/mail activation and reopening the
Windows administrator prompt. A verified current snapshot passed isolated restore,
candidate migrations, original-row checks and previous-binary readiness. The
guarded backend upgrade succeeded. The following mail step initially failed:
Windows PowerShell converted `File.Replace(..., $null)` into an empty backup
pathname. An inert reproduction raised `ArgumentException`; an explicit
`[NullString]::Value` succeeded. The original configuration and keys had not been
changed. The backend was restarted with that configuration; live/ready recovered.

The helper now uses the tested atomic replacement, removes only its own temporary
file, avoids rewriting an already-unchanged configuration during recovery and
records only a stage/type/recovery-status failure receipt. No exception text or
secret configuration is emitted. Six additional inert assertions cover actual
replacement, restoration, preserved private ACLs, locked-target rejection and
temporary-file cleanup. Local commands:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-AccountMailSetup.ps1
./.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/ci_policy_tests.py -q -p no:cacheprovider --junitxml=artifacts/verification/mail-setup-ci-policy.xml
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Backup-VerifyStaging.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\20261007-account-mail
# Use the exact newly verified protected backup/pending folders, never secrets:
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Enable-StagingMail.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\20261007-account-mail -VerifiedBackup <verified-folder> -PendingDirectory <pending-folder> -CheckOnly
# Same activation command elevated, without -CheckOnly, after owner approval.
```

Results: mail fixtures **24 passed / 0 failed / 0 skipped**; focused Python policy
tests **7 passed / 0 failed / 0 skipped** (11.39 seconds). Fixture evidence remains
in `artifacts/verification/mail-setup/summary.json` and
`artifacts/verification/mail-setup-ci-policy.xml`. A fresh snapshot and CheckOnly
passed, then corrected elevated activation exited **0**. Protected upgrade and
activation receipts verify original rows/keys, genuine live/ready HTTP 200, a
controlled mail-enabled restart and loopback-only 7443/15432 listeners. Independent
comparison confirmed every non-mail config setting was unchanged. Database,
Cloudflared and update services retained their running PIDs; update readiness
returned **204**. Two obsolete protected temporary config files from the failed
attempt were removed after verifying their exact paths/access controls. Existing
database, signing material, backups and DPAPI pending credential were retained.

No public route, off-PC transfer, password reset, owner MFA enrollment or hardware
action occurred. Inbox verification was handed to the owner in the browser; API
acceptance of a simulation is not evidence of actual receipt. No full desktop
suite was rerun locally for this PowerShell-only activation fix.

Hosted run [37591800690](https://github.com/petetheprogrammer/cv/actions/runs/37591800690)
passed backend/migrations and Python (**754 passed / 0 failed / 3 skipped**, 757
total), confirming the module-path fix. It subsequently failed in the inert
encrypted-backup step (`Backup archiving failed`). Its desktop build, native
contract and packaging stages did not run; release gate was skipped. That separate
Windows-runner archive failure remains unresolved, not a passing release check.

### Simplified account and key activation (October 7)

Started from clean `feat/public-licensing-readiness` at
`3728df0697730b758207d273960224b4bd18283f`. No applicable AGENTS.md was present.
During implementation the open desktop and private services were left running;
the later approved installation is recorded below. Existing mail credentials,
accounts, databases, signing
keys, settings, DNS and Cloudflare configuration were not changed.

Baseline: licensing/desktop smoke/layout restart **3/3 suites passed**
(`build/account-baseline.xml`); existing backend **117 passed / 0 failed / 0
skipped**, plus three-row disposable PostgreSQL backup/restore. Evidence:
`artifacts/account-simplification/baseline/`.

New isolated backend coverage verifies atomic key redemption plus PC assignment,
rollback on another-PC conflict/wrong device/stale login, invalid/expired/revoked
keys, deliberate policy withdrawal, copied tokens, replay, simultaneous PCs,
rate limits, account-status isolation and signed-in browser identity. Existing
PKCE, consent, migration and controller-safety checks remain enabled.

Two intermediate runs failed one new expiry fixture: the first attempted an
expiry equal to its start, correctly rejected by the database time-range
constraint; advancing the whole clock instead correctly expired authentication.
The final fixture creates a valid past-start/now-expiry grant while keeping the
session current, and separately asserts expired-session HTTP 401. No constraint,
authentication check or assertion was disabled. Final backend: **126 passed / 0
failed / 0 skipped**, including disposable backup/restore. No pending EF model
change; no new database migration needed.

Commands from the repository root (Qt/MinGW and `.tools/bootstrap/Scripts` on
PATH for desktop commands; `APOLLO_TEST_NO_HARDWARE=1`, `CUDA_VISIBLE_DEVICES=''`):

```powershell
ctest --test-dir build -R '^(licensing|desktop_smoke|layout_restart)$' --output-on-failure --parallel 2 --output-junit account-baseline.xml
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/account-simplification/baseline -MaxBuildJobs 2
cmake --preset windows-local
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --parallel 2 --output-junit account-full-final.xml
./build/account_dialog_tests.exe artifacts/account-simplification/account-preview.png
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/account-simplification/python
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/account-simplification/reviewed -MaxBuildJobs 2
./build/licensing_tests.exe --contract artifacts/account-simplification/reviewed/lease-contract.json
# From server, with the existing pinned dotnet executable:
dotnet tool restore
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
```

Final native CTest: **61/61 suites passed** (90.84 seconds). New account dialog:
**31 checks passed**, without login, network calls, device-key provisioning or
controller output; isolated screenshot reviewed. Python: **754 passed / 0 failed /
3 skipped**, 757 total; the same optional green-meter image fixtures are missing.
The desktop verified the actual ASP.NET-issued lease: **6 checks passed**.
CTest's aggregate pass does not erase Python fixture skips. Hardware/GPU/Titan
acceptance and a real customer browser-to-desktop session are not claimed.

Evidence: `artifacts/account-simplification/reviewed/backend.trx`, server-produced
`lease-contract.json`, `python/summary.json`, `account-preview.png`, and
`build/account-full-final.xml`. The separate CMake-installed bundle is under
`artifacts/account-simplification/bundle/`, not the user's open `dist/Apollo`.
Its plugin files match the source and controller/internal-tool distribution
checks passed. Versioned packaging, allowlist validation and the isolated bundle
smoke test passed for code commit `8832ab9e0e12e385b301ea203588fd22e39cbbad`:
`artifacts/release/Apollo-8832ab9e0e12e385b301ea203588fd22e39cbbad.zip`
(SHA-256 `ce3bac43c5c8685330d5b5902d362cd60db193689bc7129413c27bbb75cfda86`).
The matching checksum and metadata files are alongside it. Commands:

```powershell
cmake --install build --prefix artifacts/account-simplification/bundle
# Deploy the existing pinned Qt runtime and notices as in the Windows build script.
powershell -NoProfile -ExecutionPolicy Bypass -File tools/Assert-ControllerDistribution.ps1 -BundleRoot artifacts/account-simplification/bundle
powershell -NoProfile -ExecutionPolicy Bypass -File tools/Assert-InternalToolsDistribution.ps1 -BundleRoot artifacts/account-simplification/bundle
powershell -NoProfile -ExecutionPolicy Bypass -File tools/package-verified.ps1 -Commit 8832ab9e0e12e385b301ea203588fd22e39cbbad -BundleRoot artifacts/account-simplification/bundle
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Publish-Server.ps1 -OutputPath <separate-candidate-directory> -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Backup-VerifyStaging.ps1 -Root <protected-staging-root> -CandidateDirectory <separate-candidate-directory>
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Upgrade-StagingService.ps1 -Root <protected-staging-root> -CandidateDirectory <separate-candidate-directory> -VerifiedBackup <newly-verified-backup> -CheckOnly
```

The separate self-contained backend publish succeeded. A new protected snapshot
of current private staging restored into an isolated database; candidate
migrations preserved the original rows and previous-binary rollback readiness
passed. The guarded upgrade **CheckOnly** validated existing rows/keys, candidate,
restore evidence and live service without changing them. No snapshot, secret
configuration or signing material was added to Git or public artifacts.

[PR 17](https://github.com/petetheprogrammer/cv/pull/17) is stacked on the existing
public-licensing-readiness branch, not merged or deployed. At the last check,
[hosted run 37653142283](https://github.com/petetheprogrammer/cv/actions/runs/37653142283)
had passed backend/PostgreSQL migrations, restore and server publishing; Windows
verification was still running, not passed. The pre-existing hosted
encrypted-backup failure above remains separate from this account UX change.
At that point installation still required a closed desktop and owner-approved
private restart. Revalidate backup preflight before every upgrade; never bypass
a stale-snapshot rejection.

### Owner-approved private account-UI installation (October 7)

After the owner said ready to install and closed Apollo, the guarded upgrade
CheckOnly passed again against the same protected restore-verified snapshot.
The owner approved Windows elevation. `Upgrade-StagingService.ps1` for candidate
`8832ab9-account-ui` exited **0**; its protected receipt confirms original rows,
configuration/key preservation, controlled backend restart, loopback-only
listeners and unchanged database/Cloudflare/update service PIDs. No reset,
new account, key regeneration, public route or off-PC backup was performed.

The locally tested `8832ab9` ZIP checksum was revalidated before installation.
All **112** extracted files matched the tested candidate, then the previous
generated `dist/Apollo` was moved to a uniquely named ignored
`artifacts/previous-bundles/Apollo-before-account-8832ab9-*` folder. All 112
installed file hashes matched; all **5** existing desktop settings files retained
their hashes. The desktop shortcut still targets the same installed executable.
No old bundle or customer data was deleted.

Installed no-hardware checks used isolated settings:

```powershell
$env:APOLLO_TEST_NO_HARDWARE = '1'
$env:CUDA_VISIBLE_DEVICES = ''
# Each process was started hidden, waited for up to 30 seconds, and exited 0:
./dist/Apollo/Apollo.exe --smoke-test artifacts/account-simplification/installed-smoke
./dist/Apollo/Apollo.exe --verify-layout artifacts/account-simplification/installed-smoke
powershell -NoProfile -ExecutionPolicy Bypass -File tools/Assert-ControllerDistribution.ps1 -BundleRoot dist/Apollo
powershell -NoProfile -ExecutionPolicy Bypass -File tools/Assert-InternalToolsDistribution.ps1 -BundleRoot dist/Apollo
```

Both installed-process checks passed; evidence is `results.json`,
`restart-results.json` and `apollo.png` in that isolated directory. Distribution
checks passed with no loose controller sources/bytecode and no internal tools.
The unchanged full source suites above were not rerun for this installation.
Independent live checks returned **200** with exact live/ready JSON bodies,
update readiness **204**, expected backend executable/automatic startup, and
only `127.0.0.1` bindings on 7443/15432. A combined extra verification command was
blocked before execution; no live account-mutation probe was performed. The
separate read-only health and isolated installed-desktop checks above did run.

Real browser/native sign-in, visible email confirmation and license-key entry
remain owner acceptance checks. The full hosted gate has not passed: the first
implementation run was cancelled by the subsequent documentation push after its
backend job passed; run 37653898105 was still running at the installation check.
The pre-existing hosted encrypted-backup issue remains unresolved. This private
installation is not a customer release or evidence that the commercial engine,
hardware, public HTTPS acceptance or off-machine recovery are complete.

### Owner user directory (October 7)

Started from clean `feat/simplify-account-licensing` at
`8b31e82e0decedc73e1ec60a30d56be8e44a9cae`; development branch
`feat/owner-user-directory`. This is an ASP.NET/Razor-only change, not desktop,
capture, GPU, script-settings or Titan work. No applicable AGENTS.md was present.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/owner-users/baseline -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Test-Backend.ps1 -Results artifacts/owner-users/final -MaxBuildJobs 2
# With existing Qt/MinGW runtime paths and APOLLO_TEST_NO_HARDWARE=1:
./build/licensing_tests.exe --contract artifacts/owner-users/final/lease-contract.json
# From server, with the existing pinned SDK:
dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build
```

Baseline: **126 passed / 0 failed / 0 skipped**, 1m19s. Final: **135 passed / 0
failed / 0 skipped**, 1m21s. Both backend runs used new disposable PostgreSQL
clusters and passed the three-row isolated backup/restore check; the suite also
retains migration compatibility checks. The actual ASP.NET-issued lease passed
**6** desktop verifier checks. No pending model changes; no new migration.
Evidence: `artifacts/owner-users/{baseline,final}/backend.trx` and the final
server-generated `lease-contract.json`. No desktop/Python/hardware suite was
rerun for this backend-only revision.

New checks cover anonymous/customer denial, current owner-role/disabled-state
rechecks, genuine owner MFA, public-ingress rejection (middleware and controller),
accounts without reports or Identity logins, case-insensitive literal search,
stable pagination across 104 fixture accounts, input/result bounds, HTML escaping,
expired/revoked/future/disabled-product grants, selected-account detail isolation,
no-store responses and audit events without search/email content. The rendered
views exclude actual fixture password hashes, security stamps, passwords,
access/refresh tokens and full device public keys. Viewing accounts preserves
credentials and creates neither email messages nor run leases. These checks use
synthetic accounts only, not live user passwords, resets or license redemption.

Code commit `43faf9f0b7f35a73b8a30a6ab64d13fe60184815` was published as a separate
private `43faf9f-owner-users` release. Commands:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Publish-Server.ps1 -OutputPath D:\ApolloLicensingStaging\releases\43faf9f-owner-users -MaxBuildJobs 2
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Backup-VerifyStaging.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\43faf9f-owner-users
powershell -NoProfile -ExecutionPolicy Bypass -File server/scripts/Upgrade-StagingService.ps1 -Root D:\ApolloLicensingStaging -CandidateDirectory D:\ApolloLicensingStaging\releases\43faf9f-owner-users -VerifiedBackup <fresh-verified-protected-backup> -CheckOnly
# Same guarded upgrade elevated without CheckOnly, after Windows approval.
```

Publish, full protected restore/candidate migration/original-row comparison and
previous-binary readiness passed. CheckOnly passed; the approved elevated upgrade
exited **0**. Its protected receipt confirms original rows/keys/configuration,
controlled backend restart, unchanged database/Cloudflare/update service PIDs and
loopback-only bindings. Independent live/ready checks returned **200** with exact
expected bodies; update readiness returned **204**. The service is automatic and
runs the expected new binary; 7443 and 15432 remain bound only to `127.0.0.1`.
Anonymous GETs to both new user-list/detail routes return **302** to login. No
customer password/account/reset/key operation was performed to test the live
deployment, and no desktop bundle/settings or public route was changed.

Real-owner visual/browser acceptance remains a user check. Local tests and this
private installation are not evidence of hosted CI success or customer-release
readiness. No commercial-execution, billing or off-PC backup blocker was removed.

---

## October 9 pending-PR integration

The combined branch includes the pending Control Room, compact workspace and
slot-3 startup, historical provisioning helpers and dependency updates. Full
Windows/backend checks and the same-run contract/release gate remain required;
no historical operational-only path shortcut is enabled. PyTorch 2.14.0+cpu is
paired with TorchVision 0.29.0+cpu for tests. The annotation CUDA input and lock
remain on their previously verified 2.7.1+cu128 / 0.22.1+cu128 pair.

Local verification used an isolated worktree and CPU runtime: 64/64 CTests,
Control Room browser acceptance, 35 staging and 22 tunnel fixture checks, seven
scope-classifier tests and actionlint passed. The complete Python runner reported
1,705 cases including pytest 9 subtests: three optional skips and two failures
caused by a missing local pinned-CMake path. After restoring that tool path, both
entire affected files passed (16 cases); no remaining test failures were found.
Counts include subtests and are not directly comparable to earlier pytest totals.
Hosted verification is separately recorded on the integration PR. No services,
databases, physical Titan firmware/slots or installed owner bundles were changed
by these local checks.

The first combined hosted run passed backend and Python verification but exposed
an existing zero-time descendant-exit assertion in `cv_host`. Windows job
termination initiates termination of each member; the parent process signal does
not guarantee that every descendant has already signaled. The test now verifies
that the child is initially alive and waits at most 2.5 seconds for its process
handle, well below its 30-second natural lifetime. It still fails a leaked child
and retains the independent prompt-stop assertion. Production cleanup behavior
is unchanged. See Microsoft's [process termination contract](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-terminateprocess).

The corrected `cv_host` suite passed five consecutive local executions (73.50
seconds total); hosted verification must still pass for the updated commit.

The second hosted run passed `cv_host` but exposed a separate `cv_window` test
assumption: the IPC forwarding assertion also demanded a fresh 75 ms controller
lease while encoding and displaying 1080p fixtures on a shared runner. That
assertion now verifies the returned sequence, press generation and original
press/sample timestamps. The adjacent freshness tests still require current
input and reject stale input, release, disconnect, earlier frames and mismatched
press identities. Production leases and output gating are unchanged; successful
IPC delivery alone does not authorize controller output.

The corrected `cv_window` suite passed five consecutive local executions (74.85
seconds total), including the unchanged fresh/stale input gate checks.

The final application/test tree then passed the entire hosted Windows job,
including CTests, native sign-in, update/restart and packaging. Backend setup was
blocked twice before tests by Docker Hub's unauthenticated image pull limit.
CI now fetches the same PostgreSQL 17.11 image from Docker's
[official ECR Public mirror](https://aws.amazon.com/blogs/containers/docker-official-images-now-available-on-amazon-elastic-container-registry-public/).
The existing index pin remains
`sha256:639ab7ceb90e13123085b741fb31ef493fba25463002f6da665352e7b534b652`;
local HTTPS reads verified the mirror's index bytes and referenced linux/amd64
manifest against their SHA-256 digests before changing the workflow. No database
version, schema, credentials, test gate or deployment behavior changes. The
workflow still performs full verification after this infrastructure adjustment.
