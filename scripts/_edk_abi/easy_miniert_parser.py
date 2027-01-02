"""Pure Easy EDK (.const.ez / .type.ez) parsers and MiniERT ABI mapping specifications."""

from __future__ import annotations

import re
from pathlib import Path

from .common import FieldSpec, StructSpec, eval_int_expr
from .cpp_parser import CppAbiData
from .rust_parser import RustAbiData

_EASY_TYPE_MAP: dict[str, str] = {
    "字节型": "u8",
    "短整数型": "i16",
    "短正整数型": "u16",
    "整数型": "i32",
    "正整数型": "u32",
    "逻辑型": "i32",
    "长整数型": "i64",
    "长正整数型": "u64",
    "小数型": "f32",
    "双精度小数型": "f64",
    "日期时间型": "f64",
    "平台整数型": "isize",
    "平台正整数型": "usize",
}


def parse_easy_consts(path: Path) -> dict[str, int]:
    consts: dict[str, int] = {}
    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        s = line.strip()
        if not s.startswith(".常量"):
            continue
        rest = s[len(".常量") :].strip()
        parts = [p.strip() for p in rest.split(",")]
        if len(parts) < 2:
            raise ValueError(f"{path}:{lineno}: malformed .常量 line: {line!r}")
        name, val_str = parts[0], parts[1]
        val = eval_int_expr(val_str)
        if name in consts:
            raise ValueError(f"{path}:{lineno}: duplicate constant {name!r}")
        consts[name] = val
    return consts


def _extract_doc_sizes(comment: str) -> tuple[int | None, int | None]:
    m32 = re.search(r"32位\s*=\s*(0x[0-9A-Fa-f]+|\d+)\s*字节", comment)
    m64 = re.search(r"64位\s*=\s*(0x[0-9A-Fa-f]+|\d+)\s*字节", comment)
    s32 = int(m32.group(1), 0) if m32 else None
    s64 = int(m64.group(1), 0) if m64 else None
    return (s32, s64)


def _extract_doc_offsets(comment: str) -> tuple[int | None, int | None]:
    m32 = re.search(r"32位(?:严格位于)?\s*\+\s*(0x[0-9A-Fa-f]+|\d+)(?!\.\.)", comment)
    m64 = re.search(r"64位(?:严格位于)?\s*\+\s*(0x[0-9A-Fa-f]+|\d+)(?!\.\.)", comment)
    o32 = int(m32.group(1), 0) if m32 else None
    o64 = int(m64.group(1), 0) if m64 else None
    return (o32, o64)


def parse_easy_types(path: Path) -> dict[str, StructSpec]:
    structs: dict[str, StructSpec] = {}
    cur_name: str | None = None
    cur_pack: int | None = None
    cur_doc_sizes: tuple[int | None, int | None] = (None, None)
    cur_fields: list[FieldSpec] = []

    def flush() -> None:
        nonlocal cur_name, cur_pack, cur_doc_sizes, cur_fields
        if cur_name is not None:
            structs[cur_name] = StructSpec(
                name=cur_name,
                pack=cur_pack,
                fields=tuple(cur_fields),
                doc_sizes=cur_doc_sizes,
            )
        cur_name = None
        cur_pack = None
        cur_doc_sizes = (None, None)
        cur_fields = []

    for lineno, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        s = line.strip()
        if not s or s.startswith("'") or s.startswith(".版本"):
            continue
        if s.startswith(".数据类型"):
            flush()
            rest = s[len(".数据类型") :].strip()
            parts = [p.strip() for p in rest.split(",", 2)]
            cur_name = parts[0]
            doc = parts[2] if len(parts) >= 3 else ""
            cur_doc_sizes = _extract_doc_sizes(doc)
            continue
        if s.startswith(".属性"):
            if cur_name is None:
                raise ValueError(f"{path}:{lineno}: .属性 outside .数据类型")
            rest = s[len(".属性") :].strip()
            parts = [p.strip() for p in rest.split(",")]
            if len(parts) >= 2 and parts[0] == "对齐长度":
                val = parts[1]
                cur_pack = None if val == "自然" else int(val, 0)
            continue
        if s.startswith(".成员"):
            if cur_name is None:
                raise ValueError(f"{path}:{lineno}: .成员 outside .数据类型")
            rest = s[len(".成员") :].strip()
            parts = [p.strip() for p in rest.split(",", 4)]
            if len(parts) < 2:
                raise ValueError(f"{path}:{lineno}: malformed .成员 line: {line!r}")
            fname, ftype = parts[0], parts[1]
            doc = parts[4] if len(parts) >= 5 else ""
            if ftype not in _EASY_TYPE_MAP:
                raise ValueError(f"{path}:{lineno}: unknown Easy type {ftype!r}")
            cur_fields.append(
                FieldSpec(
                    name=fname,
                    raw_type=ftype,
                    kind=_EASY_TYPE_MAP[ftype],
                    doc_offsets=_extract_doc_offsets(doc),
                )
            )
            continue
    flush()
    return structs


