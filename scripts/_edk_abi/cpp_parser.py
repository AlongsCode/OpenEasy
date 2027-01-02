"""C++ EDK ABI header parser (edk/include/edk/abi.hpp and auxiliary ABI headers)."""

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
class CppAbiData:
    enums: dict[str, dict[str, int]]
    enum_underlying: dict[str, str]
    constants: dict[str, int]
    structs: dict[str, StructSpec]


_CPP_PRIMITIVE_MAP: dict[str, str] = {
    "byte_t": "u8",
    "std::uint8_t": "u8",
    "uint8_t": "u8",
    "std::int8_t": "i8",
    "int8_t": "i8",
    "word_t": "u16",
    "std::uint16_t": "u16",
    "uint16_t": "u16",
    "std::int16_t": "i16",
    "int16_t": "i16",
    "dword_t": "u32",
    "data_type_t": "u32",
    "std::uint32_t": "u32",
    "uint32_t": "u32",
    "bool_t": "i32",
    "std::int32_t": "i32",
    "int32_t": "i32",
    "float": "f32",
    "std::uint64_t": "u64",
    "uint64_t": "u64",
    "os_mask_t": "u64",
    "std::int64_t": "i64",
    "int64_t": "i64",
    "double": "f64",
    "std::uintptr_t": "usize",
    "uintptr_t": "usize",
    "std::size_t": "usize",
    "size_t": "usize",
    "hunit_t": "usize",
    "notify_ret_t": "usize",
    "notify_param_t": "usize",
    "std::intptr_t": "isize",
    "intptr_t": "isize",
    "handle_t": "ptr",
    "hjson_t": "ptr",
}


def _cpp_type_to_kind(
    raw_type: str,
    enum_underlying: dict[str, str],
    fn_aliases: set[str],
    struct_names: set[str],
) -> str:
    t = re.sub(r"\s+", " ", raw_type).strip()
    t = re.sub(r"\b(?:const|volatile)\b", "", t).strip()
    if "*" in t:
        return "ptr"
    if t in fn_aliases:
        return "fnptr"
    short = t.split("::")[-1]
    if t in _CPP_PRIMITIVE_MAP:
        return _CPP_PRIMITIVE_MAP[t]
    if short in _CPP_PRIMITIVE_MAP:
        return _CPP_PRIMITIVE_MAP[short]
    if short in enum_underlying:
        return _CPP_PRIMITIVE_MAP[enum_underlying[short]]
    if short in struct_names:
        return short
    if t in struct_names:
        return t
    raise ValueError(f"Unrecognized C++ ABI type: {raw_type!r}")


