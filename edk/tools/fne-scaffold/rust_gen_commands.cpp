#include "rust_gen_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <ostream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fne_scaffold::rust_detail {
namespace {

namespace fs = std::filesystem;

bool IsNumericDefault(abi::data_type_t type, const abi::lib_info& library) {
    constexpr abi::data_type_t numericGroupMask = 0xffff00ffu;
    if (type == abi::sdt_bool || (type & numericGroupMask) == (abi::sdt_int & numericGroupMask))
        return true;
    return type > 0 && type <= static_cast<abi::data_type_t>(library.m_nDataTypeCount) &&
           abi::HasFlag(library.m_pDataType[type - 1].m_dwState, abi::DataTypeState::Enum);
}

std::string RustScalarType(abi::data_type_t type, bool owned) {
    switch (static_cast<abi::SystemDataType>(type)) {
    case abi::SystemDataType::Byte: return "u8";
    case abi::SystemDataType::Short: return "i16";
    case abi::SystemDataType::UInt16: return "u16";
    case abi::SystemDataType::Int: return "i32";
    case abi::SystemDataType::UInt32: return "u32";
    case abi::SystemDataType::Int64: return "i64";
    case abi::SystemDataType::UInt64: return "u64";
    case abi::SystemDataType::Float: return "f32";
    case abi::SystemDataType::Double: return "f64";
    case abi::SystemDataType::Bool: return "bool";
    case abi::SystemDataType::DateTime: return "edk::DateTime";
    case abi::SystemDataType::PlatformInt: return "edk::IntPtr";
    case abi::SystemDataType::PlatformUInt: return "edk::UIntPtr";
    case abi::SystemDataType::Text: return owned ? "String" : "&str";
    case abi::SystemDataType::Bin: return owned ? "edk::Bytes" : "&[u8]";
    default: return {};
    }
}

struct TypedCmdSignature {
    bool eligible = false;
    bool has_unit_receiver = false;
    std::string ret_ty; // "" means unit ()
    std::vector<std::string> param_tys;
};

// 强类型 #[edk::edk_cmd] 签名识别（确保生成的 ABI 元数据与原库一致）
TypedCmdSignature AnalyzeTypedCommand(const abi::cmd_info& cmd,
                                      int owner_type,
                                      const abi::lib_info& library) {
    TypedCmdSignature sig;
    constexpr auto kLifecycle =
        abi::CommandState::ObjectConstruct | abi::CommandState::ObjectCopy | abi::CommandState::ObjectFree;
    if (cmd.is_error() || abi::HasFlag(cmd.m_wState, kLifecycle)) return sig;

    if (cmd.m_shtCategory < 0) {
        if (cmd.m_shtCategory != -1 || owner_type < 0 ||
            owner_type >= library.m_nDataTypeCount ||
            !HasComponentInterface(library.m_pDataType[owner_type])) {
            return sig;
        }
        sig.has_unit_receiver = true;
    }

    if (cmd.m_dtRetValType == abi::sdt_null) {
        if (cmd.returns_array()) return sig;
        sig.ret_ty.clear();
    } else {
        auto scalar = RustScalarType(cmd.m_dtRetValType, true);
        if (scalar.empty()) return sig;
        sig.ret_ty = cmd.returns_array() ? ("Vec<" + scalar + ">") : std::move(scalar);
    }

    const bool variadic = cmd.accepts_extra_arguments();
    if (variadic && cmd.m_nArgCount == 0) return sig;

    constexpr auto kIndirect = abi::ArgState::ReceiveVar | abi::ArgState::ReceiveArrayData |
        abi::ArgState::ReceiveVarArray | abi::ArgState::ReceiveVarOrArray |
        abi::ArgState::ReceiveVarOrOther;
    constexpr auto kHandledArgFlags =
        abi::ArgState::ReceiveVar | abi::ArgState::ReceiveArrayData | abi::ArgState::DefaultValueEmpty;

    sig.param_tys.reserve(static_cast<std::size_t>(cmd.m_nArgCount));
    for (std::int32_t i = 0; i < cmd.m_nArgCount; ++i) {
        const auto& arg = cmd.m_pBeginArgInfo[i];
        if (abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue) || arg.m_nDefault != 0)
            return sig;
        if (arg.m_dtType == abi::sdt_all || abi::HasFlag(arg.m_dwState, abi::ArgState::ReceiveAllType))
            return sig;
        if ((abi::Raw(arg.m_dwState) & ~abi::Raw(kHandledArgFlags)) != 0)
            return sig;

        const auto mode = arg.m_dwState & kIndirect;
        if (mode != abi::ArgState::None && mode != abi::ArgState::ReceiveVar &&
            mode != abi::ArgState::ReceiveArrayData) {
            return sig;
        }

        const bool is_last_variadic = variadic && (i + 1 == cmd.m_nArgCount);
        const bool need_owned = (mode == abi::ArgState::ReceiveVar) ||
                                (mode == abi::ArgState::ReceiveArrayData) ||
                                is_last_variadic;
        std::string ty = RustScalarType(arg.m_dtType, need_owned);
        if (ty.empty()) return sig;

        if (mode == abi::ArgState::ReceiveVar) ty = "edk::ByRef<'_, " + ty + ">";
        else if (mode == abi::ArgState::ReceiveArrayData) ty = "edk::ArrayRef<'_, " + ty + ">";

        if (abi::HasFlag(arg.m_dwState, abi::ArgState::DefaultValueEmpty))
            ty = "Option<" + ty + ">";
        if (is_last_variadic)
            ty = "edk::Variadic<'_, " + ty + ">";

        sig.param_tys.push_back(std::move(ty));
    }

