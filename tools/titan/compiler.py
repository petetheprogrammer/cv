"""Independent, fail-closed GPC2-subset compiler. No Gtuner dependency.

The experimental backend covers Apollo's four receiver sources. Device writes
are deliberately outside this compiler; successful compilation is not hardware
validation. The CLI writes a candidate image, assembly and a provenance receipt.
"""
from __future__ import annotations

import argparse
from dataclasses import dataclass, field
import hashlib
import json
from pathlib import Path
import sys

from assembler import CompileError, OPCODES, assemble
from source import Node, Parser, SourceReader, TYPES, number

VERSION = "apollo-gpc2-subset/0.1"


@dataclass
class Variable:
    typ: str
    address: int
    node: Node
    data: bytes | None = None
    label: str | None = None
    constant: int | None = None


@dataclass
class Function:
    node: Node
    label: str
    variables: dict[str, Variable] = field(default_factory=dict)
    frame: int = 0
    calls: set[str] = field(default_factory=set)


def align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


class Compiler:
    def __init__(self, nodes, metadata, stamp=0):
        self.nodes, self.metadata, self.stamp = nodes, metadata, stamp
        self.lines: list[str] = []
        self.globals: dict[str, Variable] = {}
        self.functions: dict[str, Function] = {}
        self.frame = 0
        self.current: Function | None = None
        self.labels = 0
        self.loops = []
        self.entries = {}

    def label(self):
        self.labels += 1
        return f"L{self.labels:04X}"

    def mark(self, label):
        self.lines.append(label + ":")

    def emit(self, op, *args):
        if op not in OPCODES:
            raise CompileError("Unverified target instruction " + op)
        spec = OPCODES[op]
        if len(args) != len(spec["widths"]):
            raise CompileError("Internal operand count error for " + op)
        parts = []
        for value, width in zip(args, spec["widths"]):
            if isinstance(value, str):
                parts.append("<" + value + ">")
            else:
                if not 0 <= value < 1 << (width * 8):
                    raise CompileError("Instruction operand out of range")
                parts.append(f"{value:0{width * 2}X}")
        self.lines.append("\t" + op + ("\t" + ",".join(parts) if parts else ""))

    def literal(self, value, typ="int32"):
        if typ == "fix32":
            self.emit("LCD", value & 0xffffffff)
        elif 0 <= value <= 255:
            self.emit("LCB", value)
        elif -128 <= value < 0:
            self.emit("LCB!", value & 255)
        elif 0 <= value <= 65535:
            self.emit("LCW", value)
        elif -32768 <= value < 0:
            self.emit("LCW!", value & 65535)
        else:
            self.emit("LCD", value & 0xffffffff)

    def constant(self, node):
        if node.kind == "number":
            return number(node.args[0])
        if node.kind == "name":
            var = self.globals.get(node.args[0])
            if var and var.constant is not None:
                return var.constant, var.typ
        if node.kind == "unary" and node.args[0] in ("+", "-", "~", "!"):
            value, typ = self.constant(node.args[1])
            op = node.args[0]
            return {"+": lambda: value, "-": lambda: -value,
                    "~": lambda: ~value, "!": lambda: int(not value)}[op](), "bool" if op == "!" else typ
        raise node.token.error("A literal constant is required here")

    def declare(self, node, variables, frame):
        typ, name, initial, const, array = node.args
        if typ == "void" or name in variables or name in self.functions:
            raise node.token.error("Invalid or duplicate declaration " + name)
        if const:
            if not initial:
                raise node.token.error("const requires an initializer")
            if array:
                if self.current or typ != "uint8" or initial.kind != "list":
                    raise node.token.error("Only global const uint8 arrays are supported")
                data = []
                for element in initial.args:
                    value, kind = self.constant(element)
                    if kind == "fix32" or not 0 <= value <= 255:
                        raise element.token.error("Array value is outside uint8 range")
                    data.append(value)
                if not data or len(data) > 255:
                    raise node.token.error("Constant array must have 1 to 255 elements")
                if array.kind != "unsized" and self.constant(array)[0] != len(data):
                    raise node.token.error("Constant array length does not match initializer")
                variables[name] = Variable(typ, 0, node, bytes(data), self.label())
            else:
                value, kind = self.constant(initial)
                if (typ == "fix32") != (kind == "fix32"):
                    raise node.token.error("Constant initializer requires a matching numeric type")
                width, signed = TYPES[typ]
                minimum = -(1 << (width * 8 - 1)) if signed else 0
                maximum = (1 << (width * 8 - int(signed))) - 1
                if not minimum <= value <= maximum:
                    raise node.token.error("Constant initializer is outside its declared type")
                variables[name] = Variable(typ, 0, node, constant=value)
            return frame
        if array:
            raise node.token.error("Mutable arrays are not supported by this compiler version")
        size = TYPES[typ][0]
        frame = align(frame + size, size)
        variables[name] = Variable(typ, (0x10000 if self.current else 0x2400) - frame, node)
        return frame

    def collect_locals(self, node, function):
        if node.kind == "decl":
            function.frame = self.declare(node, function.variables, function.frame)
        for arg in node.args:
            if isinstance(arg, Node):
                self.collect_locals(arg, function)

    def lookup(self, node):
        if node.kind != "name":
            raise node.token.error("A scalar variable is required")
        name = node.args[0]
        local = self.current.variables if self.current else {}
        var = local.get(name, self.globals.get(name))
        if not var:
            raise node.token.error("Unknown variable " + name)
        return var

    def mutable(self, node):
        var = self.lookup(node)
        if var.data is not None or var.constant is not None:
            raise node.token.error("Cannot write a constant")
        return var

    def load(self, var):
        if var.constant is not None:
            self.literal(var.constant, var.typ)
        elif var.data is not None:
            raise var.node.token.error("Array needs an index")
        else:
            size, signed = TYPES[var.typ]
            self.emit({1: "LDB", 2: "LDW", 4: "LDD"}[size] + ("!" if signed and size < 4 else ""), var.address)

    def store(self, var, relative=None):
        op = {1: "STB", 2: "STW", 4: "STD"}[TYPES[var.typ][0]]
        self.emit(op + ("R" if relative is not None else ""), var.address if relative is None else relative)

    def typeof(self, node):
        kind, args = node.kind, node.args
        if kind == "number":
            return number(args[0])[1]
        if kind == "name":
            return self.lookup(node).typ
        if kind == "cast":
            return args[0]
        if kind == "index":
            return self.lookup(args[0]).typ
        if kind in ("unary", "postfix"):
            if self.typeof(args[1]) == "void":
                raise node.token.error("void value cannot be used by a unary operator")
            return "bool" if args[0] == "!" else self.typeof(args[1])
        if kind == "conditional":
            if self.typeof(args[0]) == "void":
                raise node.token.error("Condition cannot be void")
            return self.common(args[1], args[2])
        if kind == "binary":
            op, left, right = args
            if op in ("==", "!=", ">", "<", ">=", "<=", "&&", "||"):
                return "bool"
            if op == "=" or op.endswith("=") and op not in ("<=", ">=", "!=", "=="):
                return self.typeof(left)
            return self.common(left, right)
        if kind == "call":
            name = args[0]
            if name in self.functions:
                return self.functions[name].node.args[0]
            if name in ("get_actual", "get_val"):
                return "fix32"
            if name in ("gcv_ready", "event_active", "event_release"):
                return "bool"
            if name == "elapsed_time":
                return "uint32"
            if name == "gcv_read":
                return "uint8" if len(args[1]) == 1 else "void"
            if name == "set_val":
                return "void"
            if name == "clamp" and args[1]:
                return self.typeof(args[1][0])
            raise node.token.error("Unsupported function " + name)
        raise node.token.error("Unsupported expression kind " + kind)

    def common(self, left, right):
        a, b = self.typeof(left), self.typeof(right)
        if "void" in (a, b):
            raise left.token.error("void value cannot be used in an expression")
        if "fix32" in (a, b):
            if a != b:
                raise left.token.error("Explicit cast required between integers and fix32")
            return a
        # GPC comparisons with a nonnegative integer literal follow the other
        # operand's signedness, rather than C's default int promotion.
        if left.kind == "number" and right.kind != "number":
            return b
        if right.kind == "number" and left.kind != "number":
            return a
        return "int32" if TYPES[a][1] or TYPES[b][1] else "uint32"

    def convert(self, source, target, node, explicit=False):
        if source == "void" or target == "void":
            raise node.token.error("Invalid void conversion")
        if source == target:
            return
        if target == "fix32" or source == "fix32":
            if not explicit:
                raise node.token.error("Explicit cast required between integers and fix32")
            self.emit("ITOF" if target == "fix32" else "FTOI")
            return
        if (explicit and TYPES[target][0] <= TYPES[source][0] and TYPES[target][0] < 4
                and TYPES[target][1] != TYPES[source][1]):
            self.emit(("ITO" if TYPES[source][1] else "UTO") + ("B" if TYPES[target][0] == 1 else "W"))

    def expr(self, node, keep=True):
        kind, args = node.kind, node.args
        typ = self.typeof(node)
        if kind == "number":
            value, typ = number(args[0]); self.literal(value, typ)
        elif kind == "name":
            self.load(self.lookup(node))
        elif kind == "index":
            var = self.lookup(args[0])
            if var.data is None:
                raise node.token.error("Only constant uint8 array indexing is supported")
            if self.typeof(args[1]) in ("fix32", "void"):
                raise node.token.error("Array index must be an integer")
            self.emit("LCW!", var.label); self.expr(args[1]); self.emit("ADD"); self.emit("LDBI")
        elif kind == "cast":
            self.expr(args[1]); self.convert(self.typeof(args[1]), args[0], node, True)
        elif kind in ("unary", "postfix"):
            op, value = args
            if op in ("++", "--"):
                var = self.mutable(value)
                instruction = ("INC" if op == "++" else "DEC") + {1: "B", 2: "W", 4: "D"}[TYPES[var.typ][0]]
                if var.typ != "fix32" and var.address < 0x8000 and instruction in OPCODES:
                    if kind == "postfix":
                        self.load(var)
                    self.emit(instruction, 0x81, var.address)
                    if kind == "unary" and keep:
                        self.load(var)
                    if kind == "postfix" and not keep:
                        self.emit("POP")
                    return
                if kind == "postfix" and keep:
                    self.load(var)
                self.load(var); self.literal(65536 if var.typ == "fix32" else 1, var.typ)
                self.emit("ADD" if op == "++" else "SUB"); self.store(var)
                if kind == "unary" and keep:
                    self.load(var)
                return
            if op == "&":
                raise node.token.error("Address-of is only supported as a gcv_read output argument")
            if value.kind == "number" and op in ("+", "-"):
                raw, value_type = self.constant(node)
                self.literal(raw, value_type)
                if not keep:
                    self.emit("POP")
                return
            self.expr(value)
            if op != "+":
                self.emit({"!": "NEG", "~": "COMP", "-": "INV"}[op])
        elif kind == "conditional":
            otherwise, done = self.label(), self.label()
            self.expr(args[0]); self.emit("BRZ", otherwise)
            self.expr(args[1]); self.emit("JMP", done); self.mark(otherwise)
            self.expr(args[2]); self.mark(done)
        elif kind == "binary":
            op, left, right = args
            if op in ("=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>="):
                var = self.mutable(left)
                value = right if op == "=" else Node("binary", [op[:-1], left, right], node.token)
                self.expr(value); self.convert(self.typeof(value), var.typ, node)
                self.store(var)
                if keep:
                    self.load(var)
                return
            if op in ("&&", "||"):
                self.common(left, right)
                done = self.label()
                self.expr(left); self.emit("JMPZ" if op == "&&" else "JMPNZ", done)
                self.expr(right); self.emit("AND" if op == "&&" else "OR"); self.mark(done)
            else:
                common = self.common(left, right)
                if common == "fix32" and op in ("%", "<<", ">>", "&", "|", "^"):
                    raise node.token.error("Bitwise, shift and remainder operations require integers")
                self.expr(left); self.expr(right)
                signed = TYPES[common][1]
                instruction = {"+": "ADD", "-": "SUB", "*": "MULF" if common == "fix32" else "MUL",
                               "/": "DIVF" if common == "fix32" else "DIV!" if signed else "DIV",
                               "%": "MOD!" if signed else "MOD", "<<": "SL", ">>": "SR!" if signed else "SR",
                               "&": "ANDB", "|": "ORB", "^": "XORB", "==": "EQ", "!=": "NE"}.get(op)
                if op in ("<", "<=", ">", ">="):
                    instruction = {"<": "LT", "<=": "LE", ">": "GT", ">=": "GE"}[op] + ("!" if signed else "")
                if not instruction:
                    raise node.token.error("Unsupported operator " + op)
                self.emit(instruction)
        elif kind == "call":
            self.call(node)
        else:
            raise node.token.error("Unsupported expression " + kind)
        if not keep and typ != "void":
            self.emit("POP")

    def call(self, node):
        name, args = node.args
        if name in self.functions:
            fn = self.functions[name]
            params = fn.node.args[2]
            if len(args) != len(params):
                raise node.token.error("Wrong argument count for " + name)
            if self.current:
                self.current.calls.add(name)
            self.emit("AMEM", fn.frame + 4)
            for arg, decl in zip(args, params):
                var = fn.variables[decl.args[1]]
                self.expr(arg); self.convert(self.typeof(arg), var.typ, arg)
                self.store(var, fn.frame + var.address - 0x10000)
            self.emit("CALL", fn.label, fn.frame)
            return
        counts = {"get_actual": (1,), "get_val": (1,), "event_active": (1,), "event_release": (1,),
                  "set_val": (2,), "gcv_ready": (0,), "gcv_read": (1, 2), "elapsed_time": (0,), "clamp": (3,)}
        if name not in counts or len(args) not in counts[name]:
            raise node.token.error("Unsupported function or argument count: " + name)
        if name == "gcv_read":
            if len(args) == 1:
                value, typ = self.constant(args[0])
                if typ == "fix32" or not 0 <= value <= 254:
                    raise node.token.error("gcv_read scalar offset must be a byte constant")
                self.emit("CVR", value)
            else:
                if args[1].kind != "unary" or args[1].args[0] != "&":
                    raise node.token.error("gcv_read requires &variable")
                var = self.mutable(args[1].args[1])
                if var.address >= 0x8000:
                    raise node.token.error("gcv_read into local variables is not verified")
                if self.typeof(args[0]) in ("fix32", "void"):
                    raise node.token.error("gcv_read requires an integer byte offset")
                self.expr(args[0]); self.emit("LCW!", var.address)
                self.emit({1: "CVRB", 2: "CVRW", 4: "CVRD"}[TYPES[var.typ][0]])
            return
        if any(self.typeof(arg) == "void" for arg in args):
            raise node.token.error("Function argument cannot be void")
        if name in ("get_actual", "get_val", "event_active", "event_release", "set_val") and self.typeof(args[0]) == "fix32":
            raise node.token.error("Controller identifier must be an integer")
        if name == "clamp":
            self.common(args[0], args[1]); self.common(args[0], args[2])
        for arg in args:
            self.expr(arg)
        if name == "set_val":
            self.emit("SVAL" if self.typeof(args[1]) == "fix32" else "SVALI")
        else:
            self.emit({"get_actual": "GVALA", "get_val": "GVAL", "event_active": "EVACT",
                       "event_release": "EVRES", "gcv_ready": "CVRDY", "elapsed_time": "ELPTM",
                       "clamp": "CLAMP"}[name])

    def statement(self, node):
        kind, args = node.kind, node.args
        if kind == "block":
            for child in args:
                self.statement(child)
        elif kind == "expr":
            self.expr(args[0], False)
        elif kind == "decl":
            if args[2] is not None and not args[3]:
                var = self.lookup(Node("name", [args[1]], node.token))
                self.expr(args[2]); self.convert(self.typeof(args[2]), var.typ, node); self.store(var)
        elif kind == "if":
            if self.typeof(args[0]) == "void":
                raise node.token.error("Condition cannot be void")
            otherwise, done = self.label(), self.label()
            self.expr(args[0]); self.emit("BRZ", otherwise); self.statement(args[1])
            if args[2] is not None:
                self.emit("JMP", done)
            self.mark(otherwise)
            if args[2] is not None:
                self.statement(args[2]); self.mark(done)
        elif kind in ("while", "for"):
            start, step_label, done = self.label(), self.label(), self.label()
            init, cond, step, body = args if kind == "for" else (None, args[0], None, args[1])
            if init:
                self.expr(init, False)
            self.mark(start)
            if cond:
                if self.typeof(cond) == "void":
                    raise node.token.error("Condition cannot be void")
                self.expr(cond); self.emit("BRZ", done)
            self.loops.append((step_label, done)); self.statement(body); self.loops.pop()
            self.mark(step_label)
            if step:
                self.expr(step, False)
            self.emit("JMP", start); self.mark(done)
        elif kind in ("break", "continue"):
            if not self.loops:
                raise node.token.error(kind + " outside loop")
            self.emit("JMP", self.loops[-1][0 if kind == "continue" else 1])
        elif kind == "return":
            if not self.current:
                raise node.token.error("return outside function")
            typ = self.current.node.args[0]
            if args[0] is None:
                if typ != "void":
                    raise node.token.error("Return value required")
                self.emit("RET")
            else:
                if typ == "void":
                    raise node.token.error("void function cannot return a value")
                self.expr(args[0]); self.convert(self.typeof(args[0]), typ, node); self.emit("VRET")
        else:
            raise node.token.error("Unsupported statement " + kind)

    def compile(self):
        if self.metadata is None:
            raise CompileError("A literal #pragma METAINFO is required")
        for node in self.nodes:
            if node.kind == "decl":
                self.frame = self.declare(node, self.globals, self.frame)
            elif node.kind == "function":
                name = node.args[1]
                if name in self.functions or name in self.globals:
                    raise node.token.error("Duplicate function " + name)
                self.functions[name] = Function(node, self.label())
            elif node.kind in ("main", "init"):
                if node.kind in self.entries:
                    raise node.token.error("Duplicate " + node.kind)
                self.entries[node.kind] = node
        if "main" not in self.entries:
            raise CompileError("A main block is required")
        def depth(node):
            def children(args):
                for arg in args:
                    if isinstance(arg, Node):
                        yield arg
                    elif isinstance(arg, list):
                        yield from children(arg)
            return 1 + max((depth(arg) for arg in children(node.args)), default=0)
        def reject_entry_declarations(node):
            if node.kind == "decl":
                raise node.token.error("Declare main/init variables at file scope")
            for arg in node.args:
                if isinstance(arg, Node):
                    reject_entry_declarations(arg)
        for entry in self.entries.values():
            reject_entry_declarations(entry)
        if max(depth(node) for node in self.nodes) > 48:
            raise CompileError("Expression/block nesting exceeds 48 levels")
        self.frame = align(self.frame, 4)
        if self.frame > 1024:
            raise CompileError("Static storage exceeds 1024 bytes")
        for function in self.functions.values():
            self.current = function
            for param in function.node.args[2]:
                function.frame = self.declare(param, function.variables, function.frame)
            self.collect_locals(function.node.args[3], function)
            function.frame = align(function.frame, 4)
            if function.frame > 252:
                raise function.node.token.error("Function frame exceeds 252 bytes")
        self.current = None
        start = self.label()
        title, major, minor, author = self.metadata
        meta = self.stamp.to_bytes(4, "big") + title.encode("utf-8") + b"\0" + bytes((major, minor)) + author.encode("utf-8") + b"\0"
        self.emit("JMP", start); self.lines.append("\tMETA\t" + meta.hex().upper())
        for var in self.globals.values():
            if var.data is not None:
                self.mark(var.label); self.lines.append("\tDATA\t" + var.data.hex().upper())
        self.mark(start)
        if self.frame:
            self.emit("AMEM", self.frame)
        for node in self.nodes:
            if node.kind == "decl":
                self.statement(node)
        if "init" in self.entries:
            self.statement(self.entries["init"].args[0])
        self.emit("MAIN"); self.statement(self.entries["main"].args[0]); self.emit("DONE")
        for function in self.functions.values():
            self.current = function
            self.mark(function.label); self.statement(function.node.args[3])
            # Explicit terminal return is required for value functions. The
            # receiver sources all provide one; silently inventing a return
            # value would hide a programmer error.
            body = function.node.args[3]
            if function.node.args[0] == "void":
                self.emit("RET")
            elif body.kind != "block" or not body.args or body.args[-1].kind != "return":
                raise function.node.token.error("Value function must end in an explicit return")
        self.current = None
        def check_calls(name, active):
            if name in active:
                raise CompileError("Recursive calls are not supported: " + name)
            if len(active) > 32:
                raise CompileError("Call nesting exceeds 32 functions")
            fn = self.functions[name]
            return fn.frame + 4 + depth(fn.node.args[3]) * 4 + max((check_calls(child, active | {name}) for child in fn.calls), default=0)
        stack = max((check_calls(name, set()) for name in self.functions), default=0)
        if self.frame + stack + 256 > 1024:
            raise CompileError("Static storage and call frames leave insufficient evaluation stack")
        assembly = "\n".join(self.lines) + "\n"
        return assemble(assembly), assembly