def _parse_cpp_struct_fields(
    body: str,
    struct_name: str,
    enum_underlying: dict[str, str],
    fn_aliases: set[str],
    known_structs: dict[str, StructSpec],
    pack: int | None,
) -> tuple[FieldSpec, ...]:
    fields: list[FieldSpec] = []
    i = 0
    n = len(body)
    anon_idx = 0
    while i < n:
        while i < n and body[i].isspace():
            i += 1
        if i >= n:
            break
        m_anon = re.match(r"\b(union|struct)\s*\{", body[i:])
        if m_anon:
            kw = m_anon.group(1)
            open_idx = i + m_anon.end() - 1
            inner, after_brace = extract_brace_block(body, open_idx)
            semi = body.find(";", after_brace)
            if semi == -1:
                break
            tail = body[after_brace:semi].strip()
            anon_idx += 1
            anon_type_name = f"{struct_name}::__anon_{kw}_{anon_idx}"
            sub_fields = _parse_cpp_struct_fields(
                inner, anon_type_name, enum_underlying, fn_aliases, known_structs, pack
            )
            known_structs[anon_type_name] = StructSpec(
                name=anon_type_name,
                pack=pack,
                fields=sub_fields,
                is_union=(kw == "union"),
            )
            fname = tail if tail else f"__anon_{kw}_{anon_idx}"
            fields.append(FieldSpec(name=fname, raw_type=anon_type_name, kind=anon_type_name))
            i = semi + 1
            continue

        stmt_start = i
        paren_depth = 0
        found_semi = -1
        found_brace = -1
        while i < n:
            ch = body[i]
            if ch == "(":
                paren_depth += 1
            elif ch == ")":
                paren_depth = max(0, paren_depth - 1)
            elif ch == ";" and paren_depth == 0:
                found_semi = i
                i += 1
                break
            elif ch == "{" and paren_depth == 0:
                found_brace = i
                _, i = extract_brace_block(body, i)
                break
            i += 1

        if found_brace != -1:
            prefix = body[stmt_start:found_brace]
            if "=" not in prefix:
                continue
            semi = body.find(";", i)
            if semi == -1:
                continue
            stmt = prefix.split("=", 1)[0].strip()
            i = semi + 1
        elif found_semi != -1:
            stmt = body[stmt_start:found_semi].strip()
        else:
            break

        if not stmt or stmt.startswith(("EDK_ABI_NODISCARD", "[[nodiscard]]", "static ", "using ", "typedef ")):
            continue
        stmt = re.sub(r"\s*=.*$", "", stmt).strip()

        m_fn = re.match(
            r"^.+?\(\s*(?:EDK_ABI_CDECL|EDK_ABI_STDCALL|EDK_WINAPI|EDK_SERVICE_CALL)?\s*\*\s*([A-Za-z_][A-Za-z0-9_]*)\s*\)\s*\([^;]*\)$",
            stmt,
            re.DOTALL,
        )
        if m_fn:
            fields.append(FieldSpec(name=m_fn.group(1), raw_type="fnptr", kind="fnptr"))
            continue

        if "(" in stmt:
            continue

        m_field = re.match(
            r"^(?P<ty>.+?)\s+(?P<name>[A-Za-z_][A-Za-z0-9_]*)(?:\s*\[\s*(?P<arr>[0-9]+)\s*\])?$",
            stmt,
            re.DOTALL,
        )
        if not m_field:
            m_field = re.match(
                r"^(?P<ty>.+?\*)\s*(?P<name>[A-Za-z_][A-Za-z0-9_]*)(?:\s*\[\s*(?P<arr>[0-9]+)\s*\])?$",
                stmt,
                re.DOTALL,
            )
        if not m_field:
            raise ValueError(f"Could not parse C++ field in {struct_name}: {stmt!r}")

        raw_ty = m_field.group("ty").strip()
        fname = m_field.group("name").strip()
        arr_str = m_field.group("arr")
        arr_len = int(arr_str) if arr_str is not None else None
        kind = _cpp_type_to_kind(raw_ty, enum_underlying, fn_aliases, set(known_structs.keys()))
        fields.append(FieldSpec(name=fname, raw_type=raw_ty, kind=kind, array_len=arr_len))

    return tuple(fields)