# Backwards-compatible aliases
parse_e26_consts = parse_easy_consts
parse_e26_types = parse_easy_types


EASY_STRUCT_PAIRS: tuple[tuple[str, str, str, bool], ...] = (
    # (easy_name, cpp_name, rust_name, one_to_one_fields)
    # EDK_MDATA_INF splits the 2-pointer-wide union into (数据低位, 数据高位) + 数据类型
    ("EDK_MDATA_INF", "mdata_inf", "MDataInf", False),
    ("EDK_ARG_INFO", "arg_info", "ArgInfo", True),
    ("EDK_CMD_INFO", "cmd_info", "CmdInfo", True),
    ("EDK_LIB_CONST_INFO", "lib_const_info", "LibConstInfo", True),
    ("EDK_MDATA", "mdata", "MData", True),
    ("EDK_LIB_INFO", "lib_info", "LibInfo", True),
)

MINIERT_STRUCT_TRIPLES: tuple[tuple[str, str, str, tuple[int, int]], ...] = (
    ("UnitRef", "munit", "UnitRef", (8, 8)),
    ("StatementCallData", "statement_call_data", "StatementCallData", (8, 16)),
    ("MDataInf", "mdata_inf", "MDataInf", (12, 20)),
)


def build_easy_expected_consts(cpp: CppAbiData, rust: RustAbiData) -> dict[str, int]:
    return {
        # Format & System Version & Language
        "EDK_LEGACY_LIB_FORMAT_VER": cpp.constants["legacy_lib_format_ver"],
        "EDK_LIB_FORMAT_VER": cpp.constants["lib_format_ver"],
        "EDK_OPENEASY_SYS_MAJOR_VER": cpp.constants["kOpenEasySystemMajorVer"],
        "EDK_OPENEASY_SYS_MINOR_VER": cpp.constants["kOpenEasySystemMinorVer"],
        "EDK_LANG_GBK": cpp.enums["lang"]["gbk"],
        "EDK_LANG_ENGLISH": cpp.enums["lang"]["english"],
        "EDK_LANG_BIG5": cpp.enums["lang"]["big5"],
        "EDK_LANG_SJIS_JP": cpp.enums["lang"]["sjis_jp"],
        "EDK_LANG_UTF8": cpp.enums["lang"]["utf8"],
        # NotifyLib
        "EDK_NL_SYS_NOTIFY_FUNCTION": rust.enums["NotifyLib"]["SYS_NOTIFY_FUNCTION"],
        "EDK_NL_FREE_LIB_DATA": rust.enums["NotifyLib"]["FREE_LIB_DATA"],
        "EDK_NL_GET_COM_INTERFACE_IID": rust.enums["NotifyLib"]["GET_COM_INTERFACE_IID"],
        "EDK_NL_CONVERT_UNIT_PROPERTY": rust.enums["NotifyLib"]["CONVERT_UNIT_PROPERTY"],
        "EDK_NL_GET_CMD_FUNC_NAMES": rust.enums["NotifyLib"]["GET_CMD_FUNC_NAMES"],
        "EDK_NL_GET_NOTIFY_LIB_FUNC_NAME": rust.enums["NotifyLib"]["GET_NOTIFY_LIB_FUNC_NAME"],
        "EDK_NL_GET_DEPENDENT_LIBS": rust.enums["NotifyLib"]["GET_DEPENDENT_LIBS"],
        "EDK_NL_UNLOAD_FROM_IDE": rust.enums["NotifyLib"]["UNLOAD_FROM_IDE"],
        "EDK_NL_IDE_READY": rust.enums["NotifyLib"]["IDE_READY"],
        # NotifySys (NAS_* & NRS_*)
        "EDK_NAS_GET_LANG_ID": rust.enums["NotifySys"]["NAS_GET_LANG_ID"],
        "EDK_NAS_GET_VER": rust.enums["NotifySys"]["NAS_GET_VER"],
        "EDK_NAS_GET_PATH": rust.enums["NotifySys"]["NAS_GET_PATH"],
        "EDK_NAS_GET_JSON_VTABLE": rust.enums["NotifySys"]["NAS_GET_JSON_VTABLE"],
        "EDK_NAS_GET_ATTR_SCHEMA": rust.enums["NotifySys"]["NAS_GET_ATTR_SCHEMA"],
        "EDK_NAS_GET_ASYNC_VTABLE": rust.enums["NotifySys"]["NAS_GET_ASYNC_VTABLE"],
        "EDK_NAS_GET_GUI_VTABLE": rust.enums["NotifySys"]["NAS_GET_GUI_VTABLE"],
        "EDK_NRS_DO_EVENTS": rust.enums["NotifySys"]["NRS_DO_EVENTS"],
        "EDK_NRS_FREE_ARY": rust.enums["NotifySys"]["NRS_FREE_ARY"],
        "EDK_NRS_MALLOC": rust.enums["NotifySys"]["NRS_MALLOC"],
        "EDK_NRS_MFREE": rust.enums["NotifySys"]["NRS_MFREE"],
        "EDK_NRS_MREALLOC": rust.enums["NotifySys"]["NRS_MREALLOC"],
        "EDK_NRS_RUNTIME_ERR": rust.enums["NotifySys"]["NRS_RUNTIME_ERR"],
        "EDK_NRS_EXIT_PROGRAM": rust.enums["NotifySys"]["NRS_EXIT_PROGRAM"],
        "EDK_NRS_GET_DATA_TYPE_KIND": rust.enums["NotifySys"]["NRS_GET_DATA_TYPE_KIND"],
        "EDK_NRS_GET_PRG_TYPE": rust.enums["NotifySys"]["NRS_GET_PRG_TYPE"],
        # NotifyResult & ProgramType
        "EDK_NR_OK": rust.enums["notify_result"]["OK"],
        "EDK_NR_ERR": rust.enums["notify_result"]["ERR"],
        "EDK_NR_DELAY_FREE": rust.enums["notify_result"]["DELAY_FREE"],
        "EDK_PT_EDIT_VER": rust.enums["ProgramType"]["EDIT_VER"],
        "EDK_PT_DEBUG_RUN_VER": rust.enums["ProgramType"]["DEBUG_RUN_VER"],
        "EDK_PT_RELEASE_RUN_VER": rust.enums["ProgramType"]["RELEASE_RUN_VER"],
        # System Data Types (SDT_* & DT_IS_*)
        "EDK_SDT_NULL": rust.constants["SDT_NULL"],
        "EDK_SDT_ALL": rust.constants["SDT_ALL"],
        "EDK_SDT_BYTE": rust.constants["SDT_BYTE"],
        "EDK_SDT_SHORT": rust.constants["SDT_SHORT"],
        "EDK_SDT_INT": rust.constants["SDT_INT"],
        "EDK_SDT_INT64": rust.constants["SDT_INT64"],
        "EDK_SDT_FLOAT": rust.constants["SDT_FLOAT"],
        "EDK_SDT_DOUBLE": rust.constants["SDT_DOUBLE"],
        "EDK_SDT_UINT32": rust.constants["SDT_UINT32"],
        "EDK_SDT_UINT64": rust.constants["SDT_UINT64"],
        "EDK_SDT_UINT16": rust.constants["SDT_UINT16"],
        "EDK_SDT_INT_PTR": rust.constants["SDT_INT_PTR"],
        "EDK_SDT_PTR": rust.constants["SDT_PTR"],
        "EDK_SDT_BOOL": rust.constants["SDT_BOOL"],
        "EDK_SDT_DATE_TIME": rust.constants["SDT_DATE_TIME"],
        "EDK_SDT_TEXT": rust.constants["SDT_TEXT"],
        "EDK_SDT_BIN": rust.constants["SDT_BIN"],
        "EDK_SDT_SUB_PTR": rust.constants["SDT_SUB_PTR"],
        "EDK_SDT_STATEMENT": rust.constants["SDT_STATEMENT"],
        "EDK_DT_IS_ARY": rust.constants["DT_IS_ARY"],
        "EDK_DT_IS_VAR": rust.constants["DT_IS_VAR"],
        # OS Flags
        "EDK_OS_WIN": rust.enums["OsFlag"]["WINDOWS"],
        "EDK_OS_LINUX": rust.enums["OsFlag"]["LINUX"],
        "EDK_OS_UNIX": rust.enums["OsFlag"]["UNIX"],
        "EDK_OS_ANDROID": rust.enums["OsFlag"]["ANDROID"],
        "EDK_OS_ALL": rust.enums["OsFlag"]["ALL"],
        "EDK_CMD_OS_ALL": rust.enums["CommandState"]["OS_ALL"],
        # CommandLevel / ArgState / CommandState / LibState
        "EDK_LVL_SIMPLE": rust.enums["CommandLevel"]["SIMPLE"],
        "EDK_LVL_SECONDARY": rust.enums["CommandLevel"]["SECONDARY"],
        "EDK_LVL_HIGH": rust.enums["CommandLevel"]["HIGH"],
        "EDK_AS_NONE": rust.enums["ArgState"]["NONE"],
        "EDK_AS_HAS_DEFAULT_VALUE": rust.enums["ArgState"]["HAS_DEFAULT_VALUE"],
        "EDK_AS_DEFAULT_VALUE_IS_EMPTY": rust.enums["ArgState"]["DEFAULT_VALUE_EMPTY"],
        "EDK_AS_RECEIVE_VAR": rust.enums["ArgState"]["RECEIVE_VAR"],
        "EDK_AS_RECEIVE_VAR_ARRAY": rust.enums["ArgState"]["RECEIVE_VAR_ARRAY"],
        "EDK_AS_RECEIVE_VAR_OR_ARRAY": rust.enums["ArgState"]["RECEIVE_VAR_OR_ARRAY"],
        "EDK_AS_RECEIVE_ARRAY_DATA": rust.enums["ArgState"]["RECEIVE_ARRAY_DATA"],
        "EDK_AS_RECEIVE_ALL_TYPE_DATA": rust.enums["ArgState"]["RECEIVE_ALL_TYPE"],
        "EDK_CT_NONE": rust.enums["CommandState"]["NONE"],
        "EDK_CT_IS_HIDED": rust.enums["CommandState"]["HIDDEN"],
        "EDK_CT_ALLOW_APPEND_ARG": rust.enums["CommandState"]["ALLOW_APPEND_NEW_ARG"],
        "EDK_CT_RETURN_ARY": rust.enums["CommandState"]["RETURN_ARRAY"],
        "EDK_CT_ASYNC": rust.enums["CommandState"]["ASYNC"],
        "EDK_CT_FALLIBLE": rust.enums["CommandState"]["FALLIBLE"],
        "EDK_LBS_NONE": rust.enums["LibState"]["NONE"],
        "EDK_LBS_NO_EDIT_INFO": rust.enums["LibState"]["NO_EDIT_INFO"],
    }


