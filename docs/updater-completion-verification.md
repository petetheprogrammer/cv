# Private authentication / publisher signing follow-up — October 5, 2026

Baseline was clean `feat/customer-update-integration` at
`cb029fb63d80d16395b468f9ca2ccc77d255baa9`. Its hosted verification
[37389216595](https://github.com/petetheprogrammer/cv/actions/runs/37389216595)
was checked and completed successfully; earlier superseded runs are not the
current status. This follow-up stays on [PR14](https://github.com/petetheprogrammer/cv/pull/14),
stacked on the controller-protection branch. No main merge or promotion occurs.

Before changes, CTest passed **59/59**, Python passed **737/740** with three
pre-existing optional Green Meter image skips, and backend passed **81/81** with
an isolated three-row backup/restore. Baseline evidence: `build/updater-completion-baseline.xml`,
`artifacts/updater-completion-baseline-python`, `artifacts/updater-completion-baseline-backend`.

## Local results

Commands run from the repo root with `.tools/bootstrap/Scripts`, Qt 6.10.3 and
MinGW 13.1 in PATH. PowerShell scripts use `powershell -NoProfile -ExecutionPolicy
Bypass -File`; this is process-scoped, not a machine execution-policy change.
Every build was limited to two jobs. None of these results represents a physical
capture/GPU/Titan/controller test or clean-machine customer installer acceptance.

| Check | Exact command / evidence | Result |
| --- | --- | --- |
| Build | `cmake --build build --parallel 2` | Pass, normal non-owner/internal-tools-disabled build |
| CTest | `ctest --test-dir build --output-on-failure --parallel 2 --output-junit updater-completion-reviewed.xml` | 60 passed, 0 failed, 0 skipped; 102.83 seconds after the final environment adjustment |
| Auth unit checks | `build/update_access_tests.exe` | 43 checks passed; scoped token parsing, invalid helper, no automatic browser login, cancellation, stable/private separation |
| Python | `.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/updater-completion-final-python` | 754 total: 751 passed, 0 failures/errors, 3 unchanged optional-image skips |
| Packaging/signing guard | `.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/windows_signing_tests.py tests/unit/update_packaging_tests.py -q -p no:cacheprovider --junitxml=artifacts/updater-signing-focused-final.xml` | 32 passed |
| Actual CMake gates | `tools/Test-UpdateAccessBuild.ps1 -OutputDirectory artifacts/updater-access-build-rerun` | 3 passed: stable rejects private auth, incomplete auth rejected, valid staging copies hash-pinned helper/public receipt |
| Backend/PostgreSQL | `server/scripts/Test-Backend.ps1 -Results artifacts/updater-completion-final-backend -MaxBuildJobs 2` | 81 passed, 0 failed/skipped; migrations and three-row isolated backup/restore passed; disposable cluster stopped |
| Cross-language contract | `build/licensing_tests.exe --contract artifacts/updater-completion-final-backend/lease-contract.json` | 3 passed against actual ASP.NET-issued lease |
| Migration drift | In `server`: `dotnet tool restore`; `dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build` | No model changes since migration |
| Local updater lifecycle | `tools/test-updater.ps1 -OutputDirectory artifacts/updater-completion-final-fixture` | Corruption rejection, cancellation, busy guard, verified write lock, real 1.0.0 to 1.0.1 replacement/restart and sentinel preservation passed; disposable signer deleted |
| Private HTTPS fixture | `tools/test-private-update.ps1 -FixtureDirectory artifacts/update-integration-fixture-final -OutputDirectory artifacts/private-update-https-01 -AccessTeam <configured-public-team> -AccessAudience <configured-public-audience>` | Owner completed real browser authentication; signed manifest and 23 MB package downloaded/verified over HTTPS, fixture applied/restarted as 1.0.1, settings/model sentinels unchanged |
| Bundle | `cmake --install build --prefix artifacts/updater-completion-candidate/Apollo`; `windeployqt` with the options in `tools/build.ps1`; `Apollo.exe --smoke-test artifacts/updater-completion-candidate/smoke` | Isolated customer-boundary smoke and controller/internal-tool distribution guards passed; working `dist/Apollo` untouched |

Initial new signing tests failed because their PowerShell child lacked the
process-scoped script execution option, not because signing assertions passed.
The harness was corrected and all 32 focused cases passed without weakening
assertions. The first CMake-boundary harness stopped on expected native stderr
under Windows PowerShell; it now captures that result and requires both the
specific rejection message and nonzero exit code. All three cases passed.

The first browser helper session removed its `.cloudflared` credentials, but
browser-created cache files kept part of its protected temporary profile alive.
The child environment now preserves browser cache/TEMP locations separately from
its isolated token USERPROFILE. The same private HTTPS command rerun with
`-OutputDirectory artifacts/private-update-https-02` passed full authentication,
verification, replacement/restart and sentinel preservation again. No temporary
`.cloudflared` credential cache remained after completion. Crash-time cleanup still cannot be guaranteed;
protected temporary credential/profile directories must never be uploaded as
support evidence. Token output/stderr and browser-transfer URLs are not logged.

## Remaining release gates

- Microsoft Artifact Signing account, billing/identity approval and Public Trust
  profile are owner actions. The integration is implemented and offline-tested;
  no real Azure signing invocation or signed customer candidate is claimed.
- No clean Windows VM/test user was available. Actual Setup install, cancellation,
  update, repair/uninstall, shortcuts and clean-runtime acceptance remain not run.
  Follow [the acceptance matrix](windows-release-signing.md#required-clean-environment-acceptance).
- The running private origin still serves the **harmless fixture**, not an Apollo
  customer installer. Production/staging release authorities, reviewed real Apollo
  feed artifacts, full Python/CUDA redistribution, paid native engine and
  production identity/billing remain blocked; readiness flags remain false.
- No customer update rollout, production release, new public route, working
  desktop replacement or service restart was performed. Cloudflared PID 16668 and
  the update service PID 9112 stayed running; local readiness returned 200 and
  204 respectively. Existing backend/database configuration was not modified.
- Real authenticated fixture evidence is local only, not a credential-bearing CI
  test. CI runs offline auth/build guards, all existing suites, isolated updater
  replacement and the actual backend lease contract without signing credentials.

New commit CI status must be checked separately; baseline hosted success is not
evidence that these new changes passed GitHub verification.
