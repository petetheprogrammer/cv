"""Bounded GPC2 source reader and parser for Apollo's independent toolchain.

This is an explicit subset, not a claim of general GPC2 compatibility. Unknown
directives and syntax fail compilation instead of being silently discarded.
"""
from __future__ import annotations

from dataclasses import dataclass
from decimal import Decimal
import re
from pathlib import Path

from assembler import CompileError


TYPES = {"bool": (1, False), "uint8": (1, False), "int8": (1, True),
         "uint16": (2, False), "int16": (2, True), "uint32": (4, False),
         "int32": (4, True), "fix32": (4, True), "void": (0, False)}
ALIASES = {"int": "int16"}
# Independently declared public GPC2 control identifiers; no vendor header is
# needed or copied into an Apollo release.
CONSTANTS = {"FALSE": "0", "TRUE": "1", "NULL": "0"}
CONSTANTS.update({f"BUTTON_{i}": str(i - 1) for i in range(1, 22)})
CONSTANTS.update({"STICK_1_X": "21", "STICK_1_Y": "22", "STICK_2_X": "23", "STICK_2_Y": "24"})
PS4 = dict(zip(("PS", "TOUCH", "OPTIONS", "R1", "R2", "R3", "L1", "L2", "L3", "UP",
                "DOWN", "LEFT", "RIGHT", "TRIANGLE", "CIRCLE", "CROSS", "SQUARE", "SHARE",
                "RX", "RY", "LX", "LY"), list(range(18)) + [21, 22, 23, 24]))


@dataclass(frozen=True)
class Token:
    value: str
    file: str
    line: int

    def error(self, message: str):
        return CompileError(f"{self.file}:{self.line}: {message}")


@dataclass
class Node:
    kind: str
    args: list
    token: Token


LEX = re.compile(r'\s+|//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'
                 r'0[xX][0-9a-fA-F]+|(?:\d+\.\d*|\.\d+|\d+)|'
                 r'[A-Za-z_][A-Za-z_0-9]*|<<=|>>=|==|!=|<=|>=|&&|\|\||<<|>>|'
                 r'\+\+|--|[+*/%&|^\-]=|[{}()\[\];,:?~!+*/%&|^<>=.\-]', re.S)


def lex(text: str, name: str) -> list[Token]:
    result = []
    pos, line = 0, 1
    while pos < len(text):
        match = LEX.match(text, pos)
        if not match:
            raise CompileError(f"{name}:{line}: unexpected character {text[pos]!r}")
        value = match.group()
        if not value.isspace() and not value.startswith(("//", "/*")):
            result.append(Token(value, name, line))
        line += value.count("\n")
        pos = match.end()
    return result