def parse_cpp_abi(abi_hpp: Path, *, strict_structs: bool = True) -> CppAbiData:
    raw = abi_hpp.read_text(encoding="utf-8")
    clean = strip_c_comments(raw)

    enums: dict[str, dict[str, int]] = {}
    enum_underlying: dict[str, str] = {}
    all_symbols: dict[str, int] = {}

    for m in re.finditer(r"\benum\s+class\s+([A-Za-z_][A-Za-z0-9_]*)\s*:\s*([A-Za-z0-9_:]+)\s*\{", clean):
        ename = m.group(1)
        underlying = m.group(2)
        enum_underlying[ename] = underlying
        body, _ = extract_brace_block(clean, m.end() - 1)
        entries: dict[str, int] = {}
        local_syms = dict(all_symbols)
        for item in split_top_level_commas(body, track_angles=False):
            item = item.strip()
            if not item or "=" not in item:
                continue
            k, vexpr = item.split("=", 1)
            k = k.strip()
            val = eval_int_expr(vexpr.strip(), local_syms)
            entries[k] = val
            local_syms[k] = val
            all_symbols[f"{ename}::{k}"] = val
        enums[ename] = entries

    constants: dict[str, int] = {}
    for m in re.finditer(
        r"\b(?:EDK_ABI_INLINE_CONSTEXPR|inline\s+constexpr)\s+([A-Za-z0-9_:]+)\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*([^;]+);",
        clean,
    ):
        ty, cname, vexpr = m.group(1), m.group(2), m.group(3).strip()
        if ty == "char":
            continue
        try:
            val = eval_int_expr(vexpr, all_symbols)
        except ValueError:
            continue
        constants[cname] = val
        all_symbols[cname] = val

    fn_aliases: set[str] = set()
    for m in re.finditer(
        r"\busing\s+([A-Za-z_][A-Za-z0-9_]*)\s*=\s*[^;]*\(\s*(?:EDK_ABI_STDCALL|EDK_ABI_CDECL|EDK_WINAPI|EDK_SERVICE_CALL)?\s*\*\s*\)",
        clean,
    ):
        fn_aliases.add(m.group(1))

    structs: dict[str, StructSpec] = {}
    pack_stack: list[int | None] = [None]
    token_re = re.compile(
        r"#\s*pragma\s+pack\s*\(\s*push\s*,\s*([0-9]+)\s*\)"
        r"|#\s*pragma\s+pack\s*\(\s*pop\s*\)"
        r"|\b(struct|union)\s+([A-Za-z_][A-Za-z0-9_]*)\s*\{"
    )
    pos = 0
    while True:
        m = token_re.search(clean, pos)
        if not m:
            break
        full = m.group(0)
        if "push" in full:
            pack_stack.append(int(m.group(1)))
            pos = m.end()
            continue
        if "pop" in full:
            if len(pack_stack) > 1:
                pack_stack.pop()
            pos = m.end()
            continue
        kw = m.group(2)
        sname = m.group(3)
        open_idx = m.end() - 1
        body, after = extract_brace_block(clean, open_idx)
        cur_pack = pack_stack[-1]
        try:
            fields = _parse_cpp_struct_fields(
                body, sname, enum_underlying, fn_aliases, structs, cur_pack
            )
            structs[sname] = StructSpec(
                name=sname,
                pack=cur_pack,
                fields=fields,
                is_union=(kw == "union"),
            )
        except ValueError:
            if strict_structs:
                raise
        pos = after

    return CppAbiData(
        enums=enums,
        enum_underlying=enum_underlying,
        constants=constants,
        structs=structs,
    )


CRITICAL_NOTIFY_SYS: tuple[tuple[str, int], ...] = (
    ("NRS_MALLOC", 2024),
    ("NRS_MFREE", 2025),
    ("NRS_MREALLOC", 2026),
    ("NRS_FREE_ARY", 2023),
    ("NRS_RUNTIME_ERR", 2027),
    ("NRS_EXIT_PROGRAM", 2028),
    ("NRS_GET_DATA_TYPE_KIND", 2029),
    ("NRS_GET_PRG_TYPE", 2030),
    ("NRS_CHK_TAB_VISIBLE", 2039),
    ("NRS_REFRESH_MENU", 2040),
    ("NAS_GET_LANG_ID", 1004),
    ("NAS_GET_VER", 1005),
    ("NAS_GET_PATH", 1006),
    ("NAS_GET_JSON_VTABLE", 1035),
    ("NAS_GET_ATTR_SCHEMA", 1040),
    ("NAS_GET_ASYNC_VTABLE", 1045),
    ("NAS_GET_GUI_VTABLE", 1050),
    ("NAS_GET_PLATFORM_TABLE", 1055),
    ("NAS_REGISTER_SERVICE", 1056),
    ("NAS_UNREGISTER_SERVICE", 1057),
    ("NAS_QUERY_SERVICE", 1058),
)

SDT_CPP_TO_RUST: dict[str, str] = {
    "Null": "SDT_NULL",
    "None": "SDT_NONE",
    "All": "SDT_ALL",
    "Byte": "SDT_BYTE",
    "Short": "SDT_SHORT",
    "Int": "SDT_INT",
    "Int64": "SDT_INT64",
    "Float": "SDT_FLOAT",
    "Double": "SDT_DOUBLE",
    "UInt32": "SDT_UINT32",
    "UInt64": "SDT_UINT64",
    "UInt16": "SDT_UINT16",
    "PlatformInt": "SDT_INT_PTR",
    "PlatformUInt": "SDT_PTR",
    "Bool": "SDT_BOOL",
    "DateTime": "SDT_DATE_TIME",
    "Text": "SDT_TEXT",
    "Bin": "SDT_BIN",
    "SubPtr": "SDT_SUB_PTR",
    "Statement": "SDT_STATEMENT",
}