    sig.eligible = true;
    return sig;
}

void WriteTypedCommandRs(std::ostream& out,
                         const abi::cmd_info& cmd,
                         const CommandSymbol& symbol,
                         int owner_type,
                         const TypedCmdSignature& sig,
                         abi::lang language) {
    out << "#[edk::edk_cmd(\n"
        << "    name = " << RustLit(cmd.m_szName, language) << ",\n"
        << "    eg = " << RustLit(cmd.m_szEgName, language) << ",\n";

    if (sig.has_unit_receiver) {
        out << "    owner_type = " << owner_type << ",\n";
    } else if (cmd.m_shtCategory != 1) {
        out << "    category = " << cmd.m_shtCategory << ",\n";
    }

    const auto explain_str = DecodedStr(cmd.m_szExplain, language);
    if (!explain_str.empty()) {
        out << "    explain = " << RustStringLiteral(explain_str) << ",\n";
    }

    std::uint16_t raw_state = abi::Raw(cmd.m_wState);
    if (cmd.returns_array()) raw_state &= ~abi::Raw(abi::CommandState::ReturnArray);
    if (cmd.accepts_extra_arguments()) raw_state &= ~abi::Raw(abi::CommandState::AllowAppendNewArg);

    const std::uint16_t os_bits = raw_state & 0xE000u;
    if (os_bits == 0) {
        out << "    os = edk::abi::OsFlag::NONE,\n";
        if (raw_state != 0) {
            out << "    state = "
                << RustCommandFlags(static_cast<abi::CommandState>(raw_state), "edk::abi::") << ",\n";
        }
    } else if (raw_state != 0x8000u) {
        out << "    state = "
            << RustCommandFlags(static_cast<abi::CommandState>(raw_state), "edk::abi::") << ",\n";
    }

    if (cmd.m_shtUserLevel != abi::level::simple) {
        out << "    level = " << RustCommandLevelAttr(cmd.m_shtUserLevel) << ",\n";
    }
    if (cmd.m_wReserved != 0) {
        out << "    reserved = " << cmd.m_wReserved << ",\n";
    }
    if (cmd.m_shtBitmapIndex != 0 || cmd.m_shtBitmapCount != 0) {
        out << "    bitmap = (" << cmd.m_shtBitmapIndex << ", " << cmd.m_shtBitmapCount << "),\n";
    }

    out << "    symbol = " << RustStringLiteral(symbol.function) << ",\n"
        << "    const_name = CMD\n"
        << ")]\n"
        << "pub fn implement(";

    std::unordered_set<std::string> used_params;
    const bool multiline = sig.param_tys.size() + (sig.has_unit_receiver ? 1u : 0u) > 0;
    if (multiline) out << "\n";
    if (sig.has_unit_receiver) {
        used_params.insert("unit");
        out << "    unit: edk::UnitRef,\n";
    }
    for (std::size_t i = 0; i < sig.param_tys.size(); ++i) {
        const auto& arg = cmd.m_pBeginArgInfo[i];
        const auto ident = MakeRustParamIdent(arg.m_szName, language, static_cast<int>(i), used_params);
        const auto arg_explain = DecodedStr(arg.m_szExplain, language);
        out << "    #[arg(name = " << RustLit(arg.m_szName, language);
        if (!arg_explain.empty()) out << ", explain = " << RustStringLiteral(arg_explain);
        if (arg.m_shtBitmapIndex != 0 || arg.m_shtBitmapCount != 0) {
            out << ", bitmap = (" << arg.m_shtBitmapIndex << ", " << arg.m_shtBitmapCount << ")";
        }
        out << ")] " << ident << ": " << sig.param_tys[i] << ",\n";
    }
    out << ")";
    if (!sig.ret_ty.empty()) out << " -> " << sig.ret_ty;
    out << " {\n"
        << "    edk::host::report_error(\"FNE scaffold: command not implemented\");\n";
    if (!sig.ret_ty.empty()) {
        out << "    Default::default()\n";
    }
    out << "}\n";
}

