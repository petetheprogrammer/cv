# Update integration verification — October 5, 2026

The later [authentication/signing follow-up](updater-completion-verification.md)
records current results, including the successful baseline CI run and real private
HTTPS fixture authentication. Historical pending statements below describe the
earlier implementation stages, not the latest status.

Baseline: clean `feat/controller-source-protection` at
`923e8f6774bd675fb468f609a0d384c5de7e806a`. Before integration: 58/58 CTest suites,
719/722 Python cases passed (three absent optional Green Meter image fixtures),
no failures. Updater code from `7c51a7f157b9d8c374116a2a153169461691468c` was
integrated on `feat/customer-update-integration`; no compact-workspace/automatic
Titan slot-selection code from its parent branch was imported.

All commands below run from the repository root, except the explicit `server`
directory for EF. Use the project-local CMake/Qt/MinGW directories in PATH and
`powershell -NoProfile -ExecutionPolicy Bypass -File` for PowerShell scripts.

| Check | Exact command / evidence | Local result |
| --- | --- | --- |
| Build | `cmake --preset windows-local`; `cmake --build --preset windows-local --parallel 2` | Passed, normal customer boundary, no development/internal tools |
| CTest | `ctest --test-dir build --output-on-failure --parallel 2 --output-junit update-integration-final-ctest.xml` | 59 passed, 0 failed, 0 skipped; 116.38 seconds |
| Update verifier | `build/update_tests.exe` | 44 checks passed, including channel isolation |
| Python | `.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/update-integration-python-final` | 728 passed, 0 failed/errors, 3 pre-existing optional-image skips (731 total) |
| Backend / migrations / backup | `server/scripts/Test-Backend.ps1 -Results artifacts/update-integration-backend-final -MaxBuildJobs 2` | 81 passed, 0 failed/skipped; migration tests plus isolated 3-row backup/restore passed; disposable cluster stopped |
| Contract | `build/licensing_tests.exe --contract artifacts/update-integration-backend-final/lease-contract.json` | 3 passed using actual ASP.NET-issued lease |
| Locked restore | From `server`: `dotnet restore Apollo.Server.Tests --locked-mode -maxcpucount:2` | Passed |
| Migration drift | From `server`: `dotnet tool restore`; `dotnet ef migrations has-pending-model-changes --project Apollo.Server --configuration Release --no-build` | No changes since last migration |
| Origin security | `dotnet test server/Apollo.Server.Tests -c Release --no-restore -maxcpucount:2 --filter FullyQualifiedName~UpdateHostTests --logger trx --results-directory artifacts/update-host-final` | 16 passed; allowlist, reparse rejection, Windows file lock, concurrent reads, non-loopback/mutation rejection |
| Real loopback HTTP | `server/scripts/Test-UpdateHostLaunch.ps1 -OutputDirectory artifacts/update-host-launch-fixed` | Exact bytes, restricted paths, only loopback binding, two process launches passed |
| Real external updater | `tools/test-updater.ps1 -OutputDirectory artifacts/update-integration-fixture-final` | Corrupt package rejected, cancel, guard, verified lock, actual 1.0.0 → 1.0.1 apply/restart, user-data sentinels unchanged; test signer deleted |
| Installer guard | `.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/update_packaging_tests.py -q -p no:cacheprovider --junitxml=artifacts/update-packaging.xml` | 9 passed; explicit unsigned-private gate and unsafe ZIP rejection |
| Customer candidate | `cmake --install build --prefix artifacts/update-candidate/Apollo`; `windeployqt` with the same options as `tools/build.ps1`; `Apollo.exe --smoke-test artifacts/update-candidate/smoke` | Passed; internal tools absent, disconnected/idle; distribution guards passed |
| Private Apollo installer | `tools/package-verified.ps1 -Commit 56c3b950658bd60577120291c36042286a023f99 -BundleRoot artifacts/update-candidate/Apollo`; `tools/package-updater.ps1 -VerifiedArchive artifacts/release/Apollo-56c3b950658bd60577120291c36042286a023f99.zip -Commit 56c3b950658bd60577120291c36042286a023f99 -Version 0.4.0 -Notes 'Verified application updates' -OutputDirectory artifacts/update-installer-56c3b95 -PrivateTest` | Setup/full-package/portable generated; all candidate receipt SHA-256 values recomputed and matched; Setup Authenticode status `NotSigned` |

Initial real-origin smoke failed because its framework-dependent apphost could
not locate user-local .NET. The test now launches the DLL via the resolved
`dotnet` executable; the full rerun passed. The service packaging uses a
self-contained runtime. Optional Qt translations/DXC warnings do not claim GPU
readiness. No failing test was skipped or assertion weakened.

Evidence stays under ignored `artifacts/` and `build/`; never upload host config,
private keys, account settings or token-bearing logs. Tests use separate settings,
throwaway CNG keys and disposable PostgreSQL. During this initial local test phase, the existing desktop bundle,
Cloudflare service/configuration, licensing deployments and databases were not
replaced or restarted. Cloudflared remained Running/Automatic. No physical Titan,
capture, GPU execution or controller output was exercised.

## Not verified / release blockers