SCALAR_CONST_PAIRS: tuple[tuple[str, str], ...] = (
    ("legacy_lib_format_ver", "LEGACY_LIB_FORMAT_VER"),
    ("lib_format_ver", "LIB_FORMAT_VER"),
    ("kOpenEasySystemMajorVer", "OPENEASY_SYSTEM_MAJOR_VER"),
    ("kOpenEasySystemMinorVer", "OPENEASY_SYSTEM_MINOR_VER"),
    ("kHostDesignPropertyCount", "HOST_DESIGN_PROPERTY_COUNT"),
    ("kDataTypeSystemMask", "DATA_TYPE_SYSTEM_MASK"),
    ("kFontDataType", "FONT_DATA_TYPE"),
    ("kJsonDataType", "JSON_DATA_TYPE"),
    ("kErrorInfoDataType", "ERROR_INFO_DATA_TYPE"),
    ("kTimerDataType", "TIMER_DATA_TYPE"),
    ("kLibBitmapCx", "LIB_BITMAP_CX"),
    ("kLibBitmapCy", "LIB_BITMAP_CY"),
    ("dt_is_ary", "DT_IS_ARY"),
    ("dt_is_var", "DT_IS_VAR"),
    ("kMaxEvent2ArgCount", "MAX_EVENT2_ARG_COUNT"),
    ("kJsonAbiVersion", "JSON_ABI_VERSION"),
    ("kAsyncAbiVersion", "ASYNC_ABI_VERSION"),
    ("kUiTimerHostAbiVersion", "UI_TIMER_HOST_ABI_VERSION"),
)

CPP_RUST_STRUCTS: tuple[tuple[str, str, tuple[int, int] | None], ...] = (
    ("munit", "UnitRef", (8, 8)),
    ("statement_call_data", "StatementCallData", (8, 16)),
    ("mdata_inf", "MDataInf", (12, 20)),
    ("arg_info", "ArgInfo", (24, 40)),
    ("cmd_info", "CmdInfo", (36, 56)),
    ("lib_data_type_element", "LibDataTypeElement", (28, 56)),
    ("unit_property", "UnitProperty", (20, 40)),
    ("unit_property_value", "UnitPropertyValue", (8, 16)),
    ("event_arg_info", "EventArgInfo", (12, 24)),
    ("event_info", "EventInfo", (20, 32)),
    ("event_arg_info2", "EventArgInfo2", (16, 24)),
    ("event_info2", "EventInfo2", (24, 40)),
    ("lib_data_type_info", "LibDataTypeInfo", (56, 104)),
    ("lib_const_info", "LibConstInfo", (32, 48)),
    ("lib_info", "LibInfo", (144, 264)),
    ("lib_info2", "LibInfo2", (160, 296)),
    ("mdata", "MData", (8, 16)),
    ("event_notify", "EventNotify", (44, 44)),
    ("event_arg_value", "EventArgValue", (16, 24)),
    ("event_notify2", "EventNotify2", (224, 328)),
    ("image_decode_request", "ImageDecodeRequest", (12, 16)),
    ("decoded_image_rgba", "DecodedImageRgba", (24, 32)),
    ("json_handle", "JsonHandle", (4, 8)),
    ("json_box", "JsonBox", (4, 8)),
    ("json_vtable", "JsonVTable", (168, 328)),
    ("error_info_data", "ErrorInfoData", (16, 28)),
    ("async_vtable", "AsyncVTable", (96, 184)),
    ("ui_timer_host_vtable", "UiTimerHostVTable", (16, 24)),
    ("platform_override", "PlatformOverride", (24, 24)),
    ("platform_support_table", "PlatformSupportTable", (48, 48)),
    ("ServiceDesc", "ServiceDesc", (32, 48)),
    ("ServiceQuery", "ServiceQuery", (24, 32)),
    ("attr_kv", "ReflectAttrKv", (8, 16)),
    ("field_desc", "ReflectFieldDesc", (40, 56)),
    ("struct_desc", "ReflectStructDesc", (52, 72)),
    ("struct_arg", "ReflectStructArg", (24, 32)),
    ("attr_schema_item", "AttrSchemaItem", (40, 64)),
    ("attr_schema_table", "AttrSchemaTable", (28, 40)),
    ("attr_hook_param_desc", "AttrHookParamDesc", (20, 32)),
    ("attr_hook_registration", "AttrHookRegistration", (80, 120)),
)
