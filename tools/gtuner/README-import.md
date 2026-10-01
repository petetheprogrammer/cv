> Historical development reference, retired 2026-10-01. This adapter is not shipped or launched by Apollo. Use [the independent compiler and installer](../../docs/titan-independent-toolchain.md). Earlier evidence below remains unchanged.

# GPC import adapter

**Ordinary Refresh slots no longer uses this helper.** Apollo queries the directory directly through its native HID owner; see the [slot USB reference](../../docs/titan-two-slot-usb-reference.md). `InspectSlots` remains an import-maintenance operation that supplies independently checked programming fingerprints. Its unavailable/translator/storage distinctions are not inferred from the native display directory.

`import_gpc.ps1` uses an installed **Gtuner IV / Titan Two GPC2** compiler and its public Windows interface. It does not implement the proprietary compiler or Titan programming protocol. Apollo CV runs in a separate modern Python process; this helper is used only for compilation and device maintenance.

The adapter accepts `.gpc` source. `.gbc` and standalone `.git` deployment are not enabled. User `.gph` dependencies accompany the source; vendor `<header.gph>` files come from the selected Gtuner installation. A literal `#pragma METAINFO("Name", major, minor, "Author")` is currently required for programming so the returned slot title can be checked.

## Operations

Run with Windows PowerShell, `-NoProfile -ExecutionPolicy Bypass -File`. Every operation requires `-GtunerPath` pointing to the original vendor `Gtuner.exe` and `-ResultPath` for a JSON result. Progress events are newline-delimited JSON on stdout. A failure exits with code 1; callers must also inspect the result's `success` and `programmerReleased` fields.

| Action | Additional arguments | Behavior |
| --- | --- | --- |
| `Prepare` | `-SourcePath original.gpc` | Copies source and local includes into a unique package beside the result file; records source, dependency and vendor-header hashes. Opens no app or device. |
| `Compile` | `-SourcePath prepared.gpc`; optionally expected source/package hashes | Opens a dedicated Gtuner copy with device auto-connect disabled; builds fresh bytecode and saves it through the native file dialog; closes Gtuner. |
| `InspectSlots` | None | Temporarily opens the dedicated programmer with device connection enabled, reads fresh slot metadata and closes it. Apollo must release PROG first. |
| `ProgramSlot` | Prepared source; `-Slot 1..9`; all five expected values below | Checks the retained reviewed artifact and pinned compiler inputs, recompiles offline, closes that process, then opens a clean programmer to verify the target and install the source. |

`ProgramSlot` requires `-ExpectedSourceHash`, `-ExpectedPackageHash`, `-ExpectedBytecodeHash`, `-ExpectedCompilerHash`, and `-ExpectedSlotFingerprint`. Use values from the completed compile and latest slot inspection. All checks precede the installation action. The slot fingerprint includes the connected device fingerprint, slot number, title, reported author/date and recognized translator state.

By default, only explicitly empty slots with understood metadata are accepted. An already authorized occupied-slot replacement additionally requires **both** `-AllowReplace` and `-ExpectedExistingTitle`, along with the fresh slot fingerprint and all reviewed compilation hashes. The existing title must match exactly, including case, and the target must still be occupied with recognized `hasTranslator=false` metadata. Unknown, unavailable, translated or changed targets fail before installation. Replacement arguments are valid only for `ProgramSlot`.

For replacement, the new source's literal METAINFO title/version must differ from the old reported title. Otherwise an unchanged old slot could incorrectly satisfy the title-based completion check. Bump the version when updating a script under the same name. The importer never clears slots, selects an active slot, presses Run/F5, changes output protocol or updates firmware. Installing into a slot the user already activated can affect the running program; the operator must coordinate that separately.

