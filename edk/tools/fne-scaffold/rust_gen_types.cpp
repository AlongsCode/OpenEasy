#include "rust_gen_internal.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fne_scaffold::rust_detail {
namespace {

namespace fs = std::filesystem;

bool HasElementNumericDefault(abi::data_type_t type) {
    switch (type) {
    case abi::sdt_byte:
    case abi::sdt_short:
    case abi::sdt_int:
    case abi::sdt_int64:
    case abi::sdt_uint16:
    case abi::sdt_uint32:
    case abi::sdt_uint64:
    case abi::sdt_int_ptr:
    case abi::sdt_ptr:
    case abi::sdt_float:
    case abi::sdt_double:
    case abi::sdt_bool:
        return true;
    default:
        return false;
    }
}

bool IsModernEventTable(const abi::lib_data_type_info& type) {
    static_assert(offsetof(abi::event_info, m_dwState) == offsetof(abi::event_info2, m_dwState));
    abi::EventState state{};
    const auto* bytes = reinterpret_cast<const char*>(type.m_pEventBegin);
    std::memcpy(&state, bytes + offsetof(abi::event_info, m_dwState), sizeof(state));
    return abi::HasFlag(state, abi::EventState::Version2);
}

bool MatchesHostPublicProps(const abi::lib_data_type_info& type, abi::lang language) {
    if (type.m_nPropertyCount < 8 || !type.m_pPropertyBegin) return false;
    struct HostSlot {
        std::string_view name;
        std::string_view eg;
        abi::PropertyKind kind;
    };
    static constexpr HostSlot kExpected[8] = {
        {"左边", "left", abi::PropertyKind::Int},
        {"顶边", "top", abi::PropertyKind::Int},
        {"宽度", "width", abi::PropertyKind::Int},
        {"高度", "height", abi::PropertyKind::Int},
        {"标记", "tag", abi::PropertyKind::Text},
        {"可视", "visible", abi::PropertyKind::Bool},
        {"禁止", "disable", abi::PropertyKind::Bool},
        {"鼠标指针", "MousePointer", abi::PropertyKind::Cursor},
    };
    for (int i = 0; i < 8; ++i) {
        const auto& row = type.m_pPropertyBegin[i];
        if (DecodedStr(row.m_szName, language) != kExpected[i].name) return false;
        if (DecodedStr(row.m_szEgName, language) != kExpected[i].eg) return false;
        if (!DecodedStr(row.m_szExplain, language).empty()) return false;
        if (row.m_shtType != kExpected[i].kind) return false;
        if (row.m_wState != abi::PropertyState::FixedSlotMask) return false;
        if (row.m_szzPickStr != nullptr) return false;
    }
    return true;
}

std::string PropertyPickLiteral(const abi::unit_property& item, abi::lang language) {
    const char* const start = item.m_szzPickStr;
    if (!start) return {};

    const char* end = start;
    if (item.m_shtType == abi::PropertyKind::FileName) {
        for (int field = 0; field < 4; ++field)
            end += std::strlen(end) + 1;
        --end;
    } else {
        while (*end) {
            end += std::strlen(end) + 1;
            if (end - start > kMaxTableSize)
                throw std::runtime_error("支持库属性选项列表过长");
        }
    }
    return RustStringLiteral(
        DecodeText(std::string_view(start, static_cast<std::size_t>(end - start)), language));
}

void WriteOnePropertyMacro(std::ostream& out, const abi::unit_property& row, abi::lang language) {
    out << "    edk::edk_unit_prop!(" << RustLit(row.m_szName, language)
        << ", " << RustLit(row.m_szEgName, language)
        << ", " << RustPropertyKind(row.m_shtType)
        << ", " << RustPropertyFlags(row.m_wState)
        << ", " << RustLit(row.m_szExplain, language);
    if (row.m_szzPickStr != nullptr) {
        out << ", " << PropertyPickLiteral(row, language);
    }
    out << "),\n";
}

void WriteEvent2Entry(std::ostream& out,
                      const char* name,
                      const char* explain,
                      abi::EventState state,
                      abi::data_type_t ret_dt,
                      const std::vector<std::string>& arg_macros,
                      const abi::lib_info& library) {
    const auto lang = library.m_nLanguage;
    const auto default_state = static_cast<abi::EventState>(
        abi::Raw(abi::EventState::OsWindows) | abi::Raw(abi::EventState::Version2));

    if (arg_macros.empty()) {
        if (state == default_state && ret_dt == abi::sdt_null) {
            out << "    edk::edk_event2!(" << RustLit(name, lang) << ", "
                << RustLit(explain, lang) << "),\n";
        } else if (ret_dt == abi::sdt_null) {
            out << "    edk::edk_event2!(" << RustLit(name, lang) << ", "
                << RustLit(explain, lang) << ", " << RustEventFlags(state) << "),\n";
        } else {
            out << "    edk::edk_event2!(" << RustLit(name, lang) << ", "
                << RustLit(explain, lang) << ", " << RustEventFlags(state)
                << ", " << RustDataType(ret_dt, library) << "),\n";
        }
        return;
    }

    out << "    edk::edk_event2!(" << RustLit(name, lang) << ", "
        << RustLit(explain, lang) << ", " << RustEventFlags(state) << ", [\n";
    for (const auto& a : arg_macros) {
        out << "        " << a << ",\n";
    }
    out << "    ], " << RustDataType(ret_dt, library) << "),\n";
}

std::string FormatEventArgMacro(const char* name,
                                const char* explain,
                                abi::EventArgState state,
                                abi::data_type_t dt,
                                const abi::lib_info& library) {
    const auto lang = library.m_nLanguage;
    const auto explain_str = DecodedStr(explain, lang);
    if (explain_str.empty() && state == abi::EventArgState::None) {
        return std::format("edk::edk_event_arg2!({}, {})",
                           RustLit(name, lang), RustDataType(dt, library));
    }
    if (explain_str.empty()) {
        return std::format("edk::edk_event_arg2!({}, {}, {})",
                           RustLit(name, lang), RustDataType(dt, library), RustEventArgFlags(state));
    }
    return std::format("edk::edk_event_arg2!({}, {}, {}, {})",
                       RustLit(name, lang), RustStringLiteral(explain_str),
                       RustEventArgFlags(state), RustDataType(dt, library));
}

GeneratedType WriteOneTypeRs(const fs::path& types_dir,
                             const abi::lib_info& library,
                             std::int32_t type_index,
                             std::string_view rust_stem,
                             std::unordered_set<std::string>& used_mods,
                             std::unordered_set<std::string>& used_export_symbols) {
    const auto& type = library.m_pDataType[type_index];
    const auto language = library.m_nLanguage;
    CheckTable("properties", type.m_nPropertyCount, type.m_pPropertyBegin);
    CheckTable("events", type.m_nEventCount, type.m_pEventBegin);
    CheckTable("elements", type.m_nElementCount, type.m_pElementBegin);

    const std::string_view raw_eg =
        type.m_szEgName ? std::string_view(type.m_szEgName) : std::string_view{};
    const std::string mod_name = MakeUniqueModName(raw_eg, "type_", type_index, used_mods);

    auto out = OpenOutput(types_dir / fs::path(mod_name + ".rs"));
    out << "//! 数据类型 " << type_index << "「" << DisplayText(type.m_szName, language) << "」";
    if (!raw_eg.empty()) out << " (" << DisplayText(type.m_szEgName, language) << ")";
    out << "\n\nuse edk::abi::*;\n\n";

    if (type.m_nCmdCount > 0) {
        out << "static CMDS_INDEX: [i32; " << type.m_nCmdCount << "] = [";
        for (int i = 0; i < type.m_nCmdCount; ++i) {
            if (i > 0) out << ", ";
            out << type.m_pnCmdsIndex[i];
        }
        out << "];\n\n";
    }

    if (type.m_nPropertyCount > 0) {
        if (MatchesHostPublicProps(type, language)) {
            if (type.m_nPropertyCount == 8) {
                out << "static PROPERTIES: [UnitProperty; 8] = edk::edk_host_public_props![];\n\n";
            } else {
                out << "static PROPERTIES: [UnitProperty; " << type.m_nPropertyCount
                    << "] = edk::edk_host_public_props![\n";
                for (int i = 8; i < type.m_nPropertyCount; ++i) {
                    WriteOnePropertyMacro(out, type.m_pPropertyBegin[i], language);
                }
                out << "];\n\n";
            }
        } else {
            out << "static PROPERTIES: [UnitProperty; " << type.m_nPropertyCount << "] = [\n";
            for (int i = 0; i < type.m_nPropertyCount; ++i) {
                WriteOnePropertyMacro(out, type.m_pPropertyBegin[i], language);
            }
            out << "];\n\n";
        }
    }

    if (type.m_nEventCount > 0) {
        const bool modern = IsModernEventTable(type);
        out << "static EVENTS: [EventInfo2; " << type.m_nEventCount << "] = [\n";
        if (modern) {
            for (int i = 0; i < type.m_nEventCount; ++i) {
                const auto& ev = type.m_pEventBegin[i];
                CheckTable("event arguments", ev.m_nArgCount, ev.m_pEventArgInfo);
                std::vector<std::string> args;
                args.reserve(static_cast<std::size_t>(ev.m_nArgCount));
                for (int a = 0; a < ev.m_nArgCount; ++a) {
                    const auto& arg = ev.m_pEventArgInfo[a];
                    args.push_back(FormatEventArgMacro(arg.m_szName, arg.m_szExplain, arg.m_dwState,
                                                       arg.m_dtDataType, library));
                }
                WriteEvent2Entry(out, ev.m_szName, ev.m_szExplain, ev.m_dwState, ev.m_dtRetDataType,
                                 args, library);
            }
        } else {
            const auto* rows = reinterpret_cast<const abi::event_info*>(type.m_pEventBegin);
            for (int i = 0; i < type.m_nEventCount; ++i) {
                const auto& ev = rows[i];
                CheckTable("legacy event arguments", ev.m_nArgCount, ev.m_pEventArgInfo);
                std::vector<std::string> args;
                args.reserve(static_cast<std::size_t>(ev.m_nArgCount));
                for (int a = 0; a < ev.m_nArgCount; ++a) {
                    const auto& arg = ev.m_pEventArgInfo[a];
                    const abi::data_type_t arg_dt = abi::HasFlag(arg.m_dwState, abi::EventArgState::Bool)
                        ? abi::sdt_bool : abi::sdt_int;
                    args.push_back(FormatEventArgMacro(arg.m_szName, arg.m_szExplain, arg.m_dwState,
                                                       arg_dt, library));
                }
                const auto upgraded_state = static_cast<abi::EventState>(
                    abi::Raw(ev.m_dwState) | abi::Raw(abi::EventState::Version2));
                const abi::data_type_t ret_dt = abi::HasFlag(ev.m_dwState, abi::EventState::ReturnBool)
                    ? abi::sdt_bool
                    : abi::HasFlag(ev.m_dwState, abi::EventState::ReturnInt)
                        ? abi::sdt_int : abi::sdt_null;
                WriteEvent2Entry(out, ev.m_szName, ev.m_szExplain, upgraded_state, ret_dt,
                                 args, library);
            }
        }
        out << "];\n\n";
    }

    std::vector<TextDefaultPatch> text_defaults;
    if (type.m_nElementCount > 0) {
        for (int i = 0; i < type.m_nElementCount; ++i) {
            const auto* spec = type.m_pElementBegin[i].m_pArySpec;
            if (!spec) continue;
            constexpr unsigned kMaxArrayDimensions = 200;
            if (*spec == 0 || *spec > kMaxArrayDimensions)
                throw std::runtime_error("无效的数据类型数组维度描述");
            const std::size_t size = 1 + static_cast<std::size_t>(*spec) * sizeof(std::int32_t);
            out << "static ELEMENT_" << i << "_ARY_SPEC: [u8; " << size << "] = [";
            for (std::size_t b = 0; b < size; ++b) {
                if (b > 0) out << ", ";
                out << static_cast<unsigned>(spec[b]);
            }
            out << "];\n\n";
        }

        const bool is_enum = abi::HasFlag(type.m_dwState, abi::DataTypeState::Enum);
        for (int i = 0; i < type.m_nElementCount; ++i) {
            const auto& row = type.m_pElementBegin[i];
            if ((is_enum || abi::HasFlag(row.m_dwState, abi::ElementState::HasDefaultValue)) &&
                !row.m_pArySpec && row.m_dtType == abi::sdt_text && row.m_nDefault != 0) {
                text_defaults.push_back({
                    i,
                    DecodeText(reinterpret_cast<const char*>(row.m_nDefault), language),
                });
            }
        }

        if (!text_defaults.empty()) {
            out << "static ELEMENTS: edk::SyncTable<[LibDataTypeElement; " << type.m_nElementCount
                << "]> = edk::SyncTable::new([\n";
        } else {
            out << "static ELEMENTS: [LibDataTypeElement; " << type.m_nElementCount << "] = [\n";
        }

        for (int i = 0; i < type.m_nElementCount; ++i) {
            const auto& row = type.m_pElementBegin[i];
            auto flags = row.m_dwState;
            std::string default_expr = "0";
            if (is_enum || abi::HasFlag(flags, abi::ElementState::HasDefaultValue)) {
                if (!row.m_pArySpec && HasElementNumericDefault(row.m_dtType)) {
                    default_expr = RustIsize(row.m_nDefault);
                } else if (!row.m_pArySpec && row.m_dtType == abi::sdt_text) {
                    default_expr = "0";
                } else if (!is_enum) {
                    flags = static_cast<abi::ElementState>(
                        abi::Raw(flags) & ~abi::Raw(abi::ElementState::HasDefaultValue));
                }
            }

            if (is_enum && !row.m_pArySpec && row.m_dtType == abi::sdt_int &&
                flags == abi::ElementState::HasDefaultValue) {
                out << "    edk::edk_enum_item!(" << RustLit(row.m_szName, language)
                    << ", " << RustLit(row.m_szEgName, language)
                    << ", " << default_expr
                    << ", " << RustLit(row.m_szExplain, language) << "),\n";
            } else if (is_enum && !row.m_pArySpec && row.m_dtType == abi::sdt_int) {
                out << "    edk::edk_enum_item!(" << RustLit(row.m_szName, language)
                    << ", " << RustLit(row.m_szEgName, language)
                    << ", " << default_expr
                    << ", " << RustLit(row.m_szExplain, language)
                    << ", " << RustElementFlags(flags) << "),\n";
            } else if (!row.m_pArySpec && flags == abi::ElementState::None && default_expr == "0") {
                out << "    edk::edk_struct_field!(" << RustLit(row.m_szName, language)
                    << ", " << RustLit(row.m_szEgName, language)
                    << ", " << RustDataType(row.m_dtType, library)
                    << ", " << RustLit(row.m_szExplain, language) << "),\n";
            } else if (!row.m_pArySpec) {
                out << "    edk::edk_struct_field!(" << RustLit(row.m_szName, language)
                    << ", " << RustLit(row.m_szEgName, language)
                    << ", " << RustDataType(row.m_dtType, library)
                    << ", " << RustLit(row.m_szExplain, language)
                    << ", " << RustElementFlags(flags)
                    << ", " << default_expr << "),\n";
            } else {
                out << "    edk::edk_struct_field!(" << RustLit(row.m_szName, language)
                    << ", " << RustLit(row.m_szEgName, language)
                    << ", " << RustDataType(row.m_dtType, library)
                    << ", " << RustLit(row.m_szExplain, language)
                    << ", " << RustElementFlags(flags)
                    << ", " << default_expr
                    << ", ELEMENT_" << i << "_ARY_SPEC.as_ptr()),\n";
            }
        }
        out << (!text_defaults.empty() ? "]);\n\n" : "];\n\n");

        if (!text_defaults.empty()) {
            out << "pub fn init_text_defaults(info: &mut LibDataTypeInfo) {\n"
                << "    unsafe {\n"
                << "        let elems = &mut *ELEMENTS.get();\n";
            for (const auto& patch : text_defaults) {
                out << "        elems[" << patch.index << "].default_value = edk::cstr!("
                    << RustStringLiteral(patch.utf8_text) << ") as isize;\n";
            }
            out << "        info.element_begin = elems.as_ptr();\n"
                << "    }\n}\n\n";
        }
    }

    const bool has_component = HasComponentInterface(type);
    std::string component_export_symbol;
    if (has_component) {
        const std::string fallback_eg = "Type" + std::to_string(type_index);
        std::string eg_ident = MakeRustIdent(raw_eg, fallback_eg);
        std::string export_sym = std::string(rust_stem) + "_GetInterface_" + eg_ident;
        for (int suffix = 0; !used_export_symbols.insert(export_sym).second; ++suffix) {
            eg_ident = fallback_eg + (suffix ? "_" + std::to_string(suffix) : "");
            export_sym = std::string(rust_stem) + "_GetInterface_" + eg_ident;
        }
        component_export_symbol = std::move(export_sym);

        out << "// 组件接口骨架：实现时替换为 edk::edk_unit_interface! + wrap_hwnd_or_fallback_with_id / attach_child_reflection。\n"
            << "edk::edk_unit_stubs!(" << rust_stem << ", " << eg_ident << ");\n\n";
    }

    const std::string elem_ptr = (type.m_nElementCount == 0 || !text_defaults.empty())
        ? "core::ptr::null()"
        : "ELEMENTS.as_ptr()";

    out << "pub const TYPE_INFO: LibDataTypeInfo = LibDataTypeInfo {\n"
        << "    name: " << RustCStr(type.m_szName, language) << ",\n"
        << "    eg_name: " << RustCStr(type.m_szEgName, language) << ",\n"
        << "    explain: " << RustCStr(type.m_szExplain, language) << ",\n"
        << "    cmd_count: " << type.m_nCmdCount << ",\n"
        << "    cmds_index: " << (type.m_nCmdCount > 0 ? "CMDS_INDEX.as_ptr()" : "core::ptr::null()") << ",\n"
        << "    state: " << RustDataTypeFlags(type.m_dwState) << ",\n"
        << "    unit_bmp_id: " << type.m_dwUnitBmpID << ",\n"
        << "    event_count: " << type.m_nEventCount << ",\n"
        << "    event_begin: " << (type.m_nEventCount > 0 ? "EVENTS.as_ptr()" : "core::ptr::null()") << ",\n"
        << "    property_count: " << type.m_nPropertyCount << ",\n"
        << "    property_begin: " << (type.m_nPropertyCount > 0 ? "PROPERTIES.as_ptr()" : "core::ptr::null()") << ",\n"
        << "    get_interface: " << (has_component ? "Some(get_interface)" : "None") << ",\n"
        << "    element_count: " << type.m_nElementCount << ",\n"
        << "    element_begin: " << elem_ptr << ",\n"
        << "};\n";
    out.close();

    return {mod_name, !text_defaults.empty(), std::move(component_export_symbol)};
}

} // namespace

