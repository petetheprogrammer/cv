# Apollo independent Titan toolchain

Implemented and checked on **2026-10-01**. Apollo compiles its four bundled GPC
receivers and programs Titan Two internal slots without Gtuner, a vendor DLL,
vendor Python, USBPcap, or administrator access. This is an original compiler
for an explicit subset of GPC2, not a complete replacement for every GPC2 library.

## Desktop workflow

**Start vision** equips the selected built-in script's matching receiver
automatically: slot 1 in the October 11 local preview (slot 3 in older builds).
It installs only when the reported title, version or author differs, then
confirms the running receiver before starting vision.
See [startup, cancellation and physical verification](script-startup.md).
The explicit Resources/drag-and-drop workflows below remain available.

November 1 startup correction: customer scripts embedded in `apollo_python.exe`
are identified by their resolved runtime and manifest entry. They do not need a
loose `.py` or `.pyd` file to trigger automatic slot-1 setup. The former filesystem
lookup silently treated those scripts as custom scripts and skipped preparation.
Same-named files outside the mapped installation still cannot trigger a bundled
receiver write. Matching active receivers are reused without rewriting flash;
replacement still requires fresh slot data and confirmed runtime metadata.
Focused local regression coverage includes source-free startup, a compiled-path
alias, another installation, missing runtime, and custom files. This correction
does not change receiver bytecode, script licensing or the public update feed.

Local acceptance on November 1: all four selected CTests passed (startup,
resource library, capture/vision UI and slot programmer). The repaired executable
passed isolated installed smoke checks. On the physical Titan, Start vision
replaced the old slot-1 practice receiver with Auto Swing v1.04, reconnected,
selected slot 1 and started licensed vision with output off. Slots 2 and 3 were
preserved. This is a local executable repair, not a published desktop release.
The previously requested hidden Pinpoint menu is retained from `99b3349`.

In Resources, select a script and click **Program slot N**. The button names
the currently active Titan slot and replaces the displayed program. Dropping
a `.gpc` onto a numbered memory slot also works; an occupied slot requires a
replacement review. For custom sources, Apollo stages source/includes and compiles them. Bundled
Resources receivers are compiled at build time into the desktop and native
installer; neither source nor a standalone bytecode file is extracted. Both
paths read the actual device and check the reviewed hashes before writing.
The direct monitor temporarily releases PROG for the native installer. Existing
monitoring reconnects afterward; automatic gameplay output stays disarmed.
When replacing the active slot through Resources, Apollo reloads that slot after
confirming the new directory. Installation itself does not enable automation.

For custom imports, the private Python runtime runs `titan/import_gpc.py`.
Embedded-controller installation calls the native installer directly and does
not require Python. See [source-free distribution](controller-source-protection.md).
The compiler uses only Python's standard library. `apollo_titan_program.exe`
handles native Windows HID; the UI never shares an open PROG interface with it.
Gtuner launch/fallback paths and its helper files are removed from new builds.
`tools/gtuner` remains historical development evidence and is not distributed.

## Supported language

`tools/titan/source.py`, `compiler.py`, `assembler.py` and `opcodes.json` implement:

- Literal `#pragma METAINFO`, quoted local includes, include guards, object macros,
  and built-in public `ps4.gph` controller identifiers declared independently.
- Scalar integer/bool/fix32 globals, constant uint8 arrays, function parameters
  and local scalars; main/init variables must be declared at file scope.
- Expressions, explicit casts, assignments, conditions, loops, break/continue,
  functions and return values.
- `get_actual`, `get_val`, `set_val`, `event_active`, `event_release`,
  `elapsed_time`, `clamp`, `gcv_ready` and the observed `gcv_read` forms.

Combos, `printf`, PMEM, arbitrary vendor headers, mutable arrays, recursive
functions and unobserved built-ins are not implemented. Unsupported source
fails before installation, with a diagnostic. Source/includes must be UTF-8
regular files inside the source folder; symlinks and escaping includes are refused.
Program size is bounded to 8 KiB and memory/nesting/package limits are checked.
This is not an untrusted-program sandbox or a proof of arbitrary GPC2 semantics.
Dynamic array indexes and runtime numeric values remain the script author's
responsibility. Preserve regression fixtures when extending the language.

