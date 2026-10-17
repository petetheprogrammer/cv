"""Apollo source preparation, independent compilation and native installation.

Stdlib only. No vendor compiler, DLL, headers, UI automation or admin elevation.
The command/result shape preserves the desktop's reviewed replacement workflow.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import uuid

from assembler import CompileError
from compiler import VERSION, compile_file
from source import SourceReader
from path_security import unredirected


def sha(data):
    return hashlib.sha256(data).hexdigest()


def emit(value):
    print(json.dumps(value), flush=True)


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("x", encoding="utf-8") as file:
        json.dump(value, file, indent=2)


def source_info(path, reader=None):
    path = unredirected(path, file=True)
    if reader is None:
        reader = SourceReader(path.absolute().parent)
        reader.read(path)
    manifest = [{"path": name, "sha256": sha(data)} for name, data in sorted(reader.files.items())]
    return reader, sha(reader.files[path.name]), sha(json.dumps(manifest, separators=(",", ":")).encode())


def compiler_hash(programmer):
    entries = [(p.name, sha(p.read_bytes())) for p in sorted(Path(__file__).parent.iterdir())
               if p.suffix in (".py", ".pyd", ".json")]
    entries.append(("native-programmer", sha(programmer.read_bytes())))
    if hasattr(sys, '_apollo_embedded_modules'):
        entries.append(("embedded-compiler", sha(Path(sys.executable).read_bytes())))
    return sha(json.dumps(entries, separators=(",", ":")).encode())


def native(programmer, arguments, receipt):
    receipt.parent.mkdir(parents=True, exist_ok=True)
    command = [str(programmer), *arguments, "--result", str(receipt)]
    child = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True, encoding="utf-8", errors="replace",
                             creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
    # The native operation has bounded reads/writes and exits on its own. Never
    # terminate an in-progress slot write due to a UI timeout.
    started = False
    for line in child.stdout:
        try:
            event = json.loads(line)
        except ValueError:
            continue
        if event.get("event"):
            started |= event["event"] == "programming_started"
            emit(event)
    errors = child.stderr.read(16000)
    child.wait()
    try:
        if not receipt.is_file() or receipt.stat().st_size > 1_048_576:
            raise ValueError("missing or oversized receipt")
        result = json.loads(receipt.read_text("utf-8"))
        if not isinstance(result, dict) or not isinstance(result.get("success"), bool):
            raise ValueError("invalid receipt")
    except (ValueError, OSError):
        return {"success": False, "programmerReleased": True, "programmingUncertain": started,
                "message": "Native Titan maintenance did not return a valid receipt. " + errors[:1000]}
    if child.returncode != 0:
        result["success"] = False
    if started and not result.get("success"):
        result["programmingUncertain"] = True
    return result


def execute(args):
    result = {"success": False, "action": args.Action, "message": "", "diagnostics": "",
              "compileConfirmed": False, "slots": [], "slotVerification": "unavailable",
              "programmerReleased": True, "vendorHelperUsed": False, "compilerVersion": VERSION}
    if args.ResultPath.exists():
        raise CompileError("Result path already exists")
    programmer = unredirected(args.ProgrammerPath, file=True)
    result["compilerHash"] = compiler_hash(programmer)
    if args.ExpectedCompilerHash and args.ExpectedCompilerHash != result["compilerHash"]:
        raise CompileError("The compiler changed since review")
    if args.Action == "Prepare":
        if args.SourcePath is None or args.SourcePath.suffix.lower() != ".gpc":
            raise CompileError("Select a .gpc source file")
        source = unredirected(args.SourcePath, file=True)
        reader, source_hash, package_hash = source_info(source)
        target = args.ResultPath.parent / "prepared" / uuid.uuid4().hex
        for relative, data in reader.files.items():
            out = target / relative
            out.parent.mkdir(parents=True, exist_ok=True)
            with out.open("xb") as file:
                file.write(data)
        result.update(preparedSourcePath=str(target / source.name), sourceHash=source_hash,
                      packageHash=package_hash, dependencyCount=len(reader.files) - 1,
                      message="Prepared source for Apollo's independent GPC2 compiler.")
    elif args.Action == "InspectSlots":
        result.update(native(programmer, ["--inspect"], args.ResultPath.with_name("native-inspect.json")))
        result["action"] = args.Action
        return result
    else:
        if args.SourcePath is None:
            raise CompileError("SourcePath is required")
        source = unredirected(args.SourcePath, file=True)
        bytecode, assembly, reader = compile_file(source)
        _, source_hash, package_hash = source_info(source, reader)
        for wanted, actual, label in ((args.ExpectedSourceHash, source_hash, "source"),
                                      (args.ExpectedPackageHash, package_hash, "source package")):
            if wanted and wanted != actual:
                raise CompileError("The " + label + " changed since review")
        bytecode_hash = sha(bytecode)
        artifact = source.parent / "compiled" / uuid.uuid4().hex / (source.stem + ".gbc")
        result.update(preparedSourcePath=str(source), sourceHash=source_hash, packageHash=package_hash,
                      bytecodePath=str(artifact), bytecodeHash=bytecode_hash, bytecodeBytes=len(bytecode),
                      compileConfirmed=True)
        if args.Action == "ProgramSlot":
            if not all((args.ExpectedSourceHash, args.ExpectedPackageHash, args.ExpectedBytecodeHash,
                        args.ExpectedCompilerHash, args.ExpectedSlotFingerprint)):
                raise CompileError("Installation requires all reviewed source, package, compiler, image and slot hashes")
            if bytecode_hash != args.ExpectedBytecodeHash:
                raise CompileError("Freshly compiled image does not match the reviewed bytecode")
            if not 1 <= args.Slot <= 3:
                raise CompileError("Direct installation currently supports internal slots 1 to 3")
        artifact.parent.mkdir(parents=True)
        with artifact.open("xb") as file:
            file.write(bytecode)
        artifact.with_suffix(".gps").write_text(assembly, encoding="utf-8")
        write_json(artifact.with_suffix(".receipt.json"), result)
        if args.Action == "Compile":
            result["message"] = f"Compiled {len(bytecode)} bytes with Apollo; Gtuner is not required."
        else:
            before = native(programmer, ["--inspect"], args.ResultPath.with_name("native-before.json"))
            if not before.get("success"):
                return {**result, **before, "action": args.Action}
            slot = next((s for s in before.get("slots", []) if s.get("number") == args.Slot), {})
            if slot.get("fingerprint") != args.ExpectedSlotFingerprint:
                raise CompileError("The Titan or slot changed since review")
            if slot.get("status") == "occupied":
                if not args.AllowReplace or slot.get("title") != args.ExpectedExistingTitle:
                    raise CompileError("Replacing this occupied slot requires its reviewed title and replacement authorization")
            elif slot.get("status") != "empty" or args.AllowReplace:
                raise CompileError("Target slot is unavailable or does not match the replacement request")
            # Retain the original metadata even if the native process fails.
            write_json(args.ResultPath.with_name("before-install.json"), before)
            installed = native(programmer, ["--program", str(artifact), "--slot", str(args.Slot),
                               "--expected-slot", args.ExpectedSlotFingerprint, "--expected-image", bytecode_hash],
                               args.ResultPath.with_name("native-program.json"))
            result.update(installed)
            result["action"] = args.Action
            result["diagnostics"] = "Apollo compiler and native HID installer. Verification checks slot metadata; bytecode readback is not available."
            return result
    result["success"] = True
    result["action"] = args.Action
    if not result["diagnostics"]:
        result["diagnostics"] = result["message"]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-Action", required=True, choices=("Prepare", "Compile", "InspectSlots", "ProgramSlot"))
    parser.add_argument("-ProgrammerPath", required=True, type=Path)
    parser.add_argument("-ResultPath", required=True, type=Path)
    parser.add_argument("-SourcePath", type=Path)
    parser.add_argument("-Slot", type=int, default=1)
    for name in ("ExpectedSourceHash", "ExpectedPackageHash", "ExpectedBytecodeHash", "ExpectedCompilerHash",
                 "ExpectedSlotFingerprint", "ExpectedExistingTitle"):
        parser.add_argument("-" + name, default="")
    parser.add_argument("-AllowReplace", action="store_true")
    args = parser.parse_args()
    args.ResultPath = args.ResultPath.absolute()
    try:
        result = execute(args)
    except (CompileError, OSError, ValueError, RecursionError) as error:
        result = {"success": False, "action": args.Action, "message": str(error), "diagnostics": str(error),
                  "programmerReleased": True, "vendorHelperUsed": False}
    try:
        write_json(args.ResultPath, result)
    except OSError as error:
        result["success"] = False
        result["message"] = "Could not save the import receipt: " + str(error)
    emit(result)
    return 0 if result.get("success") else 1


if __name__ == "__main__":
    raise SystemExit(main())
