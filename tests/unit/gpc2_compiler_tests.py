"""Independent golden compiler and import transaction tests; never opens USB."""
import argparse
import hashlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "titan"))
from assembler import CompileError, assemble
from compiler import compile_file
from source import SourceReader
import import_gpc

FIXTURES = ROOT / "tests" / "fixtures" / "gpc2"
PRODUCTS = ("apollo_aim_engine", "apollo_auto_swing", "apollo_fishing", "apollo_green_meter")
META = '#pragma METAINFO("Test", 1, 0, "Apollo")\n'


class CompilerTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def source(self, text):
        path = self.root / "test.gpc"
        path.write_text(META + text, encoding="utf-8")
        return path

    def test_reference_sources_byte_exact(self):
        for name in (*PRODUCTS, "core", "types"):
            with self.subTest(program=name):
                expected = (FIXTURES / (name + ".gbc")).read_bytes()
                actual, _, _ = compile_file(FIXTURES / (name + ".gpc"), int.from_bytes(expected[3:7], "big"))
                self.assertEqual(expected, actual)

    def test_reference_assembly_byte_exact_except_build_timestamp(self):
        for name in (*PRODUCTS, "core", "types"):
            with self.subTest(program=name):
                expected = (FIXTURES / (name + ".gbc")).read_bytes()
                actual = assemble((FIXTURES / (name + ".gps")).read_text("utf-8-sig"))
                self.assertEqual(actual[:3] + actual[7:], expected[:3] + expected[7:])

    def test_current_receivers_compile_reproducibly(self):
        for name in PRODUCTS:
            with self.subTest(program=name):
                path = ROOT / "gpc" / (name + ".gpc")
                image, listing, reader = compile_file(path)
                self.assertEqual(image, assemble(listing))
                self.assertEqual(image, compile_file(path)[0])
                self.assertLessEqual(len(image), 8192)
                self.assertGreater(len(reader.files), 1)

    def test_unknown_features_fail_instead_of_partial_compile(self):
        cases = (
            'main { printf("hello"); }', 'main { combo_run(foo); } combo foo { wait(10); }',
            '#include <vendor.gph>\nmain {}', '#define F(x) x\nmain {}',
            'uint8 data[4]; main {}', 'main {} main {}', 'main {missing();}',
            'int32 f(){return f();} main {f();}', 'void f(){g();} void g(){f();} main{f();}',
            'uint8 a; uint8 a; main{}', 'uint8 a; main {gcv_read(255);}',
            'main{break;}', 'uint8 f(){uint8 a; a=1;} main{}',
            'main {uint8 local;}', 'const uint8 a=300; main{}',
            '#ifdef TRUE\n#else\n#else\n#endif\nmain{}',
            'main{if(set_val(BUTTON_1,0)) set_val(BUTTON_2,0);}',
            'main{!set_val(BUTTON_1,0);}', 'fix32 a; main{a=a&1.0;}',
            '#define A B\n#define B A\nmain{A;}', '#ifdef TRUE\nmain{}',
        )
        for text in cases:
            with self.subTest(source=text), self.assertRaises(CompileError):
                compile_file(self.source(text))

    def test_include_escape_and_recursive_include_rejected(self):
        (self.root / "recursive.gph").write_text('#include "recursive.gph"')
        for name in ("../outside.gph", "recursive.gph", "C:/outside.gph"):
            with self.subTest(include=name), self.assertRaises((CompileError, OSError)):
                compile_file(self.source(f'#include "{name}"\nmain{{}}'))

    def test_large_storage_source_and_assembly_rejected(self):
        with self.assertRaises(CompileError):
            compile_file(self.source("uint32 " + ",".join("a" + str(n) for n in range(260)) + "; main{}"))
        with self.assertRaises(CompileError):
            compile_file(self.source("main{}\n" + " " * 1_048_576))
        for listing in ("JMP <missing>", "A: DONE\nA: DONE", "LCB FFFF", "UNKNOWN", "DATA " + "00" * 8193):
            with self.subTest(listing=listing[:40]), self.assertRaises(CompileError):
                assemble(listing)

    def test_fixture_provenance_hashes(self):
        provenance = json.loads((FIXTURES / "provenance.json").read_text("utf-8"))
        for entry in provenance["artifacts"]:
            self.assertEqual(entry["sha256"], hashlib.sha256((FIXTURES / entry["path"]).read_bytes()).hexdigest())


