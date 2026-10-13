# PROX Windows verification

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
