# Local verification on PROX

## Development checks and release verification (no GitHub Actions job)

November 7 refinement: local runs default to `-Performance Fast`.
Compilation (including embedded Python modules), backend builds/tests,
independent Python files and CTest can each use **up to 16 workers**. On PROX's 24-core CPU, all active
stages share 20 CPU reservations, with no more than three stages at once.
These are scheduler/process-pool budgets, not Windows CPU affinity limits.
Actual allocations can be smaller when other stages or applications need RAM.
Hosted Actions settings and default standalone build/test arguments are unchanged.

CTest keeps the real native desktop/focus tests serialized. Four fixtures
(`cv_window`, `network_timing`, `dataset_studio`, `training_panel`) already used
offscreen Qt and their own temporary settings/workers; they no longer wait on
the native desktop lock. Their offscreen environment is explicit in the CTest
schedule. Native display preparation and native migration/smoke coverage remain.

The tools stage now says **Prepare cached tools and Qt**, not that everything
is installed every time. Python environments were already kept at stable,
dependency-keyed paths; their full-content checks now hash up to eight files in
parallel (within the stage's allocation). Every file is still checked, including
on warm hits. Pin/interpreter changes require a new environment; corrupt or
incomplete environments fail. Verification-code performance changes no longer
invalidate unchanged installation inputs. Explicit compatibility with the
reviewed `6f00f6e` cache format reuses those existing paths after checking every
installation pin, Python identity and file; venvs are never moved or copied.

After that verification, bootstrap skips the redundant pip/index call and
prepares the updater once. Bundle assembly checks that all locked runtime
wheels and CPython bytes exist and match before deciding whether pip is needed.
The warm path works without a package-index request. Missing/changed inputs go
through the ordinary pinned preparation and final hash checks. Embedded-module
object compilation now uses the same verified compiler cache, with stable
relative compiler input names. Cython generation, linking, distribution checks,
runtime imports and all tests still run fresh; no old executable or test pass
is substituted. Bundle logs separate runtime preparation from module compilation.

Cache policy/source pins can legitimately invalidate Qt/archive/compiler cache
namespaces once after preparation-script changes. These are dependency or object
caches, not an installed application reused as release evidence. The first run
with a new cache namespace is not a representative warm-cache benchmark.
For PROX's November 7 refinement, the already verified Qt/runtime archive
inventories and strict compiler-object cache were moved into their new namespaces
after reviewing the preparation-only changes and unchanged dependency inputs.
No venv was relocated or dependency reinstalled. Local migration evidence is in
`artifacts/concurrency/reviewed-cache-migration.json`. The fresh full run still
verifies those contents and executes every check.

The reviewed stage graph overlaps C++ compilation with Python/operational checks,
then headless bundle assembly with the backend suite. Tests that share desktop
windows, backend build outputs, fixture resources or the same CMake build tree
still take turns. Backend tests require the compiled native sign-in fixture;
they cannot begin before it exists. New or duplicate workflow stages stop plan
creation until their dependencies/resource use are reviewed. Every original
release stage and the final evidence/source/artifact checks remain required.

Windows physical-memory readings govern new work: keep 4 GiB available, reserve
estimated memory for each active stage, and reduce worker counts to fit. A sudden
memory increase by another app pauses new admissions; it does not kill or resize
an already-running compiler. Estimates are not hard memory limits. Persistent
insufficient memory stops the run after ten idle minutes, retaining failed
evidence. Close memory-heavy applications before a large build for more workers.
The progress page and receipt show concurrent stages, assigned workers, available
RAM, CPU reservations and individual logs. Stage environment exports and summary
files are separate. On failure, active compilation is cancelled; already-running
test wrappers finish their PostgreSQL/update-process cleanup before the run lock
is released. Their completion cannot turn the failed run into a pass. Dependent
work, cache saves and release approval are not started.

Use `-Performance Serial` to retain the previous stage order, eight-compiler /
eight-Python / two-backend / two-CTest maxima for a comparison. Fast is an implementation
change, not a claim of a measured release-time reduction. Measure complete runs
on equivalent warm caches before quoting a speedup; focused fixtures prove
overlap, exclusion, cancellation and admission, not full-release throughput.

The original November 6 full run `261107043156-bc1b51` passed 22/22 stages for
`6f00f6e`: 2,121 Python tests (five optional skips), 96 CTests and 304 backend
tests. Its wall time was 12m23s. A concurrent Defender/integrity investigation
means it is not a clean performance comparison.

November 7 focused validation: 82 tests / 34 subtests covered scheduling,
worker argument propagation, cache integrity/reuse, real cache hits and build
boundaries. The first focused invocation lacked the Qt compiler in this worktree;
after attaching the already installed kit, the four compiler tests passed.
The subsequent worker-forwarding checks passed (22 tests / four subtests).
The already built 96 CTests passed at 16 workers in 68.86s, before removing the
unnecessary offscreen lock. The four real offscreen fixtures then passed
concurrently in 20.99s, versus roughly 51s combined. A real object compile/link/run
check reused its cached object across two distinct build directories.
Controlled warm test-environment inventory checks took 5.32s with one hash worker
and 3.34s with eight, with identical full inventories. Earlier colder checks took
132s across all three environments; do not attribute that entire difference to
parallelism, since Windows file/antivirus caches were warm afterward.
These component checks are not a fresh full release pass or publication approval.

Earlier focused local validation on November 6: 46 tests and 10 subtests passed in
23.46 seconds, covering real Windows subprocess overlap/export isolation,
compiler worker argument binding, cancellation, service-wrapper cleanup, memory
pressure/recovery, resource exclusion, all plan scopes, existing runner boundaries
and protected-module inventory. The full release benchmark remains separate;
these results do not authorize or claim a published customer release.

November 6 correction: the final backend/native model-assignment check now runs
from the packaged contract-runner directory, beside the Qt/compiler runtime it
requires. The contract package includes both licensing and model-delivery test
executables and deploys each executable's dependencies. Missing executables stop
packaging before outputs are created, and all three server contract files must
exist before a tester launches. A real Qt fixture exercises the complete package
and launch commands from an unrelated directory with no Qt/compiler PATH entries.
Run `261106142623-51691c` remains failed: its Python, CTest, backend, installer and
licensing checks passed, but the unpackaged model tester exited before main with
Windows `0xC0000135` (missing runtime DLL). Its status was not relabeled and no
release was published. A fresh release run is required after this launcher fix.

November 2 correction: atomic status and HTML report replacement retries a brief
Windows reader/antivirus sharing denial for up to two seconds. Readers continue
to see the previous complete report. Persistent denials and other I/O failures
still stop verification; no check is skipped or marked passed. A real Windows
handle-sharing fixture and transient/permanent-denial cases cover recovery.
Run `261102172317-5e6d8e` was interrupted by this reporting error during Python
checks and remains failed; its incomplete suite is not release evidence.

October 19 correction: trim trailing workflow-command whitespace before adding
CTest/Python selection arguments. YAML block commands may end in a newline;
previously a CTest filter became a separate PowerShell command, running the
unfiltered suite and then failing the launcher. Real PowerShell binding fixtures
cover this case and literal quoting. Original failed-run receipts remain intact.
For MLB run `261019071056-99032b`, compilation and all 93 CTests passed, but the
launcher failed afterward; that run is still recorded as failed, not relabeled.

The default now runs development checks without customer bundling, compression,
installer acceptance, or the operational release fixtures. Choose an explicit
scope and affected tests for the fastest iteration; the selection is recorded in
the progress page and receipt. Examples:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\tools\Start-LocalVerification.ps1
# Selected Python files (repeatable array when invoking from PowerShell):
.\tools\Start-LocalVerification.ps1 -Scope Python -PythonTest local_verification_tests.py,python_test_runner_tests.py
# Build desktop and test a related group, including shared licensing checks:
.\tools\Start-LocalVerification.ps1 -Scope Desktop -CTestRegex 'swing|licensing|cv_host'
# Complete backend, migrations and native licensing/sign-in contracts:
.\tools\Start-LocalVerification.ps1 -Scope Backend
# Complete release verification and exact tested archives:
.\tools\Start-LocalVerification.ps1 -Mode Release -CustomerModels C:\path\to\reviewed-encrypted-models
```

Development `All` runs Python, desktop and backend/contract checks. Python-only
checks still provision Qt/compiler tools because some Python fixtures test real
build boundaries, but do not build Apollo. Backend checks build the native
fixtures required for real sign-in and contract acceptance. Test names/patterns
are explicit selections, not automatic claims that other features are unaffected.
Unknown workflow stages require a mapping review before focused runs can start.
New/shared build, licensing and packaging changes need the related integration
checks or release mode before publication. Release mode rejects filters, retains
the existing full coverage, and produces fresh tested artifacts only once per
candidate. Use the retained artifacts and their hashes for publication; do not
recompile an already verified candidate. Development mode cannot stage customer
models and is explicitly marked `releaseVerified: false` with no release archive.

Commit the intended changes first. The runner checks the selected Windows user,
refuses elevation, and creates a new detached worktree of that exact commit under
`C:\ApolloCI\runner\_local`. This short path accommodates Windows toolchains.
The latest status and progress page live in
`%LOCALAPPDATA%\ApolloProject\LocalVerification`. It never cleans a developer
checkout or installs over the customer app. Only one local run may execute at a
time. Keep the Windows session signed in and unlocked; native test windows may
appear. The real display check is retained and never changes local resolution.

Release mode reads the Windows test commands from `verify.yml`, including the
complete Python/CTest suites, operational-script fixtures, real isolated updater
tests, native Qt/CNG sign-in, allowlisted customer packaging and smoke tests.
It replaces the focused backend pass with the **entire backend test suite** on a
fresh loopback PostgreSQL cluster, including backup/restore and maintenance
rehearsal. It also checks the EF migration model, setup-tool build, real ASP.NET
lease/menu contracts in the C++ client and exact backend packaging. Required
native/backend fixtures must not skip. Failures stop the run and retain logs.

The suite runs entirely on **Windows**. Linux is not needed for the current
Windows customer app and host. This is the same backend test suite on Windows,
not proof of Linux behavior; Linux deployment compatibility needs a separate
Linux run if that platform becomes a target. Physical consoles and GPU gameplay
remain separate acceptance checks.

Pinned tools, CPU test environments, verified dependency copies, NuGet/pip caches
and ccache remain local. Installed virtual environments now live at stable keyed
paths under `C:\ApolloCI\cache\environments`, keyed by Python executable/DLL
identity, dependency pins and their preparation scripts. First use installs them;
later runs verify every cached file's SHA-256 and attach only those environments
to fresh worktrees. They are never relocated (console entry points embed paths).
Inventory checks inspect each entry once instead of repeatedly traversing its
ancestors; nested junctions/reparse points still fail before their contents are read.
Changed pins create a new environment. Interrupted installation or checksum
mismatch stops the run for inspection, never falls back to unchecked tools.
Keep these caches local; they are not a hostile-code sandbox or release evidence.
Standalone runs suppress bytecode writes and do not share test settings/results.
The existing GitHub runner still uses its own preparation and cleanup rules.

Compilation uses up to 16 jobs within the Fast profile's shared budget. Independent Python test files run in
separate processes, at most eight at once (approved October 17), each with its own temporary directory,
YOLO settings, JUnit and log. Missing/malformed evidence, no tests, timeouts and
failures remain failures. Existing results directories cannot be reused.
The temporary directories use short Windows temp paths (recorded per file), so
legacy PowerShell deployment fixtures do not exceed Windows path limits. Nested
scheduling and loopback-dashboard fixtures run outside the parallel pool.
CTests
retain their two-test limit and desktop resource locks. Backend tests overlap
headless bundle assembly, while interactive desktop suites remain exclusive.
The standalone local plan requests up to eight Python
workers in both Development and Release modes; resource admission records the
actual allocation. Direct runner invocations still
default to one unless `--jobs` is supplied, and hosted workflow settings are unchanged.
Each run starts with fresh source/build/test outputs; previous
test outcomes and application binaries are never reused as a passing result.
At least 35 GiB free space is required. Completed run directories are retained
for review; no automatic destructive cleanup is performed.

An automatically refreshed **Apollo local tests** page opens on launch. The
**Local tests** section in the updated Control Room also reads this PC's status
independently of GitHub availability. Both show stages, current output, exact
source and the directory containing logs and tested files. Closing the browser
does not stop tests. No chat session, Actions job, GitHub credential or artifact
upload is required. Initial dependency downloads still require internet access.

`status.json` records the source commit/tree, test totals, archive sizes and
SHA-256 values. This is local evidence, **not a signed release authorization**.
Existing host agents still require their reviewed GitHub approval/artifact path.
The local entry point does not merge, publish, deploy, issue licenses, alter
branch protection, disable existing workflows or bypass those checks. Migrating
the delivery trust/transfer path is separate from moving all test execution here.
Do not label a local pass as a GitHub verification pass.

Use `-Plan` to inspect stages without building. `-NoBrowser` keeps the progress
page on disk without opening it. `-Source <checkout>` tests another clean,
committed feature checkout. The existing Actions workflow remains available for
explicitly requested cloud verification while the delivery migration is pending.

For the MLB customer installer, pass `-CustomerModels <encrypted-input-folder>`.
The folder must contain the exact two files pinned in
`distribution/customer-models.json`. The runner copies only those verified bytes
to an immutable input snapshot outside its source checkout and records their
hashes/sizes in `status.json`. After assembling the clean customer bundle it
stages the model and tests fresh Xbox model/calibration defaults before creating
the tested archive. No model key, vault, account token or production connection
is needed. Without this option the general code suite still runs, but its
model-free archive is not a ready-to-use MLB customer installer.

`tools/Install-LocalVerification.ps1` creates **Apollo Local Tests** (development)
and **Apollo Release Verification** shortcuts, pointing to the selected source
checkout. The release shortcut omits model inputs; supply `-CustomerModels` from
PowerShell when preparing the customer MLB installer. Its minimized console remains
available for startup errors. Run `tools/Install-ControlRoom.ps1` to install the
updated dashboard with the Local tests section; existing installed dashboard
versions are retained. The dashboard and progress page distinguish development
coverage from release verification. Give the user the page after starting a long
run rather than keeping a chat session open to poll. Neither shortcut publishes.

### October 17 optimization acceptance

Source `d393c0f` passed the complete Python scope in local run
`C:\ApolloCI\runner\_local\261017174633-9e070d`: 2,031 passed, five optional
skips, no failures. Python execution took 66 seconds (the earlier sequential
run took 108 seconds). This first run prepared new installed environments;
that installation/verification stage took 194 seconds. A separate warm check
verified and reused both environments in 6.41 seconds, with installation
explicitly forbidden by the acceptance probe. Its receipt is
`warm-environment-check.json` beside `status.json`. These are measurements on
PROX, not a guarantee for every machine or a full warm release benchmark.

The preceding acceptance run failed on Windows path length and an overlapping
loopback fixture. The final run uses short independent temp directories and
serializes nested scheduler/dashboard fixtures. Targeted mode-selection,
cache corruption/invalidation/interruption, nested junction rejection,
concurrency/failure reporting and PowerShell syntax checks passed. Desktop
development/release shortcuts and the updated Control Room shortcut were
installed. No customer app, production service, GitHub run or publication was
changed; full native/backend release verification remains for a release candidate.

## Existing GitHub-coordinated runner

The Windows job can use PROX's CPU while GitHub continues to record logs, required
checks and exact tested artifacts. The Linux backend/database job and final
desktop/backend compatibility job still use GitHub-hosted runners. No production
hosting service moves to PROX.

## Selection and availability

The repository variable `APOLLO_WINDOWS_RUNNER=prox` selects the custom
`apollo-prox-windows` runner. An unset variable or `github` keeps `windows-2022`.
The **Apollo verification** manual-run menu also offers `default`, `github` and
`prox`. A manual `github` override is useful when PROX is unavailable. Changing
the default does not migrate an already queued job: cancel and rerun with the
desired selection. There is no automatic offline fallback; an offline local
runner leaves its job queued.

Only the private `petetheprogrammer/cv` repository, owner-triggered main pushes,
owner-created same-repository PRs, and owner manual runs select PROX. Other
events, fork PRs and other triggering users stay hosted. The local pre-check
rechecks these conditions before checkout, requires the actual Windows SID
selected during setup and confines checkout to `C:\ApolloCI\runner\_work\cv\cv`.
The custom runner has no generic/default labels. These are operational guards,
not a security sandbox against a trusted repository writer changing workflows.

The owner selected running everything in the current Windows session: no account
switch is needed. Test windows may appear and temporarily take focus. Keep this
session signed in and unlocked during native UI tests; locking it can fail tests.
Use hosted verification when you need an uninterrupted desktop. This runner has
the development user's normal file access; a separate checkout is not account
isolation. It refuses an elevated token or Session 0. No auto-login, saved Windows
password, administrator runner or weakened UI assertion is installed.

## One-time setup

`tools/ci-runner/assets.json` pins official runner and PowerShell ZIPs and their
GitHub release SHA-256 digests. Stage these ZIPs, the three PowerShell scripts,
in a local setup folder. Verify both ZIP hashes. An existing signed Python
3.12.10 x64 installation provides the base for a separate CI virtual environment.

Run `Install-ProxRunner.ps1` as administrator with the exact `-BundleDirectory`
and the development user's `-OwnerSid` and `-PythonExecutable`. It creates
restricted `C:\ApolloCI` directories and an **Apollo CI** desktop shortcut for
that existing account. Within that directory, bootstrap scripts remain
administrator-owned while runtime/work/cache directories are writable by the
selected user. It installs no service or scheduled task and does not change
GitHub routing, accounts or machine login policies during a fresh installation.

An existing target is refused unless `-MigrateUnusedAccountSid` identifies the
previous setup's exact ApolloCI account. This narrowly scoped migration requires
that account never acquired a Windows profile and the runner is unregistered and
stopped, rejects directory links, reassigns the directory ACLs, and disables the
unused account. It does not delete an account/profile, reinstall the runner,
change a password, or change Windows' blank-password network restriction.

Prepare a one-hour registration token through the repository runner API using
the development account's existing GitHub credentials. Store only the temporary
token and expiry as a machine-DPAPI-encrypted `registration.dpapi` in the
restricted `C:\ApolloCI\registration` folder. Never pass the owner PAT, Windows
password or registration token through chat, arguments, Git or Actions artifacts.
Delete this single ticket after registration is confirmed; expired tickets must
be replaced, not reused.

Open **Apollo CI** from your normal desktop. On first start it
creates a separate Python environment without changing the existing installation, configures the
runner with the token in its masked environment input, and starts listening.
Future starts reuse registration; Ctrl+C stops listening. Keep runner automatic
updates enabled. Verify its online identity through GitHub before enabling the
repository variable. Push/CI still require the owner's authorization.
The shortcut keeps startup errors visible and allows PowerShell scripts only for
its process and children; no machine-wide execution-policy change is required.

The first fully passing local Actions run is required before
calling the runner accepted. Setup and targeted local tests do not prove that.

## Build and cache behavior

PROX uses up to eight compilation jobs for C++ and protected Python modules.
Hosted and default local script invocations retain two; independent CTests remain
limited to two with the existing native-desktop resource lock. Ordinary checkout
cleaning removes prior binaries and test outputs before each run. The pre-check
rejects workspace links, except the two known runtime junctions which are safely
unlinked without following them before checkout.

The staging-service safety fixture also creates a deliberately redirected
release to verify that service setup rejects it. The fixture must remove that
exact junction in `finally`, on success and assertion failure, while retaining
its inert target and JSON evidence. It is not an allowed persistent checkout
link. Run 38341875645 stopped because the preceding successful Windows test had
left this fixture behind. Its inspected target was another inert directory under
the same CI checkout; only the junction was unlinked and target hashes remained
unchanged. A complete non-following scan then found no checkout links.

Local regression validation passed 25 tests and 28 subtests, including actual
Windows junction creation/cleanup and a forced assertion failure. The installed
bootstrap, its identity checks and its link allowlist were not changed. Its
retained Actions event file was already removed, so complete installed-preflight
acceptance remains with the next real workflow run.

Local Qt, browser and customer-runtime caches are copies outside checkout,
keyed by dependency pins and checked against their file hashes. Compiler results
use ccache with content validation and a separate 4 GB local limit; no linked
application, test result, lease, settings file or release artifact is reused by
these caches. Interrupted copies are not published as valid caches. Caches with
checksum mismatches fail closed and need inspection while the runner is stopped.
Existing GitHub caches remain available on hosted runs.

Python uses its dedicated virtual environment because `actions/setup-python` may
require admin rights for first installation on Windows; the local job does not elevate.
PowerShell 7, Git and Python are on the runner's explicit PATH, with local dotnet
and tool directories. Local native display preparation only verifies an existing
1920x1080 interactive display, never changes it or uses offscreen substitution.

Required job names, all test stages, source-reuse eligibility, artifact checks,
license contracts, release signatures and owner deployment approvals remain
unchanged. Hardware speed does not remove upload time or independent hosted-job
time. Compare the first warm run against the hosted baseline before claiming a
specific speedup. A CI pass is not an automatic customer update.

## Validation and rollout status

The runner change is included with the Beta 0.4.2/sign-in-page pull request so
its verification can exercise local Windows execution before merge. After PROX
is online, selecting `APOLLO_WINDOWS_RUNNER=prox` applies to new runs whose
workflow includes this change; it does not move an existing hosted run. The
updated PR supersedes its previous run through the existing concurrency policy.
Main uses the selection after that verified PR is merged. The initial local run
may still need to populate dependency and compiler caches. Keep the installed
customer Apollo separate from the CI checkout for the later updater test.

Runner routing, external-PR refusal, cache invalidation/corruption/link rejection,
eight-job argument forwarding and Windows-identity guards have targeted local
tests. PowerShell syntax and the real read-only display probe are also checked.
Installation, runner startup, a full local Actions run, and changing the
repository default are separate acceptance steps; consult the setup receipt and
Actions run rather than treating this document as a live status report.