bool WriteRawCommandRs(std::ostream& out,
                       const abi::cmd_info& cmd,
                       const abi::lib_info& library,
                       const CommandSymbol& symbol,
                       int owner_type) {
    const auto language = library.m_nLanguage;
    std::vector<TextDefaultPatch> text_defaults;
    if (cmd.m_nArgCount > 0) {
        for (std::int32_t i = 0; i < cmd.m_nArgCount; ++i) {
            const auto& arg = cmd.m_pBeginArgInfo[i];
            if (abi::HasFlag(arg.m_dwState, abi::ArgState::HasDefaultValue) &&
                arg.m_dtType == abi::sdt_text && arg.m_nDefault != 0) {
                text_defaults.push_back({
                    i,
                    DecodeText(reinterpret_cast<const char*>(arg.m_nDefault), language),
                });
            }
        }
    }

    out << "use edk::abi::*;\n\n"
        << "edk::edk_raw_cmd! {\n"
        << "    name: " << RustLit(cmd.m_szName, language) << ",\n";

    const auto eg_str = DecodedStr(cmd.m_szEgName, language);
    if (!eg_str.empty()) out << "    eg: " << RustStringLiteral(eg_str) << ",\n";

    const auto explain_str = DecodedStr(cmd.m_szExplain, language);
    if (!explain_str.empty()) out << "    explain: " << RustStringLiteral(explain_str) << ",\n";

    const bool has_owner = (cmd.m_shtCategory == -1 && owner_type >= 0);
    if (has_owner) {
        out << "    owner_type: " << owner_type << ",\n";
    } else if (cmd.m_shtCategory != 1) {
        out << "    category: " << cmd.m_shtCategory << ",\n";
    }

    if (abi::Raw(cmd.m_wState) != 0x8000u) {
        out << "    state: " << RustCommandFlags(cmd.m_wState) << ",\n";
    }
    if (cmd.m_dtRetValType != abi::sdt_null) {
        out << "    ret: " << RustDataType(cmd.m_dtRetValType, library) << ",\n";
    }
    if (cmd.m_wReserved != 0) {
        out << "    reserved: " << cmd.m_wReserved << ",\n";
    }
    if (cmd.m_shtUserLevel != abi::level::simple) {
        out << "    level: " << RustCommandLevel(cmd.m_shtUserLevel) << ",\n";
    }
    if (cmd.m_shtBitmapIndex != 0 || cmd.m_shtBitmapCount != 0) {
        out << "    bitmap: (" << cmd.m_shtBitmapIndex << ", " << cmd.m_shtBitmapCount << "),\n";
    }
    out << "    symbol: " << RustStringLiteral(symbol.function) << ",\n";

    if (cmd.m_nArgCount > 0) {
        out << "    args: [\n";
        for (std::int32_t i = 0; i < cmd.m_nArgCount; ++i) {
            const auto& arg = cmd.m_pBeginArgInfo[i];
            auto flags = arg.m_dwState;
            std::string default_expr = "0";
            if (abi::HasFlag(flags, abi::ArgState::HasDefaultValue) && arg.m_nDefault != 0) {
                if (arg.m_dtType == abi::sdt_text) {
                    default_expr = "0";
                } else if (IsNumericDefault(arg.m_dtType, library)) {
                    default_expr = RustIsize(arg.m_nDefault);
                } else {
                    flags = static_cast<abi::ArgState>(
                        abi::Raw(flags) & ~abi::Raw(abi::ArgState::HasDefaultValue));
                }
            }

            const auto arg_name = RustLit(arg.m_szName, language);
            const auto arg_dt = RustDataType(arg.m_dtType, library);
            const auto arg_explain = DecodedStr(arg.m_szExplain, language);
            const bool has_bmp = arg.m_shtBitmapIndex != 0 || arg.m_shtBitmapCount != 0;

            out << "        edk::edk_arg!(" << arg_name << ", " << arg_dt;
            if (has_bmp) {
                out << ", " << RustArgFlags(flags) << ", " << RustStringLiteral(arg_explain)
                    << ", " << default_expr << ", (" << arg.m_shtBitmapIndex << ", " << arg.m_shtBitmapCount << ")";
            } else if (default_expr != "0") {
                out << ", " << RustArgFlags(flags) << ", " << RustStringLiteral(arg_explain)
                    << ", " << default_expr;
            } else if (!arg_explain.empty()) {
                out << ", " << RustArgFlags(flags) << ", " << RustStringLiteral(arg_explain);
            } else if (flags != abi::ArgState::None) {
                out << ", " << RustArgFlags(flags);
            }
            out << "),\n";
        }
        out << "    ],\n";
    }

    if (!text_defaults.empty()) {
        out << "    text_defaults: [";
        for (std::size_t i = 0; i < text_defaults.size(); ++i) {
            if (i > 0) out << ", ";
            out << "(" << text_defaults[i].index << ", " << RustStringLiteral(text_defaults[i].utf8_text) << ")";
        }
        out << "],\n";
    }

    out << "    fn: implement,\n"
        << "}\n\n"
        << "fn implement(ret: *mut MDataInf, _args: &[MDataInf]) {\n"
        << "    if !ret.is_null() {\n"
        << "        unsafe { *ret = MDataInf::zeroed(); }\n"
        << "    }\n"
        << "    edk::host::report_error(\"FNE scaffold: command not implemented\");\n"
        << "}\n";

    return !text_defaults.empty();
}