def resolve_easy_constant(name: str, expected: dict[str, int], rust: RustAbiData) -> int | None:
    if name in expected:
        return expected[name]
    if name.startswith(("EDK_NAS_", "EDK_NRS_", "EDK_NES_")):
        return rust.enums["NotifySys"].get(name[4:])
    if name.startswith("EDK_NL_"):
        return rust.enums["NotifyLib"].get(name[7:])
    if name.startswith("EDK_SDT_"):
        return rust.constants.get(name[4:])
    return None


def build_miniert_required_consts(rust: RustAbiData) -> dict[str, int]:
    req: dict[str, int] = {
        "LEGACY_LIB_FORMAT_VER": rust.constants["LEGACY_LIB_FORMAT_VER"],
        "LIB_FORMAT_VER": rust.constants["LIB_FORMAT_VER"],
        "OPENEASY_SYSTEM_MAJOR_VER": rust.constants["OPENEASY_SYSTEM_MAJOR_VER"],
        "OPENEASY_SYSTEM_MINOR_VER": rust.constants["OPENEASY_SYSTEM_MINOR_VER"],
        "ERT_MAJOR_VER": rust.constants["ERT_MAJOR_VER"],
        "ERT_MINOR_VER": rust.constants["ERT_MINOR_VER"],
        "LANG_GBK": rust.enums["Lang"]["GBK"],
        "LANG_ENGLISH": rust.enums["Lang"]["ENGLISH"],
        "LANG_BIG5": rust.enums["Lang"]["BIG5"],
        "LANG_SHIFT_JIS": rust.enums["Lang"]["SHIFT_JIS"],
        "LANG_UTF8": rust.enums["Lang"]["UTF8"],
        "PT_EDIT_VER": rust.enums["ProgramType"]["EDIT_VER"],
        "PT_DEBUG_RUN_VER": rust.enums["ProgramType"]["DEBUG_RUN_VER"],
        "PT_RELEASE_RUN_VER": rust.enums["ProgramType"]["RELEASE_RUN_VER"],
        "OS_WINDOWS": rust.enums["OsFlag"]["WINDOWS"],
        "OS_LINUX": rust.enums["OsFlag"]["LINUX"],
        "OS_UNIX": rust.enums["OsFlag"]["UNIX"],
        "OS_ANDROID": rust.enums["OsFlag"]["ANDROID"],
        "OS_ALL": rust.enums["OsFlag"]["ALL"],
        "DT_IS_ARY": rust.constants["DT_IS_ARY"],
        "DT_IS_VAR": rust.constants["DT_IS_VAR"],
        "NL_SYS_NOTIFY_FUNCTION": rust.enums["NotifyLib"]["SYS_NOTIFY_FUNCTION"],
        "NL_FREE_LIB_DATA": rust.enums["NotifyLib"]["FREE_LIB_DATA"],
        "NAS_GET_LANG_ID": rust.enums["NotifySys"]["NAS_GET_LANG_ID"],
        "NAS_GET_VER": rust.enums["NotifySys"]["NAS_GET_VER"],
        "NAS_GET_PATH": rust.enums["NotifySys"]["NAS_GET_PATH"],
        "NRS_FREE_ARY": rust.enums["NotifySys"]["NRS_FREE_ARY"],
        "NRS_MALLOC": rust.enums["NotifySys"]["NRS_MALLOC"],
        "NRS_MFREE": rust.enums["NotifySys"]["NRS_MFREE"],
        "NRS_MREALLOC": rust.enums["NotifySys"]["NRS_MREALLOC"],
        "NRS_RUNTIME_ERR": rust.enums["NotifySys"]["NRS_RUNTIME_ERR"],
        "NRS_EXIT_PROGRAM": rust.enums["NotifySys"]["NRS_EXIT_PROGRAM"],
        "NRS_GET_DATA_TYPE_KIND": rust.enums["NotifySys"]["NRS_GET_DATA_TYPE_KIND"],
        "NRS_GET_PRG_TYPE": rust.enums["NotifySys"]["NRS_GET_PRG_TYPE"],
        "NR_OK": rust.enums["notify_result"]["OK"],
        "NR_ERR": rust.enums["notify_result"]["ERR"],
        "NR_DELAY_FREE": rust.enums["notify_result"]["DELAY_FREE"],
    }
    for sdt_name in (
        "SDT_NULL", "SDT_ALL", "SDT_BYTE", "SDT_SHORT", "SDT_INT", "SDT_INT64",
        "SDT_FLOAT", "SDT_DOUBLE", "SDT_UINT32", "SDT_UINT64", "SDT_UINT16",
        "SDT_INT_PTR", "SDT_PTR", "SDT_BOOL", "SDT_DATE_TIME", "SDT_TEXT",
        "SDT_BIN", "SDT_SUB_PTR", "SDT_STATEMENT",
    ):
        req[sdt_name] = rust.constants[sdt_name]
    return req
