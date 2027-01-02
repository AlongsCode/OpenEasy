"""Shared data structures, expression evaluator, and 32/64-bit struct layout calculator."""

from __future__ import annotations

import dataclasses
import re
import sys


# Canonical sentinel for pointer-width all-ones (`~notify_ret_t{0}` / `!0usize` / `-1`).
ALL_ONES_SENTINEL = -1


@dataclasses.dataclass(frozen=True)
class FieldSpec:
    name: str
    raw_type: str
    kind: str  # canonical primitive or compound key
    array_len: int | None = None
    doc_offsets: tuple[int | None, int | None] = (None, None)  # (off32, off64)


@dataclasses.dataclass(frozen=True)
class StructSpec:
    name: str
    pack: int | None  # None = natural alignment, 1 = pack(1)
    fields: tuple[FieldSpec, ...]
    is_union: bool = False
    doc_sizes: tuple[int | None, int | None] = (None, None)  # (size32, size64)


@dataclasses.dataclass(frozen=True)
class ComputedLayout:
    size: int
    align: int
    offsets: tuple[tuple[str, int, int, int], ...]  # (name, offset, size, align)


def configure_utf8_io() -> None:
    for stream in (sys.stdout, sys.stderr):
        reconfigure = getattr(stream, "reconfigure", None)
        if callable(reconfigure):
            try:
                reconfigure(encoding="utf-8", errors="replace")
            except Exception:
                pass


def strip_c_comments(text: str) -> str:
    """Strip C/C++/Rust // and /* ... */ comments while preserving string literals."""
    out: list[str] = []
    i = 0
    n = len(text)
    in_str: str | None = None
    while i < n:
        ch = text[i]
        if in_str is not None:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == in_str:
                in_str = None
            i += 1
            continue
        if ch == '"' or (ch == "'" and i + 2 < n and (text[i + 2] == "'" or text[i + 1] == "\\")):
            in_str = ch
            out.append(ch)
            i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            while i < n and text[i] != "\n":
                i += 1
            continue
        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                if text[i] == "\n":
                    out.append("\n")
                i += 1
            i += 2
            continue
        out.append(ch)
        i += 1
    return "".join(out)


def norm_key(name: str) -> str:
    """Normalize CamelCase / SCREAMING_SNAKE_CASE to lowercase alphanumeric key."""
    return re.sub(r"[^a-z0-9]", "", name.lower())


def make_sdt(lo: int, hi: int) -> int:
    return (0x8000 << 16) | ((hi & 0xFF) << 8) | (lo & 0xFF)


def extract_brace_block(text: str, open_brace_idx: int) -> tuple[str, int]:
    """Given index of '{', return (inside_text, index_after_closing_brace)."""
    assert text[open_brace_idx] == "{"
    depth = 0
    i = open_brace_idx
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[open_brace_idx + 1 : i], i + 1
        i += 1
    raise ValueError(f"Unclosed '{{' at offset {open_brace_idx}")


def split_top_level_commas(text: str, *, track_angles: bool = True) -> list[str]:
    parts: list[str] = []
    cur: list[str] = []
    depth_paren = 0
    depth_angle = 0
    depth_bracket = 0
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        nxt = text[i + 1] if i + 1 < n else ""
        if ch == "(":
            depth_paren += 1
        elif ch == ")":
            depth_paren = max(0, depth_paren - 1)
        elif ch == "[":
            depth_bracket += 1
        elif ch == "]":
            depth_bracket = max(0, depth_bracket - 1)
        elif track_angles and ch == "<" and nxt != "<":
            depth_angle += 1
        elif track_angles and ch == ">" and nxt != ">" and (i == 0 or text[i - 1] != "-"):
            depth_angle = max(0, depth_angle - 1)
        elif track_angles and ch in ("<", ">") and nxt == ch:
            cur.append(ch)
            cur.append(nxt)
            i += 2
            continue
        elif ch == "," and depth_paren == 0 and depth_angle == 0 and depth_bracket == 0:
            parts.append("".join(cur))
            cur = []
            i += 1
            continue
        cur.append(ch)
        i += 1
    if cur:
        parts.append("".join(cur))
    return parts


# ---------------------------------------------------------------------------
# Safe integer expression evaluator (no eval())
# ---------------------------------------------------------------------------