void WriteConstantsRs(const fs::path& root, const abi::lib_info& library) {
    auto out = OpenOutput(root / L"src" / L"constants.rs");
    out << "//! 支持库常量表（按原库 0..N-1 顺序保留全部元数据）。\n\n";
    if (library.m_nLibConstCount == 0) {
        out << "pub const CONST_COUNT: usize = 0;\n";
        out.close();
        return;
    }

    out << "use edk::abi::LibConstInfo;\n\n"
        << "#[allow(dead_code)]\n"
        << "pub static CONSTANTS: [LibConstInfo; " << library.m_nLibConstCount << "] = [\n";
    for (std::int32_t i = 0; i < library.m_nLibConstCount; ++i) {
        const auto& c = library.m_pLibConst[i];
        const auto lang = library.m_nLanguage;
        const auto name = RustLit(c.m_szName, lang);
        const auto eg = RustLit(c.m_szEgName, lang);
        const auto explain = RustLit(c.m_szExplain, lang);
        const auto layout_suffix = c.m_shtLayout == 1 ? std::string{} : std::format(", {}", c.m_shtLayout);

        if (c.m_shtType == abi::ConstType::Num) {
            out << "    edk::edk_const_num!(" << name << ", " << eg << ", "
                << RustDouble(c.m_dbValue) << ", " << explain << layout_suffix << "),\n";
        } else if (c.m_shtType == abi::ConstType::Bool &&
                   (c.m_dbValue == 1.0 || (c.m_dbValue == 0.0 && !std::signbit(c.m_dbValue)))) {
            out << "    edk::edk_const_bool!(" << name << ", " << eg << ", "
                << (c.m_dbValue == 1.0 ? "true" : "false") << ", " << explain << layout_suffix << "),\n";
        } else if (c.m_shtType == abi::ConstType::Text && c.m_szText != nullptr) {
            out << "    edk::edk_const_text!(" << name << ", " << eg << ", "
                << RustLit(c.m_szText, lang) << ", " << explain << layout_suffix << "),\n";
        } else if (abi::Raw(c.m_shtType) == 0 && c.m_dbValue == 0.0 && !std::signbit(c.m_dbValue)) {
            out << "    edk::edk_const_null!(" << name << ", " << eg << ", "
                << explain << layout_suffix << "),\n";
        } else {
            const auto* text = c.m_shtType == abi::ConstType::Text ? c.m_szText : nullptr;
            const bool numeric = c.m_shtType == abi::ConstType::Num || c.m_shtType == abi::ConstType::Bool;
            out << "    LibConstInfo { name: " << RustCStr(c.m_szName, lang)
                << ", eg_name: " << RustCStr(c.m_szEgName, lang)
                << ", explain: " << RustCStr(c.m_szExplain, lang)
                << ", layout: " << c.m_shtLayout
                << ", const_type: " << RustConstType(c.m_shtType, "edk::abi::")
                << ", text: " << RustCStr(text, lang)
                << ", value: " << RustDouble(numeric ? c.m_dbValue : 0.0) << " },\n";
        }
    }
    out << "];\n";
    out.close();
}

