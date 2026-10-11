# Controller source-free distribution

This document records the earlier controller-embedding milestone. For the later
compiled Python and licensed encrypted model implementation and its current
activation limits, see [Model and Python protection](model-and-python-protection.md).

## Implemented scope

Apollo's four bundled Titan Two receivers (Aim, Green Meter, Fishing and Auto
Swing) are compiled at build time by the existing independent GPC2 compiler.
The unchanged bytecode is embedded into `Apollo.exe` and
`apollo_titan_program.exe`. There is no separate installed `.gpc`, `.gph`, `.gps`
or `.gbc` for these receivers, and Resources no longer exports their source.
Original sources and headers stay in the private development repository.
Historical exports, old bundles, backups and existing user copies are not erased.
Distribute only a clean, verified customer bundle, never the repository/build tree.

Resources passes an allowlisted opaque controller ID, not a file path. The
native installer independently resolves that ID to its own embedded bytes.
Prepare/Compile stages are offline description checks: the desktop verifies
identity, title/version, size, image hashes and native-installer identity. The
legacy receipt fields `sourceHash` and `packageHash` mean embedded-image SHA-256
for `inputKind=embedded-controller`; they do not refer to distributed source.
Renaming an ID, substituting a receipt, or mixing installer/desktop images fails.
No source or bytecode extraction occurs; only bounded JSON metadata receipts are
written under the existing local import history. Bytecode remains recoverable
from executable memory or reverse engineering; this is not an encryption claim.

The explicit Program/drop gesture still selects the exact reviewed target.
Occupied-slot drops require confirmation; the active-slot button names the
replacement it authorizes. Installer hashes are rechecked between stages; linked
or reparse-point installer paths fail while Windows short/full aliases work.
The writer uses its existing slot fingerprint, image digest, supported firmware,
metadata confirmation and no-retry-on-uncertain-write rules. No signing keys,
database changes, server requests or Gtuner dependency are introduced.

Custom `.gpc` imports still use the independent Python compiler and existing
source/include containment checks. They do not resolve/unwrap embedded receiver
IDs. Custom files remain the user's files; this feature does not hide or encrypt
arbitrary user imports. Updating an embedded receiver requires rebuilding and
redistributing the matching desktop/installer pair.

## What this does not implement

This milestone removes readable bundled controller source, not all Python CV
logic. It is **not** a remotely signed paid-package delivery system, Titan
hardware-bound encryption, subscription enforcement or a ban on copying binaries.
The four existing receiver installs retain their previous local/offline access.
Downloaded/embedded content is not proof of an entitlement. Paid native CV
execution stays blocked by the existing unfinished-engine gate.

In particular, an already-installed standalone program cannot be revoked merely
by denying its next download. No verified Titan-side subscription expiry is
implemented. Moving valuable paid logic into the licensed PC-side engine remains
the recommended subscription design; authenticated delivery, protected runtime
integration and hardware acceptance must be completed before paid launch.
Existing output-loss deadlines are safety timers, not cryptographic licensing.
`customerReleaseReady` remains false. No claim of uncrackable code or retroactive
protection of historical source copies is made.

## Build and verification

Use the existing Windows build/CI workflow, with at most two compiler jobs:

```powershell
cmake --preset windows-local
cmake --build --preset windows-local --parallel 2
ctest --preset windows-local --parallel 2 --output-on-failure
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/controller-protection/final-python
```

`tools/embed-controllers.py` fails if private inputs are missing or unsupported;
the generated header is a build artifact and is not installed. Python tests
compare embedded image bytes to actual current compiler output. The native test
uses the real installer only for offline description/preflight and explicitly
sets `APOLLO_TEST_NO_HARDWARE=1`; every device operation fails before USB under
that flag. Slot/UI tests use synthetic receipts and an operation seam, never a
physical device. Packaging rejects stale loose controller file extensions.

For a new local bundle, close Apollo, run `tools/build.ps1 -Deploy` (which
archives the old generated bundle), then `tools/package-verified.ps1 -Commit`
with the actual tested commit. Neither build nor smoke test programs a Titan.
Do not manually copy an old `gpc` directory into the customer bundle.

Manual hardware acceptance is still required, with explicit owner permission:
choose a backed-up replaceable internal slot, install one embedded receiver,
confirm other slots/configuration remain unchanged, and verify its normal
output/cancellation behavior. It is not performed automatically by this change.

## Local verification evidence (October 5, 2026)

Baseline: clean `feat/discord-subscriber-community` at
`b8ca173ca1ec5639abf7f754975f177eaed0b582`. Work is isolated on
`feat/controller-source-protection`. No original `gpc/` file was changed.

Commands run with project-local Qt/MinGW/CMake on PATH and
`APOLLO_TEST_NO_HARDWARE=1`, with isolated test settings:

```powershell
ctest --preset windows-local --parallel 2 --output-junit "$PWD/artifacts/controller-protection/baseline-ctest.xml"
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/controller-protection/baseline-python
./.deps/ApolloPython/Scripts/python.exe -m pytest tests/unit/controller_distribution_tests.py tests/unit/gpc2_compiler_tests.py tests/unit/path_security_tests.py -q -p no:cacheprovider --junitxml=artifacts/controller-protection/focused-python.xml
cmake --build --preset windows-local --parallel 2
ctest --preset windows-local --parallel 2 -R 'builtin_controller|resource_library|titan_slot_window|program_protocol|gpc2_compiler|path_security' --output-junit "$PWD/artifacts/controller-protection/focused-ctest.xml"
powershell -NoProfile -ExecutionPolicy Bypass -File tools/build.ps1 -Deploy -MaxBuildJobs 2
./.deps/ApolloPython/Scripts/python.exe tools/run-python-tests.py --output artifacts/controller-protection/final-python
./dist/Apollo/Apollo.exe --show-resources --smoke-test "$PWD/artifacts/controller-protection/bundle-smoke"
git diff --exit-code -- gpc
git diff --check
```

- Baseline: CTest **56 passed, 0 failed**; Python **706 passed, 0 failed,
  3 skipped** (709 total).
- Focused: CTest **6 passed, 0 failed**; Python **25 passed, 0 failed** before
  the four additional real-PowerShell packaging guard tests were added.
- Final: build/deployment succeeded with two compiler jobs; CTest **57 passed,
  0 failed**; Python **716 passed, 0 failed, 3 skipped** (719 total).
- Native embedded-controller target: **298 checks**. Slot UI/lifecycle target:
  **517 checks**, including the actual QProcess preparation/description contract
  and a hardware-disabled inspection. No physical write or controller output.
- The three Python skips are unchanged: optional captured backgrounds, source
  capture frames and live-diagnosis frames are absent from this checkout. They
  are not reported as passed hardware/vision acceptance.
- Clean installed bundle passed the controller-distribution guard and desktop
  smoke. The Resources screenshot was inspected: no source-download buttons,
  idle vision and disconnected Titan. Existing desktop shortcut targets it.
- Reports: `artifacts/controller-protection/{baseline,final}-ctest.xml`,
  `{baseline,final}-python/summary.json` plus per-file JUnit reports, focused
  reports, and `bundle-smoke/{results.json,apollo.png}`. The final CTest report
  also remains at `build/test-results.xml`.

Qt deployment reported missing optional translation metadata and Vulkan headers;
this build uses no translations/Vulkan feature. Build, deployed application and
smoke all completed successfully. Backend/migration/live GPU/physical Titan
acceptance and GitHub-hosted CI were not run for this local desktop-only change.
The existing CI workflow automatically discovers the new Python test file and
CTest target when this branch is submitted; previous CI results do not cover it.