_TOKEN_RE = re.compile(
    r"""
    \s*(?:
        (?P<HEX>0[xX][0-9a-fA-F_]+(?:[ui](?:8|16|32|64|size)|[uUlL]+)?)
      | (?P<BIN>0[bB][01_]+(?:[ui](?:8|16|32|64|size)|[uUlL]+)?)
      | (?P<DEC>[0-9][0-9_]*(?:[ui](?:8|16|32|64|size)|[uUlL]+)?)
      | (?P<OP><<|>>|::|[()|~&^+\-*/,!])
      | (?P<IDENT>[A-Za-z_][A-Za-z0-9_:]*(?:\.[A-Za-z_][A-Za-z0-9_]*)*)
    )
    """,
    re.VERBOSE,
)


def _parse_int_literal(raw: str) -> int:
    cleaned = re.sub(r"(?:[ui](?:8|16|32|64|size)|[uUlL]+)$", "", raw).replace("_", "")
    if cleaned.startswith(("0x", "0X")):
        return int(cleaned, 16)
    if cleaned.startswith(("0b", "0B")):
        return int(cleaned, 2)
    return int(cleaned, 10)


class _ExprParser:
    def __init__(self, expr: str, symbols: dict[str, int]) -> None:
        self.expr = expr.strip()
        self.symbols = symbols
        self.tokens: list[tuple[str, str]] = []
        pos = 0
        pre = re.sub(r"static_cast\s*<[^>]+>\s*", "", self.expr)
        pre = re.sub(r"\bnotify_ret_t\s*\{\s*0\s*\}", "0", pre)
        pre = re.sub(
            r"\bas\s+(?:u8|u16|u32|u64|usize|i8|i16|i32|i64|isize|Dword|Word|Byte|DataType|NotifyRet|NotifyParam)\b",
            "",
            pre,
        )
        while pos < len(pre):
            if pre[pos].isspace():
                pos += 1
                continue
            m = _TOKEN_RE.match(pre, pos)
            if not m:
                raise ValueError(f"Unexpected token at {pos!r} in expression: {self.expr!r}")
            kind = m.lastgroup
            assert kind is not None
            self.tokens.append((kind, m.group(kind)))
            pos = m.end()
        self.idx = 0

    def peek(self) -> tuple[str, str] | None:
        if self.idx < len(self.tokens):
            return self.tokens[self.idx]
        return None

    def consume(self, expected: str | None = None) -> tuple[str, str]:
        tok = self.peek()
        if tok is None:
            raise ValueError(f"Unexpected end of expression: {self.expr!r}")
        if expected is not None and tok[1] != expected:
            raise ValueError(f"Expected {expected!r}, got {tok[1]!r} in {self.expr!r}")
        self.idx += 1
        return tok

    def parse(self) -> int:
        val = self.parse_bitor()
        if self.peek() is not None:
            raise ValueError(f"Trailing tokens {self.tokens[self.idx:]} in {self.expr!r}")
        return val

    def parse_bitor(self) -> int:
        val = self.parse_bitxor()
        while (tok := self.peek()) and tok[1] == "|":
            self.consume("|")
            val |= self.parse_bitxor()
        return val

    def parse_bitxor(self) -> int:
        val = self.parse_bitand()
        while (tok := self.peek()) and tok[1] == "^":
            self.consume("^")
            val ^= self.parse_bitand()
        return val

    def parse_bitand(self) -> int:
        val = self.parse_shift()
        while (tok := self.peek()) and tok[1] == "&":
            self.consume("&")
            val &= self.parse_shift()
        return val

    def parse_shift(self) -> int:
        val = self.parse_add()
        while (tok := self.peek()) and tok[1] in ("<<", ">>"):
            op = self.consume()[1]
            rhs = self.parse_add()
            val = (val << rhs) if op == "<<" else (val >> rhs)
        return val

    def parse_add(self) -> int:
        val = self.parse_mul()
        while (tok := self.peek()) and tok[1] in ("+", "-"):
            op = self.consume()[1]
            rhs = self.parse_mul()
            val = (val + rhs) if op == "+" else (val - rhs)
        return val

    def parse_mul(self) -> int:
        val = self.parse_unary()
        while (tok := self.peek()) and tok[1] in ("*", "/"):
            op = self.consume()[1]
            rhs = self.parse_unary()
            val = (val * rhs) if op == "*" else (val // rhs)
        return val

    def parse_unary(self) -> int:
        tok = self.peek()
        if tok and tok[1] in ("+", "-", "~", "!"):
            op = self.consume()[1]
            operand = self.parse_unary()
            if op == "+":
                return +operand
            if op == "-":
                return -operand
            return ~operand
        return self.parse_primary()

    def parse_primary(self) -> int:
        tok = self.peek()
        if tok is None:
            raise ValueError(f"Expected value in expression: {self.expr!r}")
        kind, text = tok
        if kind in ("HEX", "BIN", "DEC"):
            self.consume()
            return _parse_int_literal(text)
        if text == "(":
            self.consume("(")
            val = self.parse_bitor()
            self.consume(")")
            return val
        if kind == "IDENT":
            self.consume()
            if (nxt := self.peek()) and nxt[1] == "(":
                self.consume("(")
                args: list[int] = []
                if not ((p := self.peek()) and p[1] == ")"):
                    args.append(self.parse_bitor())
                    while (p := self.peek()) and p[1] == ",":
                        self.consume(",")
                        args.append(self.parse_bitor())
                self.consume(")")
                if text == "make_sdt" and len(args) == 2:
                    return make_sdt(args[0], args[1])
                if text in ("Raw", "Self") and len(args) == 1:
                    return args[0]
                if text.endswith(".raw") and len(args) == 0:
                    base = text[:-4]
                    if base in self.symbols:
                        return self.symbols[base]
                raise ValueError(f"Unsupported call {text}({args}) in {self.expr!r}")
            if text in self.symbols:
                return self.symbols[text]
            raise ValueError(f"Unknown symbol {text!r} in expression: {self.expr!r}")
        raise ValueError(f"Unexpected token {tok!r} in expression: {self.expr!r}")


def eval_int_expr(expr: str, symbols: dict[str, int] | None = None) -> int:
    return _ExprParser(expr, symbols or {}).parse()


# ---------------------------------------------------------------------------
# Struct layout calculator
# ---------------------------------------------------------------------------

def align_up(offset: int, align: int) -> int:
    if align <= 1:
        return offset
    rem = offset % align
    return offset if rem == 0 else offset + (align - rem)


def primitive_size_align(kind: str, ptr_size: int, align64_on_32: int = 8) -> tuple[int, int]:
    """Return (size, align) for canonical primitive kind.

    align64_on_32: 8 for MSVC/Windows x86 (default), 4 for System V i386.
    """
    if kind in ("u8", "i8"):
        return (1, 1)
    if kind in ("u16", "i16"):
        return (2, 2)
    if kind in ("u32", "i32", "f32"):
        return (4, 4)
    if kind in ("u64", "i64", "f64"):
        return (8, 8 if ptr_size == 8 else align64_on_32)
    if kind in ("ptr", "usize", "isize", "fnptr"):
        return (ptr_size, ptr_size)
    raise KeyError(f"Unknown primitive kind: {kind!r}")


def compute_struct_layout(
    spec: StructSpec,
    known_types: dict[str, StructSpec],
    ptr_size: int,
    align64_on_32: int = 8,
    _cache: dict[str, ComputedLayout] | None = None,
) -> ComputedLayout:
    if _cache is None:
        _cache = {}
    if spec.name in _cache:
        return _cache[spec.name]

    def field_size_align(f: FieldSpec) -> tuple[int, int]:
        if f.kind in known_types:
            sub = compute_struct_layout(known_types[f.kind], known_types, ptr_size, align64_on_32, _cache)
            sz, al = sub.size, sub.align
        else:
            sz, al = primitive_size_align(f.kind, ptr_size, align64_on_32)
        if f.array_len is not None:
            sz *= f.array_len
        return (sz, al)

    if spec.is_union:
        max_sz = 0
        max_al = 1
        offsets: list[tuple[str, int, int, int]] = []
        for f in spec.fields:
            sz, al = field_size_align(f)
            eff_al = 1 if spec.pack == 1 else (min(al, spec.pack) if spec.pack else al)
            offsets.append((f.name, 0, sz, eff_al))
            max_sz = max(max_sz, sz)
            max_al = max(max_al, eff_al)
        total = align_up(max_sz, max_al) if spec.pack != 1 else max_sz
        res = ComputedLayout(size=total, align=max_al, offsets=tuple(offsets))
        _cache[spec.name] = res
        return res

    offset = 0
    struct_align = 1
    offsets = []
    for f in spec.fields:
        sz, al = field_size_align(f)
        eff_al = 1 if spec.pack == 1 else (min(al, spec.pack) if spec.pack else al)
        offset = align_up(offset, eff_al)
        offsets.append((f.name, offset, sz, eff_al))
        offset += sz
        struct_align = max(struct_align, eff_al)

    total = align_up(offset, struct_align) if spec.pack != 1 else offset
    res = ComputedLayout(size=total, align=struct_align, offsets=tuple(offsets))
    _cache[spec.name] = res
    return res
