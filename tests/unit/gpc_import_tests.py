"""GPC source-import boundary tests. No Gtuner process or USB device is opened."""

import json
import ctypes
from ctypes import wintypes
import copy
import hashlib
import os
from pathlib import Path
import shutil
import stat
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
HELPER = ROOT / "tools" / "gtuner" / "import_gpc.ps1"


class GpcImportTests(unittest.TestCase):
    def setUp(self):
        self.temp = Path(tempfile.mkdtemp(prefix="apollo-gpc-test-"))
        self.vendor = self.temp / "vendor"
        self.vendor.mkdir()
        (self.vendor / "include").mkdir()
        # Prepare inspects the path, but never executes this placeholder.
        self.exe = self.vendor / "Gtuner.exe"
        self.exe.write_bytes(b"not an executable")
        self.project = self.temp / "source"
        self.project.mkdir()
        self.source = self.project / "sample.gpc"
        self.source.write_text('main { }\n', encoding="utf-8")
        self.counter = 0

    def tearDown(self):
        def writable_then_remove(operation, path, _error):
            os.chmod(path, stat.S_IWRITE)
            operation(path)
        shutil.rmtree(self.temp, onerror=writable_then_remove)

    def run_helper(self, action="Prepare", source=None, **arguments):
        self.counter += 1
        result = self.temp / f"result-{self.counter}.json"
        command = ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                   str(HELPER), "-Action", action, "-GtunerPath", str(self.exe),
                   "-SourcePath", str(source or self.source), "-ResultPath", str(result)]
        for key, value in arguments.items():
            if isinstance(value, bool):
                if value:
                    command += ["-" + key]
            else:
                command += ["-" + key, str(value)]
        completed = subprocess.run(command, capture_output=True, text=True, timeout=15)
        data = json.loads(result.read_text(encoding="utf-8-sig"))
        self.assertEqual(completed.returncode == 0, data["success"])
        self.assertNotIn('"event":"host_started"', completed.stdout)
        return data

    def replacement_fixture(self):
        return {
            "action": "ProgramSlot", "allowReplace": True, "slot": 3,
            "expectedExistingTitle": "Apollo GCV Probe v1.00", "expectedSlotFingerprint": "3" * 64,
            "newTitle": "Apollo Green Meter v1.00",
            "before": {
                "device": {"fingerprint": "d" * 64, "firmware": "1.12.3.1"},
                "slots": [
                    {"number": 1, "status": "occupied", "title": "User script",
                     "fingerprint": "1" * 64, "hasTranslator": False},
                    {"number": 2, "status": "occupied", "title": "User test",
                     "fingerprint": "2" * 64, "hasTranslator": False},
                    {"number": 3, "status": "occupied", "title": "Apollo GCV Probe v1.00",
                     "info": "Apollo - test metadata", "fingerprint": "3" * 64, "hasTranslator": False},
                ],
            },
        }

    def run_replacement_guard(self, fixture):
        """Evaluate only named pure functions from the real importer AST.

        Never dot-source its entry point, initialize UI, acquire the import lock,
        open Gtuner, or access USB. The archive operation touches this temp dir.
        """
        self.counter += 1
        fixture_path = self.temp / f"replacement-{self.counter}.json"
        fixture_path.write_text(json.dumps(fixture), encoding="utf-8")
        harness = self.temp / "guard.ps1"
        harness.write_text(r'''
param([string]$Importer,[string]$FixturePath,[string]$ResultPath)
$ErrorActionPreference='Stop'
$tokens=$null;$parseErrors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile($Importer,[ref]$tokens,[ref]$parseErrors)
if($parseErrors.Count){throw 'Importer parsing failed.'}
$names=@('Assert-ReplacementArguments','Assert-TargetSlot','Assert-SnapshotUnchanged','Archive-Replacement','Hash-Bytes','Emit')
$functions=$ast.FindAll({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -in $names},$true)
if($functions.Count -ne $names.Count){throw 'Required importer guard functions are missing.'}
foreach($function in $functions){Invoke-Expression $function.Extent.Text}
$fixture=Get-Content -Raw -LiteralPath $FixturePath|ConvertFrom-Json
$Action=$fixture.action;$AllowReplace=[bool]$fixture.allowReplace;$Slot=[int]$fixture.slot
$ExpectedExistingTitle=$fixture.expectedExistingTitle;$ExpectedSlotFingerprint=$fixture.expectedSlotFingerprint
$ExpectedSourceHash='a'*64;$ExpectedPackageHash='b'*64;$ExpectedBytecodeHash='c'*64;$ExpectedCompilerHash='e'*64
$utf8=[Text.UTF8Encoding]::new($false)
$script:result=[ordered]@{success=$false;message=''}
try {
 Assert-ReplacementArguments
 $target=Assert-TargetSlot $fixture.before
 if($fixture.after){Assert-SnapshotUnchanged $fixture.before $fixture.after}
 if($fixture.newTitle){Archive-Replacement $fixture.before $fixture.newTitle}
 $script:result.success=$true
 $script:result.target=$target
}catch{$script:result.message=$_.Exception.Message}
[Console]::Out.WriteLine(($script:result|ConvertTo-Json -Depth 12 -Compress))
''', encoding="utf-8")
        completed = subprocess.run(
            ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(harness),
             "-Importer", str(HELPER), "-FixturePath", str(fixture_path),
             "-ResultPath", str(self.temp / "guard-result.json")],
            capture_output=True, text=True, timeout=15)
        self.assertEqual(completed.returncode, 0, completed.stderr)
        return json.loads(completed.stdout.splitlines()[-1])

    def test_compile_ui_resolver_reacquires_missing_disabled_commands_with_named_timeout(self):
        """Exercise the real actor resolver without opening a window or process.

        Initialize-Ui only declares UIA/native signatures. The injected lookup
        and expose delegates below are ordinary objects, never UI or USB calls.
        """
        harness = self.temp / "ui-readiness.ps1"
        harness.write_text(r'''
param([string]$Importer)
$ErrorActionPreference='Stop'
$tokens=$null;$errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile($Importer,[ref]$tokens,[ref]$errors)
if($errors.Count){throw 'Importer parsing failed.'}
$initialize=$ast.Find({param($node) $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq 'Initialize-Ui'},$true)
Invoke-Expression $initialize.Extent.Text
Initialize-Ui
$method=[ApolloImportUi].GetMethod('ResolveEnabled').MakeGenericMethod([object])
$script:visible=$false;$script:lookups=0;$script:exposed=0
$lookup=[Func[object]]{
 $script:lookups+=1
 if(!$script:visible){return $null}
 return [pscustomobject]@{Enabled=($script:lookups -ge 4);Name='Build'}
}
$enabled=[Func[object,bool]]{param($candidate) return [bool]$candidate.Enabled}
$expose=[Action]{$script:exposed+=1;$script:visible=$true}
$resolved=$method.Invoke($null,@($lookup,$enabled,$expose,1000,'Compiler > MainWindow.actionBuild'))
$first=[ordered]@{name=$resolved.Name;enabled=$resolved.Enabled;lookups=$script:lookups;exposed=$script:exposed}
$missing=[Func[object]]{return $null}
$nothing=[Action]{}
$timer=[Diagnostics.Stopwatch]::StartNew();$timedOut=$false;$failure=''
try {[void]$method.Invoke($null,@($missing,$enabled,$nothing,75,'Compiler > MainWindow.actionBuild'))}
catch {$timedOut=$true;$failure=$_.Exception.ToString()}
$timer.Stop()
[Console]::Out.WriteLine((@{resolved=$first;timedOut=$timedOut;failure=$failure;elapsedMs=$timer.ElapsedMilliseconds}|ConvertTo-Json -Depth 5 -Compress))
''', encoding="utf-8")
        completed = subprocess.run(
            ["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(harness), "-Importer", str(HELPER)],
            capture_output=True, text=True, timeout=20)
        self.assertEqual(completed.returncode, 0, completed.stderr)
        result = json.loads(completed.stdout.splitlines()[-1])
        self.assertEqual(result["resolved"]["name"], "Build")
        self.assertTrue(result["resolved"]["enabled"])
        self.assertGreaterEqual(result["resolved"]["lookups"], 4)
        self.assertGreaterEqual(result["resolved"]["exposed"], 2)
        self.assertTrue(result["timedOut"])
        self.assertIn("Compiler > MainWindow.actionBuild", result["failure"])
        self.assertLess(result["elapsedMs"], 1000)
        self.assertNotIn('"event":"host_started"', completed.stdout)

    def test_replacement_requires_explicit_arguments_before_compiler_start(self):
        for arguments, expected in [
                ({"AllowReplace": True}, "ExpectedExistingTitle"),
                ({"ExpectedExistingTitle": "Apollo GCV Probe v1.00"}, "AllowReplace")]:
            with self.subTest(arguments=arguments):
                result = self.run_helper("ProgramSlot", **arguments)
                self.assertFalse(result["success"])
                self.assertIn(expected, result["message"])
        result = self.run_helper("Prepare", AllowReplace=True, ExpectedExistingTitle="Apollo GCV Probe v1.00")
        self.assertFalse(result["success"])
        self.assertIn("only valid for ProgramSlot", result["message"])

    def test_replacement_default_rejects_occupied_but_accepts_empty(self):
        fixture = self.replacement_fixture()
        fixture.update(allowReplace=False, expectedExistingTitle="")
        result = self.run_replacement_guard(fixture)
        self.assertFalse(result["success"])
        self.assertIn("occupied", result["message"])
        fixture["before"]["slots"][2].update(status="empty", title="Empty")
        result = self.run_replacement_guard(fixture)
        self.assertTrue(result["success"], result["message"])
        self.assertNotIn("replacement", result)

    def test_replacement_archives_exact_metadata_without_claiming_backup(self):
        fixture = self.replacement_fixture()
        result = self.run_replacement_guard(fixture)
        self.assertTrue(result["success"], result["message"])
        record = result["replacement"]
        receipt = Path(record["beforeReceiptPath"])
        original_bytes = receipt.read_bytes()
        self.assertEqual(record["beforeReceiptHash"], hashlib.sha256(original_bytes).hexdigest())
        archived = json.loads(original_bytes)
        self.assertEqual(archived["beforeSnapshot"], fixture["before"])
        self.assertEqual(archived["expectedExistingTitle"], fixture["expectedExistingTitle"])
        self.assertEqual(archived["replacementTitle"], fixture["newTitle"])
        self.assertEqual(record["verification"], "not-yet-installed")
        self.assertEqual(record["backup"], {"reportedMetadata": True, "deviceBytecode": False,
                                          "persistentConfiguration": False, "inputTranslator": False})
        self.assertFalse(receipt.stat().st_mode & stat.S_IWRITE)
        again = self.run_replacement_guard(fixture)
        self.assertTrue(again["success"], again["message"])
        self.assertNotEqual(again["replacement"]["beforeReceiptPath"], str(receipt))
        self.assertEqual(receipt.read_bytes(), original_bytes)

    def test_replacement_rejects_wrong_or_changed_target(self):
        variants = [
            ({"expectedExistingTitle": "apollo gcv probe v1.00"}, {}, "title"),
            ({"expectedSlotFingerprint": "f" * 64}, {}, "changed"),
            ({}, {"status": "empty", "title": "Empty"}, "no longer occupied"),
            ({}, {"status": "unknown"}, "unknown metadata"),
            ({}, {"status": "unavailable"}, "unavailable"),
            ({}, {"hasTranslator": True}, "translator"),
            ({}, {"hasTranslator": None}, "translator"),
            ({}, {"hasTranslator": "false"}, "translator"),
            ({"newTitle": "Apollo GCV Probe v1.00"}, {}, "distinct new METAINFO title"),
        ]
        for arguments, target, expected in variants:
            with self.subTest(arguments=arguments, target=target):
                fixture = self.replacement_fixture()
                fixture.update(arguments)
                fixture["before"]["slots"][2].update(target)
                result = self.run_replacement_guard(fixture)
                self.assertFalse(result["success"])
                self.assertIn(expected, result["message"])
                self.assertNotIn("replacement", result)

    def test_replacement_rechecks_device_and_every_other_slot(self):
        for change in ("device", "other_slot", "target_slot", "missing_slot", "duplicate_target"):
            with self.subTest(change=change):
                fixture = self.replacement_fixture()
                fixture["after"] = copy.deepcopy(fixture["before"])
                if change == "device":
                    fixture["after"]["device"]["fingerprint"] = "f" * 64
                elif change == "other_slot":
                    fixture["after"]["slots"][0]["fingerprint"] = "f" * 64
                elif change == "target_slot":
                    fixture["after"]["slots"][2]["fingerprint"] = "f" * 64
                elif change == "missing_slot":
                    fixture["after"]["slots"].pop(0)
                else:
                    fixture["after"]["slots"].append(copy.deepcopy(fixture["after"]["slots"][2]))
                result = self.run_replacement_guard(fixture)
                self.assertFalse(result["success"])
                self.assertIn("changed", result["message"])
                self.assertNotIn("replacement", result)

    def test_prepares_recursive_local_and_vendor_dependencies(self):
        (self.project / "modules").mkdir()
        (self.project / "modules" / "feature.gph").write_text('#include <ps5.gph>\n', encoding="utf-8")
        (self.vendor / "include" / "ps5.gph").write_text('#define PS5_CROSS BUTTON_16\n', encoding="utf-8")
        self.source.write_text('#include "modules/feature.gph"\nmain { }\n', encoding="utf-8")
        original = self.source.read_bytes()
        result = self.run_helper()
        self.assertTrue(result["success"], result["message"])
        self.assertEqual(result["dependencyCount"], 2)
        staged = Path(result["preparedSourcePath"])
        self.assertEqual(staged.read_bytes(), original)
        self.assertTrue((staged.parent / "modules" / "feature.gph").is_file())
        self.assertEqual(self.source.read_bytes(), original)
        self.assertFalse((staged.parent / "ps5.gph").exists())

    def test_rejects_dependency_outside_source_root(self):
        (self.temp / "outside.gph").write_text("// outside\n", encoding="utf-8")
        self.source.write_text('#include "../outside.gph"\nmain { }\n', encoding="utf-8")
        result = self.run_helper()
        self.assertFalse(result["success"])
        self.assertIn("escapes", result["message"])

    def test_rejects_absolute_dependency(self):
        self.source.write_text('#include "C:/outside.gph"\nmain { }\n', encoding="utf-8")
        result = self.run_helper()
        self.assertFalse(result["success"])
        self.assertIn("Absolute", result["message"])

    def test_missing_include_is_not_silently_dropped(self):
        self.source.write_text('#include "missing.gph"\nmain { }\n', encoding="utf-8")
        result = self.run_helper()
        self.assertFalse(result["success"])

    def test_comments_do_not_create_dependencies(self):
        self.source.write_text('/*\n#include "missing.gph"\n*/\n// #include "missing2.gph"\nmain { }\n', encoding="utf-8")
        result = self.run_helper()
        self.assertTrue(result["success"], result["message"])
        self.assertEqual(result["dependencyCount"], 0)

    def test_rejects_bytecode_as_source(self):
        binary = self.project / "sample.gbc"
        binary.write_bytes(b"not source")
        result = self.run_helper(source=binary)
        self.assertFalse(result["success"])
        self.assertIn(".gpc", result["message"])

    def test_changed_staged_include_fails_before_compiler_start(self):
        (self.project / "feature.gph").write_text("// first\n", encoding="utf-8")
        self.source.write_text('#include "feature.gph"\nmain { }\n', encoding="utf-8")
        prepared = self.run_helper()
        staged = Path(prepared["preparedSourcePath"])
        include = staged.parent / "feature.gph"
        include.chmod(stat.S_IWRITE)
        include.write_text("// changed after review\n", encoding="utf-8")
        result = self.run_helper("Compile", staged)
        self.assertFalse(result["success"])
        self.assertIn("changed", result["message"])

    def test_changed_vendor_header_fails_before_compiler_start(self):
        header = self.vendor / "include" / "ps5.gph"
        header.write_text("// first\n", encoding="utf-8")
        self.source.write_text('#include <ps5.gph>\nmain { }\n', encoding="utf-8")
        prepared = self.run_helper()
        header.write_text("// changed\n", encoding="utf-8")
        result = self.run_helper("Compile", prepared["preparedSourcePath"])
        self.assertFalse(result["success"])
        self.assertIn("changed", result["message"])

    def test_reviewed_package_hash_is_checked_before_programmer_start(self):
        prepared = self.run_helper()
        result = self.run_helper("ProgramSlot", prepared["preparedSourcePath"],
                                 ExpectedSourceHash=prepared["sourceHash"],
                                 ExpectedPackageHash="0" * 64, ExpectedBytecodeHash="0" * 64,
                                 ExpectedCompilerHash="0" * 64, ExpectedSlotFingerprint="0" * 64)
        self.assertFalse(result["success"])
        self.assertIn("package hash", result["message"])

    def test_source_size_is_bounded(self):
        self.source.write_bytes(b"x" * (1024 * 1024 + 1))
        result = self.run_helper()
        self.assertFalse(result["success"])
        self.assertIn("1 MiB", result["message"])

    def test_import_lock_is_shared_across_vendor_paths(self):
        other = self.temp / 'other-vendor'
        other.mkdir()
        target = other / 'Gtuner.exe'
        target.write_bytes(self.exe.read_bytes())
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        kernel.CreateMutexW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR]
        kernel.CreateMutexW.restype = wintypes.HANDLE
        kernel.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
        kernel.ReleaseMutex.argtypes = [wintypes.HANDLE]
        kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        mutex = kernel.CreateMutexW(None, False, 'Local\\ApolloGtunerImport')
        self.assertTrue(mutex)
        acquired = kernel.WaitForSingleObject(mutex, 0) in (0, 0x80)
        try:
            self.assertTrue(acquired, 'Another real import is running during this boundary test')
            for alias in (str(self.exe).upper(), str(target)):
                self.exe = Path(alias)
                result = self.run_helper('InspectSlots')
                self.assertFalse(result['success'])
                self.assertIn('Another GPC import operation', result['message'])
                self.assertFalse((self.temp / 'GtunerImport').exists())
        finally:
            if acquired:
                kernel.ReleaseMutex(mutex)
            kernel.CloseHandle(mutex)


if __name__ == "__main__":
    unittest.main()