- Owner-only Cloudflare policy, DNS route and connector JWT configuration are
  installed. Anonymous and fake-token requests reach Access login, not artifact
  bytes. Owner OTP/browser manifest viewing was manually confirmed; authenticated
  binary downloads and the native HTTPS client flow remain pending.
- Windows service installation and a controlled SCM restart passed locally;
  automatic startup/recovery configuration was verified, not reboot/injected
  crash recovery. See [host evidence](update-host-staging.md#host-verification-october-5).
- Actual private Apollo Setup is under `artifacts/update-installer-56c3b95/packages`;
  its bundled feed/key configuration is deliberately empty, so it does NOT yet
  receive network updates. It was not installed over the working desktop copy.
  Clean Windows installation, installer cancellation, uninstall/repair, shortcut
  behavior and runtime provisioning remain manual acceptance requirements. No
  clean Windows VM/account was available for this test.
- No Windows Authenticode provider/certificate or production release signer is
  configured. Private test manifests are not a Windows trust signature.
- Paid native engine, production identity/billing and customer-release gates remain
  unfinished. `customerReleaseReady=false` and `commercialEngineAvailable=false`.

Local results are not GitHub results. Prior PR13 verification completed
successfully at [run 37382896631](https://github.com/petetheprogrammer/cv/actions/runs/37382896631);
that run does not verify this new integration branch. New [PR14](https://github.com/petetheprogrammer/cv/pull/14)
is stacked on PR13. Verification of implementation commit `56c3b95` started as
[run 37385576057](https://github.com/petetheprogrammer/cv/actions/runs/37385576057).
Its backend job was still running at the first inspection; this is not a passing
CI claim. Later commits receive their own verification. No production promotion occurs.

### Hosted failure follow-up

[Run 37385750817](https://github.com/petetheprogrammer/cv/actions/runs/37385750817)
passed backend/PostgreSQL verification but failed 8 of 9 new packaging Python
tests: Windows PowerShell launched through Python inherited PowerShell 7 module
paths and could not resolve `Get-FileHash`. The Windows build did not run, and
the release gate was skipped (not passed). The original archive assertions
correctly rejected this unrelated failure instead of counting any exception as
security-test success.

`package-updater.ps1` now imports Utility/Archive from its own `$PSHOME` explicitly,
without changing global environment/module paths. Added inherited incompatible-
module fixtures plus a valid ZIP that must reach the owner-distribution guard.
Before the fix, that additional extraction case reproduced module-load failure;
after the fix, **18/18 focused cases passed** with the original security assertions
intact: `python -m pytest tests/unit/update_packaging_tests.py -q -p no:cacheprovider
--junitxml=artifacts/update-packaging-inherited-after.xml`.
This focused local result is not a claim that the new hosted run has passed.
See Microsoft's [cross-process module-path behavior](https://learn.microsoft.com/en-us/powershell/module/microsoft.powershell.core/about/about_psmodulepath).

The owner subsequently saved the exact-hostname Access application, one Allow
policy containing only the owner's email, and One-time PIN as its only selected
identity provider (all-providers disabled). These were verified read-only in the
dashboard. No DNS/tunnel route or update Windows service was added during this
check; end-to-end HTTPS/native authentication remains pending.

### Service installation and full regression follow-up

After commit `04902ec`, the complete Python command was rerun locally:
`.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output
artifacts/update-integration-python-04902ec`: **737 passed, 0 failed/errors,
3 unchanged optional-image skips; 740 total**. The hosted rerun is
[37387743957](https://github.com/petetheprogrammer/cv/actions/runs/37387743957);
its backend and Python steps passed at inspection, with remaining Windows
verification still running. This is not yet a successful complete CI claim.

Published the self-contained update origin with `dotnet publish
server/Apollo.UpdateHost -c Release -r win-x64 --self-contained true
-maxcpucount:2 -p:RestoreLockedMode=true -p:DebugType=None
-p:SourceRevisionId=04902ec9b26ff68052e2eaba73eab7c5f733cc09
-o artifacts/update-host-04902ec`. Installed through elevated
`server/scripts/Install-UpdateHost.ps1 -PublicationDirectory
artifacts/update-integration-fixture-final/publication -Root
D:\SleetVisionUpdateStaging -Port 5089`. Fixed the SCM/HTTP readiness race with a
bounded 30-second probe; actual installation and controlled service restart
passed. All three local fixture downloads matched their indexed size/SHA-256.
SCM recovery settings were read back; no crash/reboot test was performed.

The protected connector configuration was backed up, non-ingress settings
preserved, approved-hostname JWT rule validated, and Cloudflared restarted.
Its local ready endpoint returned 200 and Cloudflare reported Healthy. Created
only the approved staging DNS route without overwrite; anonymous and fake-token
GETs to the HTTPS manifest returned 302 to Access. The owner completed OTP login
and confirmed the signed manifest in a manually opened Chrome tab. The controlled
tab showed `ERR_BLOCKED_BY_CLIENT`; no browser security was weakened. This manual
confirmation is not an authenticated binary checksum/native-update test.
No billing/licensing/backend/database deployment or customer promotion occurred.
The served files are the harmless updater
fixture, not the actual Apollo installer.
