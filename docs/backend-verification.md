# Backend, licensing and support verification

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
