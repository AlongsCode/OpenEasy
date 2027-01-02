"""Rust EDK & MiniERT ABI parser with private sibling `mod <ident>;` expansion."""

from __future__ import annotations

import dataclasses
import re
from pathlib import Path

from .common import (
    FieldSpec,
    StructSpec,
    eval_int_expr,
    extract_brace_block,
    split_top_level_commas,
    strip_c_comments,
)


@dataclasses.dataclass
class RustAbiData:
    enums: dict[str, dict[str, int]]
    enum_underlying: dict[str, str]
    constants: dict[str, int]
    structs: dict[str, StructSpec]


_RUST_PRIMITIVE_MAP: dict[str, str] = {
    "u8": "u8",
    "Byte": "u8",
    "i8": "i8",
    "u16": "u16",
    "Word": "u16",
    "i16": "i16",
    "u32": "u32",
    "Dword": "u32",
    "DataType": "u32",
    "i32": "i32",
    "Bool": "i32",
    "f32": "f32",
    "u64": "u64",
    "i64": "i64",
    "f64": "f64",
    "DateTime": "f64",
    "usize": "usize",
    "HUnit": "usize",
    "NotifyRet": "usize",
    "NotifyParam": "usize",
    "isize": "isize",
    "Handle": "ptr",
    "HJson": "ptr",
}

_PRIVATE_MOD_DECL_RE = re.compile(
    r"(?m)^(?P<indent>[ \t]*)(?P<attrs>(?:#\[[^\]]*\]\s*)*)mod\s+(?P<ident>[A-Za-z_][A-Za-z0-9_]*)\s*;"
)

_CFG_TEST_INLINE_MOD_RE = re.compile(
    r"#\s*\[\s*cfg\s*\(\s*test\s*\)\s*\]\s*mod\s+[A-Za-z_][A-Za-z0-9_]*\s*\{"
)


def _strip_rust_test_modules(clean: str) -> str:
    """Remove inline `#[cfg(test)] mod <name> { ... }` blocks without truncating trailing modules."""
    out: list[str] = []
    pos = 0
    while True:
        m = _CFG_TEST_INLINE_MOD_RE.search(clean, pos)
        if not m:
            out.append(clean[pos:])
            break
        out.append(clean[pos : m.start()])
        _, after = extract_brace_block(clean, m.end() - 1)
        pos = after
    return "".join(out)


def _resolve_submodule_file(parent_rs: Path, ident: str) -> Path | None:
    if parent_rs.name in ("lib.rs", "main.rs", "mod.rs"):
        base_dir = parent_rs.parent
    else:
        base_dir = parent_rs.parent / parent_rs.stem
    direct = base_dir / f"{ident}.rs"
    if direct.is_file():
        return direct
    nested = base_dir / ident / "mod.rs"
    if nested.is_file():
        return nested
    return None


def load_expanded_rust_source(rs_path: Path, _seen: set[Path] | None = None) -> str:
    """Read `rs_path`, strip comments/test blocks, and inline private `mod <ident>;` files in declaration order.

    Public namespace submodules (`pub mod gui;`) are intentionally not flattened into the crate root.
    """
    resolved = rs_path.resolve()
    if _seen is None:
        _seen = set()
    if resolved in _seen:
        return ""
    _seen.add(resolved)

    clean = _strip_rust_test_modules(strip_c_comments(resolved.read_text(encoding="utf-8")))

    def _replace_mod(m: re.Match[str]) -> str:
        attrs = m.group("attrs") or ""
        ident = m.group("ident")
        if re.search(r"#\s*\[\s*cfg\s*\(\s*test\s*\)\s*\]", attrs):
            return ""
        child = _resolve_submodule_file(resolved, ident)
        if child is None:
            raise FileNotFoundError(
                f"Submodule 'mod {ident};' declared in {resolved} was not found next to source"
            )
        return "\n" + load_expanded_rust_source(child, _seen) + "\n"

    return _PRIVATE_MOD_DECL_RE.sub(_replace_mod, clean)