Replacement archives the fresh device and all-slot metadata, expected old/new titles, target fingerprint and reviewed source/compiler hashes in a unique read-only `replacements/<id>/before-install.json` beside the result. `result.replacement` records its path/hash, the before snapshot, and the verified after snapshot on success. Its initial `verification=not-yet-installed` is an intent receipt, not proof of a write. The result sets `verification=reported-title-after-install` only after the new title and all other slot fingerprints pass verification.

**Backup limitation:** this is a reported-metadata archive, not a backup of device bytecode, persistent configuration or translator contents. Their preservation/readback is not established. Previously retained source, compiled artifacts and receipts remain untouched, including the original probe's `artifacts/titan-gcv/program.json`. Do not describe the replacement archive as a restorable device backup or silently retry a failed/uncertain write.

## Example

```powershell
$vendor = '.deps/GtunerIV/Gtuner.exe'
$helper = 'tools/gtuner/import_gpc.ps1'
powershell -NoProfile -ExecutionPolicy Bypass -File $helper -Action Prepare `
    -GtunerPath $vendor -SourcePath gpc/apollo_gcv_probe.gpc `
    -ResultPath artifacts/titan-gcv/prepare.json
$prepared = Get-Content -Raw artifacts/titan-gcv/prepare.json | ConvertFrom-Json
powershell -NoProfile -ExecutionPolicy Bypass -File $helper -Action Compile `
    -GtunerPath $vendor -SourcePath $prepared.preparedSourcePath `
    -ExpectedSourceHash $prepared.sourceHash -ExpectedPackageHash $prepared.packageHash `
    -ResultPath artifacts/titan-gcv/compile.json
```

Programming is a separate operation after Apollo releases its native connection and the user chooses the actual target. Never present a successful Prepare or Compile result as a programmed device.

For the specifically reviewed replacement of `Apollo GCV Probe v1.00` in slot 3,
use the **new script's** completed compile result and a fresh slot inspection:

```powershell
# $reviewed is the NEW prepared script's successful Compile result.
# $inspection is the fresh successful InspectSlots result for this Titan.
$target = $inspection.slots | Where-Object { $_.number -eq 3 }
if ($target.title -cne 'Apollo GCV Probe v1.00') { throw 'Review the changed target before replacing it.' }
powershell -NoProfile -ExecutionPolicy Bypass -File $helper -Action ProgramSlot `
    -GtunerPath $vendor -SourcePath $reviewed.preparedSourcePath -Slot 3 `
    -ExpectedSourceHash $reviewed.sourceHash -ExpectedPackageHash $reviewed.packageHash `
    -ExpectedBytecodeHash $reviewed.bytecodeHash -ExpectedCompilerHash $reviewed.compilerHash `
    -ExpectedSlotFingerprint $target.fingerprint `
    -AllowReplace -ExpectedExistingTitle 'Apollo GCV Probe v1.00' `
    -ResultPath artifacts/green-meter/program.json
```

## Source and compiler integrity

The importer limits each file to 1 MiB, the package to 16 MiB and dependency count to 128 files. It rejects absolute include paths, dependencies outside the source tree, junctions and symlinks. It follows literal `#include`/`#import` directives after removing comments. Missing or unsupported dependencies fail before the compiler starts. Macro-generated include paths and additional SD-card assets are not packaged automatically; these need a future explicit project manifest.

Original source files stay unchanged. Staged source/includes are read-only and their contents are rehashed before compilation and installation. Hashes include the resolved vendor headers. Every session refreshes the dedicated `GtunerImport` copy from the selected vendor installation, excluding `Gtuner.cfg`, then verifies the actual compiler headers against the reviewed package. The original vendor configuration is never changed.

The compiler uses garbage collection disabled, records its executable version and SHA-256, and produces a new temporary `.gbc` beside the prepared source. A fresh nonempty artifact is the compilation-success signal. Each artifact is archived read-only under `compiled/<unique-id>/` before the next build, and `compile-approval.json` ties the reviewed artifact to its source, package, compiler and settings. ProgramSlot verifies that original artifact's hash before doing any further work.

