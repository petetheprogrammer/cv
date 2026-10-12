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
rechecks these conditions before checkout, requires the standard `ApolloCI`
Windows account and confines checkout to `C:\ApolloCI\runner\_work\cv\cv`.
The custom runner has no generic/default labels. These are operational guards,
not a security sandbox against a trusted repository writer changing workflows.

The account must remain signed in and unlocked for native UI tests. A service in
session 0 cannot replace this interactive session. Switching to the owner's
desktop or locking the screen can fail those tests. Use hosted verification when
you need the normal desktop throughout a run. No auto-login, saved Windows
password, administrator runner or weakened UI assertion is installed.

## One-time setup

`tools/ci-runner/assets.json` pins official runner and PowerShell ZIPs and their
GitHub release SHA-256 digests. Stage these ZIPs, the three PowerShell scripts,
and Python's official `python-3.12.10-amd64.exe` in a local setup folder. Verify
both ZIP hashes and the Python Software Foundation Authenticode signature.

Run `Install-ProxRunner.ps1` as administrator with the exact `-BundleDirectory`
and the development user's `-OwnerSid`. It refuses an existing account or target.
At the owner's explicit request this creates a passwordless standard `ApolloCI`
user, restricted `C:\ApolloCI` directories and an **Apollo CI**
desktop shortcut. The runner can modify only its runtime/work/cache directories;
bootstrap scripts are administrator-owned. It installs no service or scheduled
task and does not change GitHub routing. Windows' `LimitBlankPasswordUse=1`
restriction must already be enabled and is preserved: this account is for local
console sign-in. No auto-login or remote account access is enabled.

Prepare a one-hour registration token through the repository runner API using
the development account's existing GitHub credentials. Store only the temporary
token and expiry as a machine-DPAPI-encrypted `registration.dpapi` in the
restricted `C:\ApolloCI\registration` folder. Never pass the owner PAT, Windows
password or registration token through chat, arguments, Git or Actions artifacts.
Delete this single ticket after registration is confirmed; expired tickets must
be replaced, not reused.

Switch Windows user to **ApolloCI** and open the shortcut. On first start it
installs pinned Python into this account's isolated directory, configures the
runner with the token in its masked environment input, and starts listening.
Future starts reuse registration; Ctrl+C stops listening. Keep runner automatic
updates enabled. Verify its online identity through GitHub before enabling the
repository variable. Push/CI still require the owner's authorization.

Windows requires this sign-in; setup does not save the account password or bypass
the lock screen. The first fully passing local Actions run is required before
calling the runner accepted. Setup and targeted local tests do not prove that.

## Build and cache behavior

PROX uses up to eight compilation jobs for C++ and protected Python modules.
Hosted and default local script invocations retain two; independent CTests remain
limited to two with the existing native-desktop resource lock. Ordinary checkout
cleaning removes prior binaries and test outputs before each run. The pre-check
rejects workspace links, except the two known runtime junctions which are safely
unlinked without following them before checkout.

Local Qt, browser and customer-runtime caches are copies outside checkout,
keyed by dependency pins and checked against their file hashes. Compiler results
use ccache with content validation and a separate 4 GB local limit; no linked
application, test result, lease, settings file or release artifact is reused by
these caches. Interrupted copies are not published as valid caches. Caches with
checksum mismatches fail closed and need inspection while the runner is stopped.
Existing GitHub caches remain available on hosted runs.

Python is preinstalled per user because `actions/setup-python` may require admin
rights for first installation on Windows; the local job does not elevate.
PowerShell 7, Git and Python are on the runner's explicit PATH, with local dotnet
and tool directories. Local native display preparation only verifies an existing
1920x1080 interactive display, never changes it or uses offscreen substitution.

Required job names, all test stages, source-reuse eligibility, artifact checks,
license contracts, release signatures and owner deployment approvals remain
unchanged. Hardware speed does not remove upload time or independent hosted-job
time. Compare the first warm run against the hosted baseline before claiming a
specific speedup. A CI pass is not an automatic customer update.

## Validation and rollout status

Runner routing, external-PR refusal, cache invalidation/corruption/link rejection,
eight-job argument forwarding and standard-user guards have targeted local
tests. PowerShell syntax and the real read-only display probe are also checked.
Installation, actual account startup, a full local Actions run, and changing the
repository default are separate acceptance steps; consult the setup receipt and
Actions run rather than treating this document as a live status report.
