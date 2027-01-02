"""4-way EDK ABI cross-checking engine across C++, Rust, pure Easy, and Mobile MiniERT."""

from __future__ import annotations

import re
from pathlib import Path
from typing import Callable

from .common import StructSpec, compute_struct_layout, norm_key
from .cpp_parser import (
    CPP_RUST_STRUCTS,
    CRITICAL_NOTIFY_SYS,
    SCALAR_CONST_PAIRS,
    SDT_CPP_TO_RUST,
    CppAbiData,
    parse_cpp_abi,
)
from .easy_miniert_parser import (
    EASY_STRUCT_PAIRS,
    MINIERT_STRUCT_TRIPLES,
    build_easy_expected_consts,
    build_miniert_required_consts,
    parse_easy_consts,
    parse_easy_types,
    resolve_easy_constant,
)
from .rust_parser import RustAbiData, parse_rust_abi


class Verifier:
    def __init__(self, repo_root: Path, verbose: bool = False) -> None:
        self.repo_root = repo_root
        self.verbose = verbose
        self.errors: list[str] = []
        self.checks_passed: int = 0
        self.section_counts: list[tuple[str, int]] = []

    def fail(self, msg: str) -> None:
        self.errors.append(msg)

    def ok(self) -> None:
        self.checks_passed += 1

    def check_eq(self, label: str, actual: object, expected: object, context: str = "") -> None:
        if actual != expected:
            suffix = f" ({context})" if context else ""
            self.fail(f"[MISMATCH] {label}: actual={actual!r}, expected={expected!r}{suffix}")
        else:
            self.ok()

    def check_enum_parity_cpp_rust(
        self,
        cpp: CppAbiData,
        rust: RustAbiData,
        cpp_enum: str,
        rust_enum: str,
        *,
        cpp_aliases: set[str] | None = None,
        rust_aliases: set[str] | None = None,
        key_rename_cpp_to_rust: dict[str, str] | None = None,
        rust_extra_validator: Callable[[str, int], bool] | None = None,
    ) -> int:
        before = self.checks_passed
        c_map = cpp.enums.get(cpp_enum)
        r_map = rust.enums.get(rust_enum)
        if c_map is None:
            self.fail(f"[MISSING] C++ enum {cpp_enum!r} not found in edk/include/edk/abi.hpp")
            return 0
        if r_map is None:
            self.fail(f"[MISSING] Rust enum/mod {rust_enum!r} not found in edk/rust/crates/edk-abi/src/")
            return 0

        cpp_aliases = cpp_aliases or set()
        rust_aliases = rust_aliases or set()
        rename = {norm_key(k): norm_key(v) for k, v in (key_rename_cpp_to_rust or {}).items()}

        c_norm: dict[str, tuple[str, int]] = {}
        for k, v in c_map.items():
            if k in cpp_aliases:
                continue
            nk = rename.get(norm_key(k), norm_key(k))
            c_norm[nk] = (k, v)

        r_norm: dict[str, tuple[str, int]] = {}
        for k, v in r_map.items():
            if k in rust_aliases:
                continue
            r_norm[norm_key(k)] = (k, v)

        for nk, (ck, cv) in c_norm.items():
            if nk not in r_norm:
                self.fail(
                    f"[MISSING] {cpp_enum}::{ck} (= {cv}) exists in C++ abi.hpp "
                    f"but has no counterpart in Rust {rust_enum}"
                )
            else:
                rk, rv = r_norm[nk]
                self.check_eq(f"C++ {cpp_enum}::{ck} == Rust {rust_enum}::{rk}", rv, cv)

        for nk, (rk, rv) in r_norm.items():
            if nk in c_norm:
                continue
            if rust_extra_validator is not None and rust_extra_validator(rk, rv):
                self.ok()
            else:
                self.fail(f"[MISSING] Rust {rust_enum}::{rk} (= {rv}) has no counterpart in C++ {cpp_enum}")

        return self.checks_passed - before

    def check_struct_layout_pair(
        self,
        label: str,
        spec_a: StructSpec,
        types_a: dict[str, StructSpec],
        spec_b: StructSpec,
        types_b: dict[str, StructSpec],
        *,
        compare_fields_one_to_one: bool = True,
        expected_sizes: tuple[int, int] | None = None,
    ) -> int:
        before = self.checks_passed
        self.check_eq(f"{label} pack alignment", spec_b.pack, spec_a.pack)
        if compare_fields_one_to_one:
            self.check_eq(f"{label} field count", len(spec_b.fields), len(spec_a.fields))

        for ptr_size, arch_label in ((4, "32-bit"), (8, "64-bit")):
            lay_a = compute_struct_layout(spec_a, types_a, ptr_size)
            lay_b = compute_struct_layout(spec_b, types_b, ptr_size)
            self.check_eq(f"{label} [{arch_label}] sizeof", lay_b.size, lay_a.size)
            self.check_eq(f"{label} [{arch_label}] alignof", lay_b.align, lay_a.align)
            if expected_sizes is not None:
                exp_sz = expected_sizes[0] if ptr_size == 4 else expected_sizes[1]
                self.check_eq(f"{label} [{arch_label}] documented sizeof", lay_a.size, exp_sz)
            if compare_fields_one_to_one and len(lay_a.offsets) == len(lay_b.offsets):
                for (na, oa, sa, _), (nb, ob, sb, _) in zip(lay_a.offsets, lay_b.offsets):
                    self.check_eq(f"{label} [{arch_label}] field offset ({na} vs {nb})", ob, oa)
                    self.check_eq(f"{label} [{arch_label}] field size ({na} vs {nb})", sb, sa)
        return self.checks_passed - before

    def _verify_cpp_rust_enums_and_consts(
        self, cpp: CppAbiData, rust: RustAbiData
    ) -> dict[str, StructSpec]:
        sec1 = 0
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "NotifySys", "NotifySys")
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "NotifyLib", "NotifyLib")
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "NotifyResult", "notify_result")
        for critical_name, expected_id in CRITICAL_NOTIFY_SYS:
            self.check_eq(
                f"Critical NotifySys::{critical_name}",
                rust.enums["NotifySys"].get(critical_name),
                expected_id,
            )
            sec1 += 1

        sdt_cpp = cpp.enums["SystemDataType"]
        self.check_eq("C++ SystemDataType count", len(sdt_cpp), len(SDT_CPP_TO_RUST))
        sec1 += 1
        rust_sdt_keys = {k for k in rust.constants if k.startswith("SDT_")}
        self.check_eq("Rust SDT_* constant set", rust_sdt_keys, set(SDT_CPP_TO_RUST.values()))
        sec1 += 1
        for ck, rk in SDT_CPP_TO_RUST.items():
            self.check_eq(f"C++ SystemDataType::{ck} == Rust {rk}", rust.constants.get(rk), sdt_cpp.get(ck))
            sec1 += 1

        os_flags = cpp.enums["OsFlag"]
        os_32_map = {
            "OS_WIN": os_flags["Windows"],
            "OS_LINUX": os_flags["Linux"],
            "OS_UNIX": os_flags["Unix"],
            "OS_ANDROID": os_flags["Android"],
            "OS_ALL": os_flags["All"],
        }
        os_16_map = {k: (v >> 16) for k, v in os_32_map.items()}

        sec1 += self.check_enum_parity_cpp_rust(
            cpp,
            rust,
            "lang",
            "Lang",
            cpp_aliases={"Gbk", "English", "Big5", "ShiftJis", "Utf8"},
            key_rename_cpp_to_rust={"sjis_jp": "SHIFT_JIS"},
        )
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "OsFlag", "OsFlag")
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "level", "CommandLevel", rust_aliases={"MEDIUM"})
        self.check_eq(
            "Rust CommandLevel::MEDIUM == SECONDARY",
            rust.enums["CommandLevel"].get("MEDIUM"),
            rust.enums["CommandLevel"].get("SECONDARY"),
        )
        sec1 += 1
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "ArgState", "ArgState", rust_aliases={"OPTIONAL"})
        self.check_eq(
            "Rust ArgState::OPTIONAL == DEFAULT_VALUE_EMPTY",
            rust.enums["ArgState"].get("OPTIONAL"),
            rust.enums["ArgState"].get("DEFAULT_VALUE_EMPTY"),
        )
        sec1 += 1
        sec1 += self.check_enum_parity_cpp_rust(
            cpp, rust, "CommandState", "CommandState",
            rust_extra_validator=lambda k, v: k in os_16_map and v == os_16_map[k],
        )
        sec1 += self.check_enum_parity_cpp_rust(
            cpp, rust, "DataTypeState", "DataTypeState",
            rust_extra_validator=lambda k, v: k in os_32_map and v == os_32_map[k],
        )
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "ElementState", "ElementState")
        sec1 += self.check_enum_parity_cpp_rust(cpp, rust, "ConstType", "ConstType")
        sec1 += self.check_enum_parity_cpp_rust(
            cpp, rust, "LibState", "LibState",
            rust_extra_validator=lambda k, v: k in os_32_map and v == os_32_map[k],
        )
        for enum_name in (
            "InterfaceId", "PropertyKind", "PropertyState", "EventState", "EventArgState",
            "LangCnvFlag", "DataTypeKind", "ProgramType", "NotifyUnit", "NasPathKind",
            "AddNewElementType", "NewVarExtentType", "EventArgValueFlag", "JsonKind",
        ):
            sec1 += self.check_enum_parity_cpp_rust(cpp, rust, enum_name, enum_name)

        for ck, rk in SCALAR_CONST_PAIRS:
            self.check_eq(f"C++ {ck} == Rust {rk}", rust.constants.get(rk), cpp.constants.get(ck))
            sec1 += 1

        ext_cpp_structs: dict[str, StructSpec] = dict(cpp.structs)
        cpp_platform_path = self.repo_root / "edk/include/edk/platform.hpp"
        cpp_service_path = self.repo_root / "edk/include/edk/service_registry.hpp"
        cpp_reflect_path = self.repo_root / "edk/include/edk/reflect.hpp"
        cpp_attrs_path = self.repo_root / "edk/include/edk/attributes.hpp"

        if cpp_platform_path.is_file():
            cpp_plat = parse_cpp_abi(cpp_platform_path, strict_structs=False)
            ext_cpp_structs.update(cpp_plat.structs)
            sec1 += self.check_enum_parity_cpp_rust(cpp_plat, rust, "ExtOs", "ExtOs")
            sec1 += self.check_enum_parity_cpp_rust(cpp_plat, rust, "EntryKind", "PlatformEntryKind")
            sec1 += self.check_enum_parity_cpp_rust(cpp_plat, rust, "OverrideMode", "PlatformOverrideMode")
            sec1 += self.check_enum_parity_cpp_rust(cpp_plat, rust, "TableFlags", "PlatformTableFlags")
            self.check_eq(
                "C++ kPlatformTableAbiVersion == Rust PLATFORM_TABLE_ABI_VERSION",
                rust.constants.get("PLATFORM_TABLE_ABI_VERSION"),
                cpp_plat.constants.get("kPlatformTableAbiVersion"),
            )
            self.check_eq(
                "C++ kMaxPlatformOverrides == Rust MAX_PLATFORM_OVERRIDES",
                rust.constants.get("MAX_PLATFORM_OVERRIDES"),
                cpp_plat.constants.get("kMaxPlatformOverrides"),
            )
            sec1 += 2
        if cpp_service_path.is_file():
            cpp_svc = parse_cpp_abi(cpp_service_path, strict_structs=False)
            ext_cpp_structs.update(cpp_svc.structs)
            for ck, rk in (
                ("kServiceAbiVersion", "SERVICE_ABI_VERSION"),
                ("kServiceFlagNone", "SERVICE_FLAG_NONE"),
                ("kServiceFlagThreadConfined", "SERVICE_FLAG_THREAD_CONFINED"),
            ):
                self.check_eq(f"C++ {ck} == Rust {rk}", rust.constants.get(rk), cpp_svc.constants.get(ck))
                sec1 += 1
        if cpp_reflect_path.is_file():
            cpp_ref = parse_cpp_abi(cpp_reflect_path, strict_structs=False)
            ext_cpp_structs.update(cpp_ref.structs)
            sec1 += self.check_enum_parity_cpp_rust(cpp_ref, rust, "TypeKind", "reflect_type")
            sec1 += self.check_enum_parity_cpp_rust(cpp_ref, rust, "FieldFlags", "reflect_field_flag")
            sec1 += self.check_enum_parity_cpp_rust(cpp_ref, rust, "StructArgFlags", "reflect_struct_arg_flag")
            for ck, rk in (
                ("kReflectAbiVersionV1", "REFLECT_ABI_VERSION_V1"),
                ("kReflectAbiVersion", "REFLECT_ABI_VERSION"),
            ):
                self.check_eq(f"C++ {ck} == Rust {rk}", rust.constants.get(rk), cpp_ref.constants.get(ck))
                sec1 += 1
        if cpp_attrs_path.is_file():
            cpp_attr = parse_cpp_abi(cpp_attrs_path, strict_structs=False)
            ext_cpp_structs.update(cpp_attr.structs)
            for ce, re_mod in (
                ("HookFlags", "attr_hook_flags"),
                ("TargetMask", "attr_target_mask"),
                ("ValueKind", "attr_value_kind"),
                ("Origin", "attr_origin"),
                ("SchemaFlags", "attr_schema_flags"),
                ("AttrHookTargetKind", "attr_hook_target_kind"),
                ("AttrHookRegFlags", "attr_hook_reg_flags"),
            ):
                sec1 += self.check_enum_parity_cpp_rust(cpp_attr, rust, ce, re_mod)
            for ck, rk in (
                ("kAttrSchemaAbiVersionV1", "ATTR_SCHEMA_ABI_VERSION_V1"),
                ("kAttrSchemaAbiVersion", "ATTR_SCHEMA_ABI_VERSION"),
                ("kNoHookCmdSlot", "NO_HOOK_CMD_SLOT"),
                ("kAttrHookAbiVersion", "ATTR_HOOK_ABI_VERSION"),
            ):
                self.check_eq(f"C++ {ck} == Rust {rk}", rust.constants.get(rk), cpp_attr.constants.get(ck))
                sec1 += 1

        self.section_counts.append(("C++ abi.hpp <-> Rust edk-abi enums/flags/constants", sec1))
        return ext_cpp_structs

    def run(self) -> int:
        cpp_path = self.repo_root / "edk/include/edk/abi.hpp"
        rust_path = self.repo_root / "edk/rust/crates/edk-abi/src/lib.rs"
        easy_consts_path = self.repo_root / "edk/easy/src/edk_abi_consts.const.ez"
        easy_types_path = self.repo_root / "edk/easy/src/edk_abi_types.type.ez"
        miniert_path = self.repo_root / "mobile_rt/miniert/src/abi.rs"

        for p in (cpp_path, rust_path, easy_consts_path, easy_types_path, miniert_path):
            if not p.is_file():
                self.fail(f"[MISSING FILE] Required ABI source not found: {p}")
        if self.errors:
            return 1

        cpp = parse_cpp_abi(cpp_path)
        rust = parse_rust_abi(rust_path)
        easy_consts = parse_easy_consts(easy_consts_path)
        easy_types = parse_easy_types(easy_types_path)
        miniert = parse_rust_abi(miniert_path)

        # Section 1: C++ <-> Rust enums, flags & constants
        ext_cpp_structs = self._verify_cpp_rust_enums_and_consts(cpp, rust)

        # Section 2: C++ <-> Rust struct layouts (32-bit & 64-bit)
        sec2 = 0
        for cname, rname, exp_sizes in CPP_RUST_STRUCTS:
            cspec = ext_cpp_structs.get(cname)
            rspec = rust.structs.get(rname)
            if cspec is None:
                self.fail(f"[MISSING] C++ struct {cname!r} not found in edk/include/edk/*.hpp")
                continue
            if rspec is None:
                self.fail(f"[MISSING] Rust struct {rname!r} not found in edk-abi/src/")
                continue
            sec2 += self.check_struct_layout_pair(
                f"C++ {cname} <-> Rust {rname}",
                cspec, ext_cpp_structs, rspec, rust.structs,
                expected_sizes=exp_sizes,
            )
        self.section_counts.append(("C++ abi.hpp <-> Rust edk-abi struct layouts (x86/x64)", sec2))

        # Section 3: Pure Easy EDK constants
        sec3 = 0
        easy_expected = build_easy_expected_consts(cpp, rust)
        for name, exp_val in easy_expected.items():
            if name not in easy_consts:
                self.fail(f"[MISSING] Easy constant {name} missing from edk/easy/src/edk_abi_consts.const.ez")
            else:
                self.check_eq(f"Easy {name}", easy_consts[name], exp_val)
                sec3 += 1
        for name, val in easy_consts.items():
            if name in easy_expected:
                continue
            resolved = resolve_easy_constant(name, easy_expected, rust)
            if resolved is None:
                self.fail(
                    f"[UNMAPPED] Easy constant {name} (= {val}) in edk_abi_consts.const.ez "
                    f"is not mapped to C++/Rust ABI — update scripts/_edk_abi/easy_miniert_parser.py"
                )
            else:
                self.check_eq(f"Easy {name}", val, resolved)
                sec3 += 1
        self.section_counts.append(("Pure Easy edk_abi_consts.const.ez <-> C++/Rust", sec3))

        # Section 4: Pure Easy struct layouts
        sec4 = 0
        for easy_name, cpp_name, rust_name, one_to_one in EASY_STRUCT_PAIRS:
            espec = easy_types.get(easy_name)
            if espec is None:
                self.fail(f"[MISSING] Easy struct {easy_name} not found in edk/easy/src/edk_abi_types.type.ez")
                continue
            cspec = cpp.structs[cpp_name]
            rspec = rust.structs[rust_name]
            sec4 += self.check_struct_layout_pair(
                f"Easy {easy_name} <-> C++ {cpp_name}",
                cspec, cpp.structs, espec, easy_types, compare_fields_one_to_one=one_to_one,
            )
            sec4 += self.check_struct_layout_pair(
                f"Easy {easy_name} <-> Rust {rust_name}",
                rspec, rust.structs, espec, easy_types, compare_fields_one_to_one=one_to_one,
            )
            if easy_name == "EDK_MDATA_INF":
                self.check_eq("Easy EDK_MDATA_INF field count", len(espec.fields), 3)
                self.check_eq("Easy EDK_MDATA_INF field kinds", [f.kind for f in espec.fields], ["usize", "usize", "u32"])
                lay32 = compute_struct_layout(espec, easy_types, 4)
                lay64 = compute_struct_layout(espec, easy_types, 8)
                self.check_eq("Easy EDK_MDATA_INF [32-bit] dt offset", lay32.offsets[2][1], 8)
                self.check_eq("Easy EDK_MDATA_INF [64-bit] dt offset", lay64.offsets[2][1], 16)
                sec4 += 4

            lay32 = compute_struct_layout(espec, easy_types, 4)
            lay64 = compute_struct_layout(espec, easy_types, 8)
            doc_s32, doc_s64 = espec.doc_sizes
            if doc_s32 is not None:
                self.check_eq(f"Easy {easy_name} doc comment 32-bit size", lay32.size, doc_s32)
                sec4 += 1
            if doc_s64 is not None:
                self.check_eq(f"Easy {easy_name} doc comment 64-bit size", lay64.size, doc_s64)
                sec4 += 1
            for field, (_, o32, _, _), (_, o64, _, _) in zip(espec.fields, lay32.offsets, lay64.offsets):
                doc_o32, doc_o64 = field.doc_offsets
                if doc_o32 is not None:
                    self.check_eq(f"Easy {easy_name}.{field.name} doc comment 32-bit offset", o32, doc_o32)
                    sec4 += 1
                if doc_o64 is not None:
                    self.check_eq(f"Easy {easy_name}.{field.name} doc comment 64-bit offset", o64, doc_o64)
                    sec4 += 1

        verified_easy_structs = {x[0] for x in EASY_STRUCT_PAIRS}
        for sname in easy_types:
            if sname not in verified_easy_structs:
                self.fail(
                    f"[UNMAPPED] Easy struct {sname} in edk_abi_types.type.ez "
                    f"is not mapped to C++/Rust ABI — update scripts/_edk_abi/easy_miniert_parser.py"
                )
        self.section_counts.append(("Pure Easy edk_abi_types.type.ez <-> C++/Rust layouts", sec4))

        # Section 5: Mobile MiniERT <-> C++/Rust
        sec5 = 0
        for k, v in miniert.enums.get("NotifySys", {}).items():
            self.check_eq(f"MiniERT NotifySys::{k} == Rust edk-abi", v, rust.enums["NotifySys"].get(k))
            if k in miniert.constants:
                self.check_eq(f"MiniERT pub const {k} == NotifySys::{k}", miniert.constants[k], v)
                sec5 += 1
            sec5 += 1
        for k, v in miniert.enums.get("NotifyLib", {}).items():
            self.check_eq(f"MiniERT NotifyLib::{k} == Rust edk-abi", v, rust.enums["NotifyLib"].get(k))
            nl_const = f"NL_{k}"
            if nl_const in miniert.constants:
                self.check_eq(f"MiniERT pub const {nl_const} == NotifyLib::{k}", miniert.constants[nl_const], v)
                sec5 += 1
            sec5 += 1

        miniert_required = build_miniert_required_consts(rust)
        for name, exp_val in miniert_required.items():
            if name not in miniert.constants:
                self.fail(f"[MISSING] MiniERT constant {name} missing from mobile_rt/miniert/src/abi.rs")
            else:
                self.check_eq(f"MiniERT {name}", miniert.constants[name], exp_val)
                sec5 += 1
        for name, val in miniert.constants.items():
            if name in miniert_required:
                continue
            if name.startswith(("NAS_", "NRS_", "NES_")):
                self.check_eq(f"MiniERT {name} == Rust NotifySys", val, rust.enums["NotifySys"].get(name))
                sec5 += 1
            elif name.startswith("NL_"):
                self.check_eq(f"MiniERT {name} == Rust NotifyLib", val, rust.enums["NotifyLib"].get(name[3:]))
                sec5 += 1
            elif name.startswith("SDT_"):
                self.check_eq(f"MiniERT {name} == Rust SDT", val, rust.constants.get(name))
                sec5 += 1
            else:
                self.fail(
                    f"[UNMAPPED] MiniERT constant {name} (= {val}) in mobile_rt/miniert/src/abi.rs "
                    f"is not mapped to C++/Rust ABI — update scripts/_edk_abi/easy_miniert_parser.py"
                )

        for mname, cname, rname, exp_sizes in MINIERT_STRUCT_TRIPLES:
            mspec = miniert.structs.get(mname)
            if mspec is None:
                self.fail(f"[MISSING] MiniERT struct {mname} not found in mobile_rt/miniert/src/abi.rs")
                continue
            sec5 += self.check_struct_layout_pair(
                f"MiniERT {mname} <-> Rust {rname}",
                rust.structs[rname], rust.structs, mspec, miniert.structs, expected_sizes=exp_sizes,
            )
            sec5 += self.check_struct_layout_pair(
                f"MiniERT {mname} <-> C++ {cname}",
                cpp.structs[cname], cpp.structs, mspec, miniert.structs, expected_sizes=exp_sizes,
            )
        self.section_counts.append(("Mobile MiniERT abi.rs <-> C++/Rust", sec5))

        # Section 6: Satellite mirrors & host helpers
        sec6 = 0
        easy_host_path = self.repo_root / "edk/easy/src/edk_host.ez"
        if easy_host_path.is_file():
            host_src = easy_host_path.read_text(encoding="utf-8")
            m64 = re.search(
                r"mdata尺寸\s*＝\s*(\d+)\s*且\s*arg尺寸\s*＝\s*(\d+)\s*且\s*cmd尺寸\s*＝\s*(\d+)\s*且\s*lib尺寸\s*＝\s*(\d+)",
                host_src,
            )
            m32 = re.search(
                r"指针宽度\s*＝\s*4\s*且\s*mdata尺寸\s*＝\s*(\d+)\s*且\s*arg尺寸\s*＝\s*(\d+)\s*且\s*cmd尺寸\s*＝\s*(\d+)\s*且\s*lib尺寸\s*＝\s*(\d+)",
                host_src,
            )
            if m64 and m32:
                for label, sname, got32, got64 in (
                    ("EDK_MDATA_INF", "mdata_inf", int(m32.group(1)), int(m64.group(1))),
                    ("EDK_ARG_INFO", "arg_info", int(m32.group(2)), int(m64.group(2))),
                    ("EDK_CMD_INFO", "cmd_info", int(m32.group(3)), int(m64.group(3))),
                    ("EDK_LIB_INFO", "lib_info", int(m32.group(4)), int(m64.group(4))),
                ):
                    self.check_eq(
                        f"edk_host.ez EDK_校验ABI布局 32-bit {label}",
                        got32, compute_struct_layout(cpp.structs[sname], cpp.structs, 4).size,
                    )
                    self.check_eq(
                        f"edk_host.ez EDK_校验ABI布局 64-bit {label}",
                        got64, compute_struct_layout(cpp.structs[sname], cpp.structs, 8).size,
                    )
                    sec6 += 2

        demo_consts_path = self.repo_root / "edk/easy/examples/demo_easy_lib/src/demo_abi.const.ez"
        if demo_consts_path.is_file():
            for k, v in parse_easy_consts(demo_consts_path).items():
                self.check_eq(f"demo_easy_lib {k} == edk_abi_consts", v, easy_consts.get(k))
                sec6 += 1

        demo_types_path = self.repo_root / "edk/easy/examples/demo_easy_lib/src/demo_abi.type.ez"
        if demo_types_path.is_file():
            demo_types = parse_easy_types(demo_types_path)
            for sname, dspec in demo_types.items():
                espec = easy_types.get(sname)
                if espec is None:
                    self.fail(f"[MISSING] demo_easy_lib struct {sname} not in edk_abi_types.type.ez")
                else:
                    sec6 += self.check_struct_layout_pair(
                        f"demo_easy_lib {sname} <-> edk_abi_types {sname}",
                        espec, easy_types, dspec, demo_types,
                    )

        miniert_loader_path = self.repo_root / "mobile_rt/miniert/src/edk_loader.rs"
        if not miniert_loader_path.is_file():
            miniert_loader_path = self.repo_root / "mobile_rt/miniert/src/edk_loader/mod.rs"
        miniert_loader = parse_rust_abi(miniert_loader_path) if miniert_loader_path.is_file() else None

        for sat_label, sat_rel in (
            ("edk-sample-fne", "mobile_rt/edk_bridge/crates/edk-sample-fne/src/edk_abi.rs"),
            ("edk-native-plugin-starter", "mobile_rt/sdk/templates/edk-native-plugin-starter/src/lib.rs"),
        ):
            sat_path = self.repo_root / sat_rel
            if not sat_path.is_file():
                continue
            sat = parse_rust_abi(sat_path)
            for k, v in sat.constants.items():
                if k in miniert_required:
                    self.check_eq(f"{sat_label} {k} == MiniERT/EDK", v, miniert_required[k])
                    sec6 += 1
            for sname in ("UnitRef", "StatementCallData", "MDataInf"):
                if sname in sat.structs:
                    sec6 += self.check_struct_layout_pair(
                        f"{sat_label} {sname} <-> MiniERT {sname}",
                        miniert.structs[sname], miniert.structs, sat.structs[sname], sat.structs,
                    )
            if miniert_loader is not None:
                for dname in ("EdkCmdDescriptor", "EdkLibDescriptor"):
                    if dname in miniert_loader.structs and dname in sat.structs:
                        sec6 += self.check_struct_layout_pair(
                            f"{sat_label} {dname} <-> MiniERT edk_loader {dname}",
                            miniert_loader.structs[dname], miniert_loader.structs,
                            sat.structs[dname], sat.structs,
                        )

        if sec6 > 0:
            self.section_counts.append(("Satellite mirrors (edk_host / demo_easy_lib / sample-fne / starter)", sec6))

        return 0 if not self.errors else 1