**Observed limitation:** identical source, dependencies and compiler can produce different raw GBC bytes on successive compilations. Do not equate its SHA-256 with a reproducible semantic program hash or infer the changing fields. ProgramSlot pins the reviewed source/package/compiler/settings, retains `reviewedBytecodeHash`, and records the fresh offline rebuild as `bytecodeHash`. File → Install To may compile again internally; that rebuild hash is not a device-readback hash.

The custom Qt Output Panel does not expose warning/error text through accessibility, so `diagnostics` reports the artifact result rather than claiming to have parsed its messages. Compiler failures should be inspected in Gtuner when detailed source-line diagnostics are needed.

## UI and process ownership

Gtuner 1.11.3.1 exposes `MainWindow.actionBuild` under Compiler and `MainWindow.actionInstall` under File. The adapter records each menu action's name, accessibility ID, operation, PID and timestamp. Menu actions run with bounded waits. The modal **Save Bytecode** dialog is located by exact title, native dialog class and owned PID; filename Edit 1001 and Save Button 1 receive scoped Win32 messages. No global keyboard shortcuts, clipboard contents or unrelated windows are used.

The importer starts with a clean private configuration and no restored session. Compilation always has device auto-connect disabled. Programming uses a second process so no compiler UI investigation takes place while connected. The device and every slot fingerprint are checked again before the install action, and success requires the expected reported title while every other slot fingerprint remains unchanged. This is reported metadata verification, not byte-for-byte firmware readback.

There is no generic Yes/overwrite-dialog handler. If a vendor confirmation appears, it remains pending for inspection and scoped handling of the exact owned dialog. A timeout after the installation action follows the existing uncertain-write rule and leaves the programmer open; it does not automatically confirm, cancel or retry.

`host_started` contains `processId`, `processPath`, and `creationFileTime` (decimal Windows FILETIME). The final result uses `programmerPid`, `programmerPath`, `programmerCreationFileTime` and `programmerReleased`. Match path and creation time before treating a retained PID as the same process.

A Windows Job Object ends the owned programmer if the helper exits during ordinary read/compile work. Just before the actual programming action, kill-on-close is disabled so a supervising app crash cannot interrupt a possible write. If completion is uncertain, Gtuner remains open and the result sets `programmingUncertain`, `retainedProgrammerPid` and `retainedProgrammerCreationFileTime`. Apollo must keep maintenance mode and wait for that process to exit before resuming native PROG access. A missing result from ProgramSlot is also uncertain.

The fixed session mutex `Local\ApolloGtunerImport` serializes imports and the opt-in diagnostic launcher. It deliberately ignores vendor-path spelling: case/8.3 aliases and sibling vendor installations must not bypass ownership. The importer also rejects a dedicated import directory that is a junction or symlink.

## Validation

On 2026-09-08 the user approved replacing Apollo Import Probe in slot 2 with
Apollo Aim Engine. The receiver compiled to 768 bytes and installation verified
the new title with every other slot fingerprint unchanged. Evidence:
`artifacts/aim-engine/program-final.json`. An earlier attempt stopped before any
write because Install To briefly reported the target command disabled. A read-only
menu diagnostic subsequently observed it enabled. The importer now allows up to
five seconds for that one command to enable, then performs all existing package,
compiler and slot rechecks before invoking it. Persistent disablement still fails.

`python tests/unit/gpc_import_tests.py` runs source/dependency boundary tests without starting Gtuner or opening USB. It covers recursive includes, source preservation, missing files, comment handling, path escapes, wrong file types, size limits and changed staged/vendor dependencies.

On 2026-09-07 the complete offline Prepare/Compile path autonomously built the original `apollo_gcv_probe.gpc` using Gtuner 1.11.3.1: **328 bytes**. The final retained reviewed artifact's SHA-256 is `285ae1d92c94f088046191956a45db9106f0df266cba525e9c066b9128426cf6`. Actual slot inspection reported firmware 1.12.3.1, three internal slots and unavailable SD slots.