GeneratedCommand WriteOneCommandRs(const fs::path& cmds_dir,
                                   std::int32_t index,
                                   const abi::lib_info& library,
                                   const CommandSymbol& symbol,
                                   int owner_type,
                                   const std::vector<GeneratedType>& types,
                                   std::string_view library_prefix,
                                   std::string_view notify_prefix,
                                   std::unordered_set<std::string>& used_mods) {
    const auto& cmd = library.m_pBeginCmdInfo[index];
    const auto language = library.m_nLanguage;

    std::string base_name = symbol.english_fallback;
    if (base_name.empty()) {
        base_name = symbol.function;
        if (!RemovePrefix(base_name, notify_prefix)) RemovePrefix(base_name, library_prefix);
    }
    if (cmd.m_shtCategory == -1 && owner_type >= 0 &&
        static_cast<std::size_t>(owner_type) < types.size()) {
        const auto& owner_mod = types[static_cast<std::size_t>(owner_type)].mod_name;
        RemovePrefix(base_name, owner_mod + '_');
        base_name = "class_" + owner_mod + '_' + base_name;
    }
    const std::string mod_name = MakeUniqueModName(base_name, "cmd_", index, used_mods);

    auto out = OpenOutput(cmds_dir / fs::path(mod_name + ".rs"));
    out << "//! 命令 " << index << "「" << DisplayText(cmd.m_szName, language) << "」";
    if (cmd.m_szEgName && *cmd.m_szEgName)
        out << " (" << DisplayText(cmd.m_szEgName, language) << ")";
    out << "\n";
    if (cmd.m_shtCategory == -1 && owner_type >= 0) {
        out << "//! 所属数据类型: " << owner_type << "「"
            << DisplayText(library.m_pDataType[owner_type].m_szName, language) << "」\n";
    }
    out << "\n";

    const auto typed = AnalyzeTypedCommand(cmd, owner_type, library);
    bool has_text_defaults = false;
    if (typed.eligible) {
        WriteTypedCommandRs(out, cmd, symbol, owner_type, typed, language);
    } else {
        has_text_defaults = WriteRawCommandRs(out, cmd, library, symbol, owner_type);
    }
    out.close();

    return {mod_name, has_text_defaults, typed.eligible};
}

} // namespace