TypesSummary WriteTypesDir(const fs::path& root,
                           const abi::lib_info& library,
                           std::string_view rust_stem,
                           std::unordered_set<std::string>& used_export_symbols) {
    const auto types_dir = root / L"src" / L"types";
    fs::create_directories(types_dir);

    TypesSummary summary;
    summary.items.reserve(static_cast<std::size_t>(library.m_nDataTypeCount));
    std::unordered_set<std::string> used_mods;
    for (std::int32_t i = 0; i < library.m_nDataTypeCount; ++i) {
        auto item = WriteOneTypeRs(types_dir, library, i, rust_stem, used_mods, used_export_symbols);
        if (item.has_text_defaults) summary.any_text_defaults = true;
        if (!item.component_export_symbol.empty()) {
            summary.component_export_symbols.push_back(item.component_export_symbol);
        }
        summary.items.push_back(std::move(item));
    }

    auto mod_out = OpenOutput(types_dir / L"mod.rs");
    mod_out << "//! 支持库自定义数据类型表（按原库 0..N-1 顺序注册）。\n\n";
    for (const auto& item : summary.items) {
        mod_out << "pub mod " << item.mod_name << ";\n";
    }
    if (!summary.items.empty()) mod_out << "\n";
    if (summary.items.empty()) {
        mod_out << "pub const TYPE_COUNT: usize = 0;\n";
    } else if (summary.any_text_defaults) {
        mod_out << "#[allow(dead_code)]\n"
                << "pub static TYPES: edk::SyncTable<[edk::abi::LibDataTypeInfo; "
                << summary.items.size() << "]> = edk::SyncTable::new([\n";
        for (const auto& item : summary.items) {
            mod_out << "    " << item.mod_name << "::TYPE_INFO,\n";
        }
        mod_out << "]);\n\n"
                << "pub fn init_text_defaults() {\n"
                << "    unsafe {\n"
                << "        let table = &mut *TYPES.get();\n";
        for (std::size_t i = 0; i < summary.items.size(); ++i) {
            if (summary.items[i].has_text_defaults) {
                mod_out << "        " << summary.items[i].mod_name
                        << "::init_text_defaults(&mut table[" << i << "]);\n";
            }
        }
        mod_out << "    }\n}\n";
    } else {
        mod_out << "#[allow(dead_code)]\n"
                << "pub static TYPES: [edk::abi::LibDataTypeInfo; " << summary.items.size() << "] = [\n";
        for (const auto& item : summary.items) {
            mod_out << "    " << item.mod_name << "::TYPE_INFO,\n";
        }
        mod_out << "];\n";
    }
    mod_out.close();
    return summary;
}

} // namespace fne_scaffold::rust_detail