def _rust_type_to_kind(
    raw_type: str,
    enum_underlying: dict[str, str],
    fn_aliases: set[str],
    struct_names: set[str],
) -> tuple[str, str | None]:
    t = re.sub(r"\s+", " ", raw_type).strip()
    m_arr = re.match(r"^\[\s*(.+?)\s*;\s*([A-Za-z0-9_]+)\s*\]$", t)
    if m_arr:
        inner_ty, arr_expr = m_arr.group(1), m_arr.group(2)
        base_kind, _ = _rust_type_to_kind(inner_ty, enum_underlying, fn_aliases, struct_names)
        return (base_kind, arr_expr)

    if t.startswith(("*const ", "*mut ", "unsafe extern ", "extern ")):
        return ("ptr" if t.startswith("*") else "fnptr", None)
    if t.startswith("Option<") and t.endswith(">"):
        inner = t[len("Option<") : -1].strip()
        if inner in fn_aliases or "fn(" in inner or inner.startswith("Pfn"):
            return ("fnptr", None)
    if t in fn_aliases:
        return ("fnptr", None)
    if t in _RUST_PRIMITIVE_MAP:
        return (_RUST_PRIMITIVE_MAP[t], None)
    if t in enum_underlying:
        return (_RUST_PRIMITIVE_MAP[enum_underlying[t]], None)
    if t in struct_names:
        return (t, None)
    raise ValueError(f"Unrecognized Rust ABI type: {raw_type!r}")