def compile_file(path: Path, stamp=0):
    reader = SourceReader(path.absolute().parent)
    try:
        tree = Parser(reader.read(path)).program()
        engine = Compiler(tree, reader.metadata, stamp)
        bytecode, assembly = engine.compile()
    except RecursionError as error:
        raise CompileError("Source nesting exceeds the compiler limit") from error
    return bytecode, assembly, reader


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--stamp", type=lambda x: int(x, 0), default=0,
                        help="Explicit uint32 metadata stamp; default 0 for reproducible builds")
    args = parser.parse_args()
    try:
        if not 0 <= args.stamp <= 0xffffffff:
            raise CompileError("Metadata stamp must be uint32")
        result, assembly, reader = compile_file(args.source, args.stamp)
        out = args.output.absolute()
        paths = (out, out.with_suffix(".gps"), out.with_suffix(".receipt.json"))
        if len(set(paths)) != 3 or any(p.exists() for p in paths):
            raise CompileError("Use a new .gbc output filename; existing artifacts are never overwritten")
        if out.suffix.lower() != ".gbc":
            raise CompileError("Output must end with .gbc")
        out.parent.mkdir(parents=True, exist_ok=True)
        receipt = {"compiler": VERSION, "experimental": True, "hardware_verified": False,
                   "vendor_runtime_used": False, "bytecode_bytes": len(result),
                   "sha256": hashlib.sha256(result).hexdigest(), "metadata": reader.metadata,
                   "inputs": {k: hashlib.sha256(v).hexdigest() for k, v in sorted(reader.files.items())},
                   "compiler_files": {p.name: hashlib.sha256(p.read_bytes()).hexdigest()
                                      for p in sorted(Path(__file__).parent.iterdir()) if p.suffix in (".py", ".pyd", ".json")}}
        if hasattr(sys, '_apollo_embedded_modules'):
            receipt['compiler_files']['embedded-compiler'] = hashlib.sha256(Path(sys.executable).read_bytes()).hexdigest()
        with out.open("xb") as file:
            file.write(result)
        with paths[1].open("x", encoding="utf-8") as file:
            file.write(assembly)
        with paths[2].open("x", encoding="utf-8") as file:
            json.dump(receipt, file, indent=2)
        print(json.dumps(receipt))
        return 0
    except (CompileError, OSError, ValueError) as error:
        print(json.dumps({"success": False, "message": str(error)}), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