## Evidence and reproducibility

Gtuner IV 1.11.3.1's public **Build Bytecode** and **Assembly** commands were used
as a development oracle on original Apollo sources. No private executable/DLL
inspection, Helios binaries or copied compiler implementation were used.
These saved fixtures are enough to reproduce the current checks offline.

| Receiver | Independently emitted bytes | Reference comparison |
|---|---:|---|
| Aim Engine v1.04 | 1,513 | Byte-for-byte with the same metadata stamp |
| Auto Swing v1.03 | 1,393 | Byte-for-byte with the same metadata stamp |
| Fishing | 683 | Byte-for-byte with the same metadata stamp |
| Green Meter | 812 | Byte-for-byte with the same metadata stamp |

`tests/fixtures/gpc2` freezes sources, local headers, public assembly listings,
reference bytecode and provenance hashes. The `core` and `types` programs check
additional operators and integer conversions. Separate tests compile current
receiver sources reproducibly. Default metadata stamp is zero; no build clock,
vendor license or machine identity is needed to produce an image.

The user's authorized slot-3 test captured the native programming envelope.
Apollo then independently compiled and installed a pass-through probe and
restored Auto Swing v1.03 through its own multi-report writer. Slots 1 and 2
were verified unchanged. Receipts and the restricted Titan capture are under
`artifacts/titan-independent-20261001`. They are development evidence, not
customer runtime dependencies.

The deployed desktop was also exercised end to end: **Resources → Program Auto
Swing into active Titan slot 3** completed Prepare, Compile, InspectSlots and
ProgramSlot with `vendorHelperUsed: false` in every receipt. It reconnected and
reloaded Auto Swing. A separate native read confirmed slot 3 running Auto Swing,
three successful directory reads and fresh controller input. Local evidence:
`desktop-import-chain.json`, `desktop-ProgramSlot.json` and
`final-native-slots.json` in the same artifact directory. Disconnected startup
and saved-layout smoke checks also passed without automatic output.

## Write contract and limitations

The current writer explicitly accepts only Titan firmware **1.12.3.1** and
internal slots **1–3**. Slot 3 has been exercised on the attached device; the
same internal-slot envelope is used for 1 and 2. SD-slot programming, translators,
firmware updates and device configuration are not implemented. The slot table
can still display/activate separately verified directory entries on its normal
read path. An unsupported maintenance directory stops before a write.

The installer checks device identity, existing slot fingerprint, source/package,
compiler and bytecode hashes. It sends one bounded write transaction and then
checks the new slot metadata twice and the other eight entries for changes.
**Metadata verification is not bytecode readback.** Apollo cannot back up an
arbitrary existing binary from the Titan; retain its source or original package.
This turn's restoration used the preserved Auto Swing source.

No automatic retry occurs after a possible write. A missing/malformed receipt,
disconnect or uncertain completion clears the displayed programming inspection
and leaves automatic output off. Wait for the bounded native process to exit,
read the actual slots, and inspect the result before another explicit attempt.
Changing a script requires a new METAINFO version so metadata can distinguish
the replacement. Hash receipts detect changed local inputs; they are not a
license system or digital signatures.

## Developer commands

Offline compile; output and its `.gps`/receipt siblings must be new:

```powershell
./.deps/ApolloPython/Scripts/python.exe tools/titan/compiler.py gpc/apollo_auto_swing.gpc --output artifacts/new-swing.gbc
./.deps/ApolloPython/Scripts/python.exe tests/unit/gpc2_compiler_tests.py
ctest --preset windows-local -R 'gpc2_compiler|program_protocol|titan_slot_window|resource_library' --output-on-failure
```

For a read-only maintenance inspection, disconnect the current PROG owner first:

```powershell
./dist/Apollo/apollo_titan_program.exe --inspect --result artifacts/new-inspection.json
```

Use the desktop reviewed workflow for writes. The native CLI requires both a
fresh slot fingerprint and the exact image SHA-256; source-level replacement
authorization is enforced by `import_gpc.py` and the desktop. See
[the programming wire reference](titan-two-slot-programming.md) for report layout.
