"""Independent assembler for the observed Titan Two GPC2 instruction subset.

Encodings come from the public compiler's assembly listings and corresponding
bytecode for original Apollo sources. No vendor executable or DLL is loaded.
This module performs no device I/O. See docs/titan-independent-toolchain.md.
"""
from __future__ import annotations

import json
from pathlib import Path
import re


class CompileError(ValueError):
    pass


OPCODES = json.loads(Path(__file__).with_name("opcodes.json").read_text("utf-8"))
MAX_PROGRAM = 8192


def assemble(source: str) -> bytes:
    if len(source) > 2_000_000:
        raise CompileError("Assembly exceeds the source size limit")
    output = bytearray()
    labels: dict[str, int] = {}
    fixups: list[tuple[int, str, int]] = []
    for number, raw in enumerate(source.splitlines(), 1):
        raw = raw.split(";", 1)[0].strip()
        if not raw:
            continue
        match = re.fullmatch(r"(?:([A-Za-z_0-9]+):)?\s*([A-Z0-9!]+)?(?:\s+(.*))?", raw)
        if not match:
            raise CompileError(f"Assembly line {number}: invalid instruction")
        label, op, args = match.groups()
        if label:
            if label in labels:
                raise CompileError(f"Assembly line {number}: duplicate label {label}")
            labels[label] = len(output)
        if not op:
            continue
        args = args or ""
        if op in ("META", "DATA"):
            if not re.fullmatch(r"(?:[0-9A-Fa-f]{2})+", args):
                raise CompileError(f"Assembly line {number}: invalid data")
            output.extend(bytes.fromhex(args))
        else:
            if op not in OPCODES:
                raise CompileError(f"Assembly line {number}: unsupported instruction {op}")
            spec = OPCODES[op]
            values = args.split(",") if args else []
            if len(values) != len(spec["widths"]):
                raise CompileError(f"Assembly line {number}: wrong operand count for {op}")
            output.append(spec["code"])
            for value, width in zip(values, spec["widths"]):
                value = value.strip()
                if re.fullmatch(r"<[A-Za-z_0-9]+>", value) and width == 2:
                    fixups.append((len(output), value[1:-1], number))
                    output.extend(b"\0\0")
                elif re.fullmatch(r"[0-9A-Fa-f]{" + str(width * 2) + r"}", value):
                    output.extend(bytes.fromhex(value))
                else:
                    raise CompileError(f"Assembly line {number}: invalid {width}-byte operand")
        if len(output) > MAX_PROGRAM:
            raise CompileError(f"Program exceeds {MAX_PROGRAM} bytes")
    for offset, label, number in fixups:
        if label not in labels:
            raise CompileError(f"Assembly line {number}: undefined label {label}")
        output[offset:offset + 2] = labels[label].to_bytes(2, "big")
    if not output:
        raise CompileError("Empty assembly program")
    return bytes(output)