def parse_rust_abi(rs_path: Path) -> RustAbiData:
    clean = load_expanded_rust_source(rs_path)

    enums: dict[str, dict[str, int]] = {}
    enum_underlying: dict[str, str] = {}
    constants: dict[str, int] = {}
    all_symbols: dict[str, int] = {}

    # 1. Parse `define_abi_enum!` and `define_abi_flags!` macro invocations
    for m in re.finditer(r"\bdefine_abi_(?:enum|flags)!\s*\{", clean):
        body, _ = extract_brace_block(clean, m.end() - 1)
        m_hdr = re.search(r"pub\s+struct\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(\s*([A-Za-z0-9_]+)\s*\)\s*;", body)
        if not m_hdr:
            continue
        ename, inner = m_hdr.group(1), m_hdr.group(2)
        enum_underlying[ename] = inner
        rest = body[m_hdr.end() :]
        entries: dict[str, int] = {}
        for cm in re.finditer(r"\b([A-Z][A-Z0-9_]*)\s*=\s*([^;]+);", rest):
            k, vexpr = cm.group(1), cm.group(2).strip()
            val = eval_int_expr(vexpr, all_symbols)
            entries[k] = val
            all_symbols[f"{ename}::{k}"] = val
        enums[ename] = entries

    # 2. Parse `#[repr(transparent)] pub struct Name(pub Inner);` + `impl Name { pub const ... }` (MiniERT style)
    scoped_ranges: list[tuple[int, int]] = []
    for m in re.finditer(r"pub\s+struct\s+([A-Za-z_][A-Za-z0-9_]*)\s*\(\s*pub\s+([A-Za-z0-9_]+)\s*\)\s*;", clean):
        ename, inner = m.group(1), m.group(2)
        if ename not in enum_underlying:
            enum_underlying[ename] = inner
    for m in re.finditer(r"\bimpl\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{", clean):
        ename = m.group(1)
        body, end_idx = extract_brace_block(clean, m.end() - 1)
        scoped_ranges.append((m.start(), end_idx))
        if ename not in enum_underlying:
            continue
        entries = enums.setdefault(ename, {})
        for cm in re.finditer(r"pub\s+const\s+([A-Z][A-Z0-9_]*)\s*:\s*Self\s*=\s*([^;]+);", body):
            k, vexpr = cm.group(1), cm.group(2).strip()
            val = eval_int_expr(vexpr, all_symbols)
            entries[k] = val
            all_symbols[f"{ename}::{k}"] = val

    # 3. Parse `pub mod <name> { pub const ... }` blocks (e.g. notify_result, reflect_type, ...)
    for m in re.finditer(r"\bpub\s+mod\s+([a-z_][a-z0-9_]*)\s*\{", clean):
        mname = m.group(1)
        body, end_idx = extract_brace_block(clean, m.end() - 1)
        scoped_ranges.append((m.start(), end_idx))
        entries = enums.setdefault(mname, {})
        for cm in re.finditer(r"pub\s+const\s+([A-Z][A-Z0-9_]*)\s*:\s*([A-Za-z0-9_]+)\s*=\s*([^;]+);", body):
            k, _, vexpr = cm.group(1), cm.group(2), cm.group(3).strip()
            try:
                val = eval_int_expr(vexpr, all_symbols)
            except ValueError:
                continue
            entries[k] = val
            all_symbols[f"{mname}::{k}"] = val

    def _in_scoped_block(pos: int) -> bool:
        return any(s <= pos < e for s, e in scoped_ranges)

    # 4. Parse top-level `pub const NAME: Type = expr;`
    for m in re.finditer(r"pub\s+const\s+([A-Z][A-Z0-9_]*)\s*:\s*([^=]+?)\s*=\s*([^;]+);", clean):
        if _in_scoped_block(m.start()):
            continue
        cname = m.group(1)
        cty = m.group(2).strip()
        vexpr = m.group(3).strip()
        if cty.startswith("&") or "size_of" in vexpr:
            continue
        try:
            val = eval_int_expr(vexpr, all_symbols)
        except ValueError:
            continue
        constants[cname] = val
        all_symbols[cname] = val

    # 5. Collect function pointer `pub type Pfn... = ... fn(...);`
    fn_aliases: set[str] = set()
    for m in re.finditer(r"pub\s+type\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*[^;]*\bfn\s*\(", clean):
        fn_aliases.add(m.group(1))

    # 6. Parse `#[repr(C...)] pub struct/union Name { ... }`
    structs: dict[str, StructSpec] = {}
    attr_struct_re = re.compile(
        r"((?:#\[[^\]]*\]\s*)+)pub\s+(struct|union)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{"
    )
    for m in attr_struct_re.finditer(clean):
        attrs = m.group(1)
        kw = m.group(2)
        sname = m.group(3)
        m_repr = re.search(r"#\[\s*repr\s*\(([^\]]+)\)\s*\]", attrs)
        if not m_repr:
            continue
        repr_spec = m_repr.group(1)
        if "C" not in repr_spec:
            continue
        pack: int | None = None
        if re.search(r"\bpacked\s*\(\s*1\s*\)|\bpacked\b", repr_spec):
            pack = 1
        elif m_p := re.search(r"\bpacked\s*\(\s*([0-9]+)\s*\)", repr_spec):
            pack = int(m_p.group(1))

        body, _ = extract_brace_block(clean, m.end() - 1)
        field_specs: list[FieldSpec] = []
        for raw_item in split_top_level_commas(body):
            item = raw_item.strip()
            if not item:
                continue
            item = re.sub(r"^(?:#\[[^\]]*\]\s*)+", "", item).strip()
            m_f = re.match(r"^(?:pub(?:\([^)]*\))?\s+)?([A-Za-z_][A-Za-z0-9_]*)\s*:\s*(.+)$", item, re.DOTALL)
            if not m_f:
                raise ValueError(f"Could not parse Rust field in {sname}: {item!r}")
            fname, fty = m_f.group(1), m_f.group(2).strip()
            kind, arr_expr = _rust_type_to_kind(fty, enum_underlying, fn_aliases, set(structs.keys()))
            arr_len: int | None = None
            if arr_expr is not None:
                arr_len = eval_int_expr(str(arr_expr), all_symbols)
            field_specs.append(FieldSpec(name=fname, raw_type=fty, kind=kind, array_len=arr_len))

        structs[sname] = StructSpec(
            name=sname,
            pack=pack,
            fields=tuple(field_specs),
            is_union=(kw == "union"),
        )

    return RustAbiData(
        enums=enums,
        enum_underlying=enum_underlying,
        constants=constants,
        structs=structs,
    )