std::vector<int> ComputeCommandOwners(const abi::lib_info& library) {
    constexpr int unowned = -1;
    constexpr int shared = -2;
    std::vector<int> owners(static_cast<std::size_t>(library.m_nCmdCount), unowned);
    for (int type_idx = 0; type_idx < library.m_nDataTypeCount; ++type_idx) {
        const auto& type = library.m_pDataType[type_idx];
        for (int m = 0; m < type.m_nCmdCount; ++m) {
            const auto cmd_idx = static_cast<std::size_t>(type.m_pnCmdsIndex[m]);
            auto& owner = owners[cmd_idx];
            if (owner != type_idx) owner = (owner == unowned) ? type_idx : shared;
        }
    }
    return owners;
}

CommandsSummary WriteCommandsDir(const fs::path& root,
                                 const abi::lib_info& library,
                                 const Symbols& symbols,
                                 const std::vector<int>& owners,
                                 const std::vector<GeneratedType>& types,
                                 std::string_view stem) {
    const auto cmds_dir = root / L"src" / L"commands";
    fs::create_directories(cmds_dir);

    const std::string library_prefix = LowerAscii(std::string(stem)) + '_';
    std::string notify_prefix = LowerAscii(symbols.original_notify);
    constexpr std::string_view kNotifySuffix = "processnotifylib";
    if (notify_prefix.ends_with(kNotifySuffix))
        notify_prefix.resize(notify_prefix.size() - kNotifySuffix.size());
    else
        notify_prefix.clear();

    CommandsSummary summary;
    summary.items.reserve(static_cast<std::size_t>(library.m_nCmdCount));
    std::unordered_set<std::string> used_mods;

    auto table = OpenOutput(root / L"commands.tsv");
    table << "\xEF\xBB\xBF编号\t命令名\t原符号\t生成符号\t源文件\n";

    for (std::int32_t index = 0; index < library.m_nCmdCount; ++index) {
        const auto& cmd = library.m_pBeginCmdInfo[index];
        const auto& sym = symbols.commands[static_cast<std::size_t>(index)];
        const int owner = owners[static_cast<std::size_t>(index)];
        auto item = WriteOneCommandRs(cmds_dir, index, library, sym, owner, types,
                                      library_prefix, notify_prefix, used_mods);
        if (item.has_text_defaults) summary.any_text_defaults = true;
        table << index << '\t' << DisplayText(cmd.m_szName, library.m_nLanguage)
              << '\t' << DisplayText(sym.original.c_str(), abi::lang::utf8)
              << '\t' << sym.function << "\tsrc/commands/" << item.mod_name << ".rs\n";
        summary.items.push_back(std::move(item));
    }
    table.close();

    auto mod_out = OpenOutput(cmds_dir / L"mod.rs");
    mod_out << "//! 支持库命令表（按原库 0..N-1 顺序注册）。\n\n";
    for (const auto& item : summary.items) {
        mod_out << "pub mod " << item.mod_name << ";\n";
    }
    if (!summary.items.empty()) mod_out << "\n";
    if (summary.items.empty()) {
        mod_out << "pub const CMD_COUNT: usize = 0;\n";
    } else {
        mod_out << "pub const COMMANDS: [edk::CmdEntry; " << summary.items.size() << "] = [\n";
        for (const auto& item : summary.items) {
            mod_out << "    " << item.mod_name << "::CMD,\n";
        }
        mod_out << "];\n";
    }
    if (summary.any_text_defaults) {
        mod_out << "\npub fn init_text_defaults(table: &mut [edk::abi::CmdInfo]) {\n";
        for (std::size_t i = 0; i < summary.items.size(); ++i) {
            if (summary.items[i].has_text_defaults) {
                mod_out << "    " << summary.items[i].mod_name
                        << "::init_text_defaults(&mut table[" << i << "]);\n";
            }
        }
        mod_out << "}\n";
    }
    mod_out.close();

    return summary;
}

} // namespace fne_scaffold::rust_detail