class ImportTests(unittest.TestCase):
    setUp = CompilerTests.setUp
    source = CompilerTests.source
    def args(self, action, source=None, **kwargs):
        programmer = self.root / "apollo_titan_program.exe"
        if not programmer.exists():
            programmer.write_bytes(b"test executable identity only; never launched")
        values = dict(Action=action, SourcePath=source, ProgrammerPath=programmer,
                      ResultPath=self.root / action / "result.json", Slot=3, AllowReplace=False,
                      ExpectedSourceHash="", ExpectedPackageHash="", ExpectedBytecodeHash="",
                      ExpectedCompilerHash="", ExpectedSlotFingerprint="", ExpectedExistingTitle="")
        return argparse.Namespace(**{**values, **kwargs})

    def test_prepare_compile_without_vendor_or_device(self):
        src = self.source('#include "packet.gph"\nmain {set_val(BUTTON_1,VALUE);}')
        (self.root / "packet.gph").write_text("#define VALUE 0")
        with patch.object(import_gpc, "native", side_effect=AssertionError("Prepare/Compile must not open USB")):
            prepared = import_gpc.execute(self.args("Prepare", src))
            self.assertTrue(prepared["success"])
            copy = Path(prepared["preparedSourcePath"])
            self.assertTrue((copy.parent / "packet.gph").is_file())
            compiled = import_gpc.execute(self.args("Compile", copy))
            self.assertTrue(compiled["compileConfirmed"])
            self.assertEqual(compiled["packageHash"], prepared["packageHash"])
            self.assertEqual(compiled["bytecodeHash"], import_gpc.sha(Path(compiled["bytecodePath"]).read_bytes()))

    def reviewed(self):
        source = self.source("main{}")
        compiled = import_gpc.execute(self.args("Compile", source))
        kwargs = {"Expected" + name[0].upper() + name[1:]: compiled[name]
                  for name in ("sourceHash", "packageHash", "bytecodeHash", "compilerHash")}
        return self.args("ProgramSlot", source, ExpectedSlotFingerprint="a" * 64,
                         ExpectedExistingTitle="Previous v1.00", AllowReplace=True, **kwargs)

    def test_failed_inspection_stays_failed(self):
        with patch.object(import_gpc, "native", return_value={"success": False, "message": "device busy"}):
            result = import_gpc.execute(self.args("InspectSlots"))
            self.assertFalse(result["success"])
            self.assertEqual(result["action"], "InspectSlots")

    def test_native_creates_receipt_directory_and_tracks_uncertain_write(self):
        receipt = self.root / "new" / "native.json"
        def child(*unused, **kwargs):
            self.assertTrue(receipt.parent.is_dir())
            # Simulate a writer that signalled the first write then exited
            # before it could produce a valid completion receipt.
            return argparse.Namespace(stdout=io.StringIO('{"event":"programming_started"}\n'),
                stderr=io.StringIO(""), wait=lambda: 1, returncode=1)
        with patch.object(import_gpc.subprocess, "Popen", side_effect=child), patch.object(import_gpc, "emit"):
            result = import_gpc.native(Path("fixture"), ["--program"], receipt)
        self.assertFalse(result["success"])
        self.assertTrue(result["programmingUncertain"])
        self.assertTrue(result["programmerReleased"])

    def test_mutated_review_never_touches_device(self):
        args = self.reviewed()
        args.SourcePath.write_text(META + "main{set_val(BUTTON_1,0);}")
        with patch.object(import_gpc, "native", side_effect=AssertionError("must reject before USB")):
            with self.assertRaisesRegex(CompileError, "changed since review"):
                import_gpc.execute(args)

    def test_changed_slot_and_missing_replace_authorization_never_write(self):
        for mismatch in ("fingerprint", "title", "permission", "unavailable"):
            with self.subTest(mismatch=mismatch):
                args = self.reviewed()
                row = {"number": 3, "status": "occupied", "title": "Previous v1.00", "fingerprint": "a" * 64}
                if mismatch == "permission":
                    args.AllowReplace = False
                elif mismatch == "unavailable":
                    row["status"] = "unavailable"
                else:
                    row[mismatch] = "changed"
                with patch.object(import_gpc, "native", return_value={"success": True, "slots": [row]}) as native:
                    with self.assertRaises(CompileError):
                        import_gpc.execute(args)
                    self.assertEqual(native.call_count, 1)
                    self.assertEqual(native.call_args.args[1], ["--inspect"])

    def test_hashes_describe_compiled_snapshot_not_reread_file(self):
        source = self.source("main{}")
        original = compile_file(source)
        original_hash = import_gpc.sha(source.read_bytes())
        source.write_text(META + "main{set_val(BUTTON_1,100);}")
        with patch.object(import_gpc, "compile_file", return_value=original):
            result = import_gpc.execute(self.args("Compile", source))
        self.assertEqual(result["sourceHash"], original_hash)
        self.assertEqual(result["bytecodeHash"], import_gpc.sha(original[0]))

    def test_cli_compile_stdlib_only(self):
        src = self.source("main{}")
        args = self.args("Compile", src)
        result = subprocess.run([sys.executable, "-E", "-S", str(ROOT / "tools/titan/import_gpc.py"),
            "-Action", "Compile", "-SourcePath", str(src), "-ProgrammerPath", str(args.ProgrammerPath),
            "-ResultPath", str(args.ResultPath)], capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertTrue(json.loads(args.ResultPath.read_text("utf-8"))["success"])


if __name__ == "__main__":
    unittest.main()
