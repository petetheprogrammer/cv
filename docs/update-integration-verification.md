# Update integration verification — October 5, 2026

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

Initial real-origin smoke failed because its framework-dependent apphost could
not locate user-local .NET. The test now launches the DLL via the resolved
`dotnet` executable; the full rerun passed. The service packaging uses a
self-contained runtime. Optional Qt translations/DXC warnings do not claim GPU
readiness. No failing test was skipped or assertion weakened.

Evidence stays under ignored `artifacts/` and `build/`; never upload host config,
private keys, account settings or token-bearing logs. Tests use separate settings,
throwaway CNG keys and disposable PostgreSQL. The existing desktop bundle,
Cloudflare service/configuration, licensing deployments and databases were not
replaced or restarted. Cloudflared remained Running/Automatic. No physical Titan,
capture, GPU execution or controller output was exercised.

## Not verified / release blockers

- Owner-only Cloudflare Access policy, DNS route, connector JWT enforcement and
  authenticated HTTPS native download remain pending. Zero Trust Free activation
  alone does not protect or publish the hostname.
- Windows service installation/recovery script is prepared and parsed, not run.
  The origin restart evidence is a process restart, not service recovery/reboot.
- Actual private Apollo Setup packaging is separate from the harmless fixture.
  Clean Windows installation, installer cancellation, uninstall/repair, shortcut
  behavior and runtime provisioning remain manual acceptance requirements. No
  clean Windows VM/account was available for this test.
- No Windows Authenticode provider/certificate or production release signer is
  configured. Private test manifests are not a Windows trust signature.
- Paid native engine, production identity/billing and customer-release gates remain
  unfinished. `customerReleaseReady=false` and `commercialEngineAvailable=false`.

Local results are not GitHub results. Prior PR13 verification completed
successfully at [run 37382896631](https://github.com/petetheprogrammer/cv/actions/runs/37382896631);
that run does not verify this new integration branch. The new pull request must
run its own backend, Windows and release-gate jobs. No production promotion occurs.