The full ProgramSlot operation then autonomously installed that original receive-only diagnostic into explicitly empty **slot 3**, verified `Apollo GCV Probe v1.00` and unchanged slot 1/2 fingerprints, and closed the programmer. It sent no Run/F5 or active-slot selection action. The diagnostic contains no controller-output, configuration or slot operations. The pre-install rebuild was 328 bytes with hash `972e8875b47a78640c91e8cc5e0ee4692e48faae32dd3933ee6c99abb3e5135b`; its differing bytes are retained as separate provenance. Evidence is local under `artifacts/titan-gcv/compile.json`, `program.json` and `program-actions.jsonl`.

The initial manual UI exploration observed a test script appear in slot 2. The user confirmed they had dragged it into that slot themselves. That slot is preserved; its presence is not an automated-programming test result.

## One-time GCV transport diagnostic

`start_gcv_probe.ps1` prepares an isolated `.deps/GtunerGcvProbe` host for the original `gcv_transport_probe.py`. This is a protocol-capture aid, separate from Apollo's modern Python runtime. It uses the vendor's legacy `.deps/GtunerPython38`, public Computer Vision controls and **Null Video Input (1920x1080)**. It opens no camera and issues no slot-selection, install or GPC Run/F5 action. The operator must arrange the receive-only diagnostic's activation and exclusive PROG access separately.

Create a fresh empty directory for the evidence, then run this preflight. Omitting `-Start` performs checks and compiles the UI adapter without starting Gtuner or touching USB:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/gtuner/start_gcv_probe.ps1 `
    -GtunerPath .deps/GtunerIV/Gtuner.exe -PythonHome .deps/GtunerPython38 `
    -ProbeDirectory C:/absolute/path/to/fresh-probe-directory
```

Add `-Start -DurationSeconds 180` only for the coordinated capture. The launcher uses a clean private configuration, copies and hashes the original probe, and gives only its child process `APOLLO_GCV_PROBE_DIR`. Existing `GO` or `STOP` makes startup fail. A `waiting_for_go` event is emitted only after the original worker writes its initialization record; it includes the exact expected-payload log path.

The launcher **never creates `GO`**. The operator creates it only when capture is running and the matching receiver is active. The Python probe returns 42 bounded payloads at most once per second, then returns no more feedback. Expected-payload logs are not USB-delivery evidence. Remove `GO` to stop feedback permanently, create `STOP` or send a line containing `STOP` to the launcher to close the host. The launcher writes `STOP` during shutdown, requests normal Gtuner closure, and releases its owned Gtuner/Gpython job. A watchdog caps the owned process lifetime at 180 seconds, including when a UI provider stalls. Original Gtuner settings and source files remain unchanged.

Active-slot detection remains unverified on the PC side. Gtuner's accessible slot-number controls expose actions, but no trustworthy selected/active property was established. Do not infer active slot from keyboard focus. GPC's documented [`mslot_get()`](https://www.consoletuner.com/wiki/index.php?id=t2%3Amslot_get) can report the slot from an already running script; using it does not establish a host-side USB getter.

## Public references

- [ConsoleTuner GPC2 development and installation](https://www.consoletuner.com/wiki/doku.php?id=t2%3Agpc_scripting): compile, test/debug, File → Install To, and internal/SD slot distinction.
- [Gtuner IV release notes](https://www.consoletuner.com/titan-two-downloads/): filename startup arguments and separate bytecode-to-SD support.
- [Custom and vendor header usage](https://www.consoletuner.com/wiki/index.php?id=t2%3Agpc_scripting%3Akeyboard).
- [GBC loading from SD](https://www.consoletuner.com/wiki/doku.php?id=t2%3Ascript_load): not a native host programming API.