class SourceReader:
    def __init__(self, root: Path):
        self.root = root.resolve(strict=True)
        self.macros = dict(CONSTANTS)
        self.files: dict[str, bytes] = {}
        self.metadata = None
        self.active_files: list[Path] = []

    def read(self, path: Path) -> list[Token]:
        if len(self.active_files) >= 32:
            raise CompileError("Include nesting exceeds 32 files")
        original = path.absolute()
        path = original.resolve(strict=True)
        if path != original or not path.is_relative_to(self.root) or not path.is_file():
            raise CompileError("Includes must be regular files inside the source directory")
        if path in self.active_files:
            raise CompileError("Recursive include: " + str(path))
        data = path.read_bytes()
        name = path.relative_to(self.root).as_posix()
        self.files[name] = data
        if len(data) > 1_048_576 or len(self.files) > 128 or sum(map(len, self.files.values())) > 16_777_216:
            raise CompileError("Source package exceeds compilation limits")
        try:
            text = data.decode("utf-8-sig")
        except UnicodeError as e:
            raise CompileError(f"{name}: source must be UTF-8") from e
        # Preserve line numbers while preventing directives inside comments.
        text = re.sub(r'"(?:\\.|[^"\\])*"|/\*.*?\*/|//[^\n]*',
                      lambda m: ("\n" * m.group().count("\n")) if m.group().startswith("/") else m.group(),
                      text, flags=re.S)
        result, enabled, seen_else = [], [True], [False]
        self.active_files.append(path)
        try:
            for line_number, line in enumerate(text.splitlines(), 1):
                tok = Token("", name, line_number)
                directive = re.match(r"\s*#\s*(\w+)\s*(.*)", line)
                if directive:
                    command, value = directive.groups()
                    if command in ("ifdef", "ifndef"):
                        if not re.fullmatch(r"\w+", value):
                            raise tok.error("Expected one macro name")
                        found = value in self.macros
                        enabled.append(enabled[-1] and (found if command == "ifdef" else not found))
                        seen_else.append(False)
                    elif command == "endif":
                        if len(enabled) == 1 or value:
                            raise tok.error("Unmatched #endif")
                        enabled.pop()
                        seen_else.pop()
                    elif command == "else":
                        if len(enabled) == 1 or value or seen_else[-1]:
                            raise tok.error("Unmatched #else")
                        seen_else[-1] = True
                        enabled[-1] = enabled[-2] and not enabled[-1]
                    elif not enabled[-1]:
                        continue
                    elif command == "define":
                        match = re.fullmatch(r"([A-Za-z_]\w*)(?:\s+(.*))?", value)
                        if not match:
                            raise tok.error("Function-like macros are not supported")
                        self.macros[match[1]] = match[2] or ""
                    elif command == "include":
                        match = re.fullmatch(r'"([^"\r\n]+)"|<([^>\r\n]+)>', value)
                        if not match:
                            raise tok.error("Expected a literal include path")
                        if match[2]:
                            if match[2] != "ps4.gph":
                                raise tok.error("Unsupported standard header " + match[2])
                            self.macros.update({"PS4_" + k: str(v) for k, v in PS4.items()})
                        else:
                            if any(c in match[1] for c in (":", "\\")) or Path(match[1]).is_absolute():
                                raise tok.error("Invalid include path")
                            result.extend(self.read(path.parent / match[1]))
                    elif command == "pragma":
                        match = re.fullmatch(r'METAINFO\(\s*"([^"\x00-\x1f]+)"\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*"([^"\x00-\x1f]+)"\s*\)', value)
                        if not match or self.metadata is not None:
                            raise tok.error("Expected one literal METAINFO(name, major, minor, author)")
                        title, major, minor, author = match.groups()
                        if max(int(major), int(minor)) > 255 or max(len(title.encode()), len(author.encode())) > 255:
                            raise tok.error("METAINFO field is too large")
                        self.metadata = (title, int(major), int(minor), author)
                    else:
                        raise tok.error("Unsupported directive #" + command)
                    continue
                if enabled[-1]:
                    expanded = self.expand(lex(line, name), set())
                    result.extend(Token(t.value, name, line_number) for t in expanded)
                    if len(result) > 150_000:
                        raise tok.error("Too many source tokens")
        finally:
            self.active_files.pop()
        if len(enabled) != 1:
            raise CompileError(f"{name}: unclosed conditional directive")
        return result

    def expand(self, tokens, active):
        result = []
        for tok in tokens:
            if tok.value not in self.macros:
                result.append(tok)
                continue
            if tok.value in active or len(active) >= 32:
                raise tok.error("Recursive macro expansion")
            result.extend(self.expand(lex(self.macros[tok.value], tok.file), active | {tok.value}))
            if len(result) > 150_000:
                raise tok.error("Macro expansion limit exceeded")
        return result


PRECEDENCE = {"=": 1, "+=": 1, "-=": 1, "*=": 1, "/=": 1, "%=": 1, "&=": 1,
              "|=": 1, "^=": 1, "<<=": 1, ">>=": 1, "?": 2, "||": 3, "&&": 4,
              "|": 5, "^": 6, "&": 7, "==": 8, "!=": 8, "<": 9, ">": 9,
              "<=": 9, ">=": 9, "<<": 10, ">>": 10, "+": 11, "-": 11,
              "*": 12, "/": 12, "%": 12}


class Parser:
    def __init__(self, tokens):
        self.tokens = tokens + [Token("<end>", "<source>", 0)]
        self.i = 0

    def peek(self, offset=0):
        return self.tokens[min(self.i + offset, len(self.tokens) - 1)].value

    def take(self, value=None):
        tok = self.tokens[self.i]
        if value is not None and tok.value != value:
            raise tok.error(f"Expected {value!r}, got {tok.value!r}")
        if tok.value == "<end>":
            raise tok.error("Unexpected end of source")
        self.i += 1
        return tok

    def accept(self, value):
        if self.peek() == value:
            self.take()
            return True
        return False

    def typename(self):
        tok = self.take()
        name = ALIASES.get(tok.value, tok.value)
        if name not in TYPES:
            raise tok.error("Unsupported type or declaration " + tok.value)
        return name

    def identifier(self):
        tok = self.take()
        if not re.fullmatch(r"[A-Za-z_]\w*", tok.value) or tok.value in TYPES:
            raise tok.error("Expected identifier")
        return tok

    def declarations(self, typ, first, constant=False):
        nodes = []
        while True:
            name = first
            array = None
            if self.accept("["):
                array = self.expression() if self.peek() != "]" else Node("unsized", [], name)
                self.take("]")
            initial = None
            if self.accept("="):
                if self.accept("{"):
                    values = []
                    while self.peek() != "}":
                        values.append(self.expression())
                        if not self.accept(","):
                            break
                    self.take("}")
                    initial = Node("list", values, name)
                else:
                    initial = self.expression(2)
            nodes.append(Node("decl", [typ, name.value, initial, constant, array], name))
            if not self.accept(","):
                break
            first = self.identifier()
        self.take(";")
        return nodes

    def program(self):
        nodes = []
        while self.peek() != "<end>":
            if self.peek() in ("main", "init"):
                tok = self.take()
                nodes.append(Node(tok.value, [self.statement()], tok))
                continue
            const = self.accept("const")
            typ, name = self.typename(), self.identifier()
            if self.accept("("):
                params = []
                if self.peek() == "void" and self.peek(1) == ")":
                    self.take()
                elif self.peek() != ")":
                    while True:
                        ptype, pname = self.typename(), self.identifier()
                        params.append(Node("decl", [ptype, pname.value, None, False, None], pname))
                        if not self.accept(","):
                            break
                self.take(")")
                if const:
                    raise name.error("const function is not supported")
                nodes.append(Node("function", [typ, name.value, params, self.statement()], name))
            else:
                nodes.extend(self.declarations(typ, name, const))
        return nodes

    def statement(self):
        tok = self.tokens[self.i]
        if self.accept("{"):
            children = []
            while self.peek() != "}":
                children.append(self.statement())
            self.take("}")
            return Node("block", children, tok)
        if self.accept(";"):
            return Node("block", [], tok)
        if self.accept("if"):
            self.take("("); cond = self.expression(); self.take(")")
            yes = self.statement()
            no = self.statement() if self.accept("else") else None
            return Node("if", [cond, yes, no], tok)
        if self.accept("while"):
            self.take("("); cond = self.expression(); self.take(")")
            return Node("while", [cond, self.statement()], tok)
        if self.accept("for"):
            self.take("(")
            init = self.expression() if self.peek() != ";" else None
            self.take(";")
            cond = self.expression() if self.peek() != ";" else None
            self.take(";")
            step = self.expression() if self.peek() != ")" else None
            self.take(")")
            return Node("for", [init, cond, step, self.statement()], tok)
        if self.accept("return"):
            expr = self.expression() if self.peek() != ";" else None
            self.take(";")
            return Node("return", [expr], tok)
        if self.peek() in ("break", "continue"):
            self.take(); self.take(";")
            return Node(tok.value, [], tok)
        if self.peek() in TYPES or self.peek() in ALIASES or self.peek() == "const":
            constant = self.accept("const")
            typ, name = self.typename(), self.identifier()
            return Node("block", self.declarations(typ, name, constant), tok)
        value = self.expression()
        self.take(";")
        return Node("expr", [value], tok)

    def expression(self, minimum=1):
        tok = self.take()
        if tok.value in ("+", "-", "!", "~", "&", "++", "--"):
            left = Node("unary", [tok.value, self.expression(13)], tok)
        elif tok.value == "(":
            if self.peek() in TYPES or self.peek() in ALIASES:
                typ = self.typename(); self.take(")")
                left = Node("cast", [typ, self.expression(13)], tok)
            else:
                left = self.expression(); self.take(")")
        elif re.fullmatch(r"0[xX][0-9a-fA-F]+|(?:\d+\.\d*|\.\d+|\d+)", tok.value):
            left = Node("number", [tok.value], tok)
        elif re.fullmatch(r"[A-Za-z_]\w*", tok.value):
            left = Node("name", [tok.value], tok)
        else:
            raise tok.error("Unsupported expression " + tok.value)
        while True:
            if self.accept("("):
                args = []
                if self.peek() != ")":
                    while True:
                        args.append(self.expression())
                        if not self.accept(","):
                            break
                self.take(")")
                if left.kind != "name":
                    raise tok.error("Only named functions can be called")
                left = Node("call", [left.args[0], args], tok)
                continue
            if self.accept("["):
                index = self.expression(); self.take("]")
                left = Node("index", [left, index], tok)
                continue
            if self.peek() in ("++", "--"):
                left = Node("postfix", [self.take().value, left], tok)
                continue
            op = self.peek()
            precedence = PRECEDENCE.get(op, 0)
            if precedence < minimum:
                break
            self.take()
            if op == "?":
                yes = self.expression(); self.take(":")
                left = Node("conditional", [left, yes, self.expression(2)], tok)
            else:
                right = self.expression(precedence if precedence == 1 else precedence + 1)
                left = Node("binary", [op, left, right], tok)
        return left


def number(value: str):
    if "." in value:
        raw = int(Decimal(value) * 65536)
        if not -(1 << 31) <= raw < 1 << 31:
            raise CompileError("Fixed-point literal is out of range")
        return raw, "fix32"
    raw = int(value, 16 if value.lower().startswith("0x") else 10)
    if raw > 0xffffffff:
        raise CompileError("Integer literal is out of range")
    return raw, "int32" if raw < 0x80000000 else "uint32"
