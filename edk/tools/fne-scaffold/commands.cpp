#include "scaffold.hpp"

#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <ostream>
#include <span>
#include <unordered_set>
#include <utility>

namespace fne_scaffold {
namespace {

using abi::ArgState;
using abi::CommandState;

constexpr auto LifecycleFlags =
    CommandState::ObjectConstruct | CommandState::ObjectCopy | CommandState::ObjectFree;

struct Lifecycle {
    CommandState flag;
    std::string_view name;
    std::string_view suffix;
    std::string_view macro;
    std::string_view thunk;
};

const Lifecycle* FindLifecycle(const abi::cmd_info& command) {
    static constexpr Lifecycle lifecycles[] = {
        {CommandState::ObjectConstruct, "构造", "_ctor", "EDK_DEFINE_CLASS_CTOR", "obj_construct_thunk"},
        {CommandState::ObjectCopy, "复制", "_copy", "EDK_DEFINE_CLASS_COPY", "obj_copy_thunk"},
        {CommandState::ObjectFree, "析构", "_dtor", "EDK_DEFINE_CLASS_DTOR", "obj_free_thunk"},
    };
    for (const auto& lifecycle : lifecycles)
        if ((command.m_wState & LifecycleFlags) == lifecycle.flag) return &lifecycle;
    return nullptr;
}

bool MatchesText(const char* text, abi::lang language, std::string_view expected) {
    return text && easyc::text::DecodeLibraryText(text, language) == expected;
}

bool MatchesCopyArgument(const abi::cmd_info& command, abi::lang language, std::int32_t typeIndex) {
    if (command.m_nArgCount != 1 || !command.m_pBeginArgInfo) return false;
    const auto& argument = command.m_pBeginArgInfo[0];
    return MatchesText(argument.m_szName, language, "源对象") &&
        MatchesText(argument.m_szExplain, language, "被复制的源对象") &&
        argument.m_dtType == abi::local_type(static_cast<std::uint16_t>(typeIndex)) &&
        argument.m_nDefault == 0 && argument.m_dwState == ArgState::None &&
        argument.m_shtBitmapIndex == 0 && argument.m_shtBitmapCount == 0;
}

bool WriteCanonicalLifecycle(std::ostream& out, std::int32_t index, const abi::cmd_info& command,
                             const CommandSymbol& symbol, const CommandOwner& owner,
                             abi::lang language, std::string_view registry_stem) {
    const auto* lifecycle = FindLifecycle(command);
    if (!lifecycle || owner.cppType.empty() || owner.typeIndex < 0 || command.m_shtCategory != -1 ||
        command.m_wState != (abi::cmd_os(abi::OsFlag::Windows) | CommandState::Hidden | lifecycle->flag) ||
        command.m_dtRetValType != abi::sdt_null || command.m_wReserved != 0 ||
        command.m_shtUserLevel != abi::level::simple || command.m_shtBitmapIndex || command.m_shtBitmapCount ||
        !MatchesText(command.m_szName, language, lifecycle->name) ||
        !MatchesText(command.m_szEgName, language, symbol.function) ||
        !MatchesText(command.m_szExplain, language, ""))
        return false;

    if (lifecycle->flag == CommandState::ObjectCopy ? !MatchesCopyArgument(command, language, owner.typeIndex)
                                            : command.m_nArgCount != 0)
        return false;

    const auto prefix = std::string(registry_stem) + '_';
    auto tag = std::string_view(symbol.function);
    if (!tag.starts_with(prefix) || !tag.ends_with(lifecycle->suffix) ||
        tag.size() <= prefix.size() + lifecycle->suffix.size())
        return false;
    tag.remove_prefix(prefix.size());
    tag.remove_suffix(lifecycle->suffix.size());
    if (!IsIdentifier(tag)) return false;

    out << '\n' << lifecycle->macro << '(' << registry_stem << ", " << index << ", " << owner.typeIndex
        << ", " << tag << ", " << owner.cppType << ")\n";
    return true;
}

std::string Scalar(abi::data_type_t type, bool own) {
    switch (type) {
    case abi::sdt_byte:      return "std::uint8_t";
    case abi::sdt_short:     return "std::int16_t";
    case abi::sdt_int:       return "std::int32_t";
    case abi::sdt_int64:     return "std::int64_t";
    case abi::sdt_uint16:    return "std::uint16_t";
    case abi::sdt_uint32:    return "std::uint32_t";
    case abi::sdt_uint64:    return "std::uint64_t";
    case abi::sdt_float:     return "float";
    case abi::sdt_double:    return "double";
    case abi::sdt_bool:      return "bool";
    case abi::sdt_date_time: return "edk::date_time";
    case abi::sdt_int_ptr:   return "edk::int_ptr_val";
    case abi::sdt_ptr:       return "edk::ptr_val";
    case abi::sdt_text:      return own ? "std::string" : "std::string_view";
    case abi::sdt_bin:       return own ? "edk::bytes" : "edk::bytes_view";
    default:                return {};
    }
}

std::string Argument(const abi::arg_info& arg, bool variadic) {
    constexpr auto kIndirect = ArgState::ReceiveVar | ArgState::ReceiveArrayData |
        ArgState::ReceiveVarArray | ArgState::ReceiveVarOrArray | ArgState::ReceiveVarOrOther;
    const auto mode = arg.m_dwState & kIndirect;
    const bool indirect = mode != ArgState::None;
    const bool any = arg.m_dtType == abi::sdt_all || abi::HasFlag(arg.m_dwState, ArgState::ReceiveAllType);
    const bool optional = abi::HasFlag(arg.m_dwState, ArgState::DefaultValueEmpty);
    if ((indirect && mode != ArgState::ReceiveVar && mode != ArgState::ReceiveArrayData) ||
        (any && indirect) || (variadic && (indirect || optional)))
        return {};

    auto type = any ? std::string("edk::any_arg") : Scalar(arg.m_dtType, mode == ArgState::ReceiveVar);
    if (type.empty()) return {};
    if (mode == ArgState::ReceiveVar) type = "edk::byref<" + type + '>';
    if (mode == ArgState::ReceiveArrayData) type = "edk::array_view<" + type + '>';
    if (optional) type = "std::optional<" + type + '>';
    if (variadic) type = "edk::variadic<" + type + '>';
    return type;
}

std::string ReturnType(const abi::cmd_info& command) {
    const bool array = command.returns_array();
    if (command.m_dtRetValType == abi::sdt_null) return array ? "" : "void";
    auto type = Scalar(command.m_dtRetValType, true);
    if (type.empty() || !array) return type;
    // With EDK's C++20 compatibility mode, std::vector<uint8_t> denotes a byte buffer.
    if (command.m_dtRetValType == abi::sdt_byte) return {};
    return "std::vector<" + type + '>';
}

struct Signature {
    std::string result;
    std::vector<std::string> arguments;
};

Signature TypedSignature(const abi::cmd_info& command, const CommandOwner& owner) {
    const bool usable = !command.is_error();
    const bool member = command.m_shtCategory == -1 && !owner.cppType.empty();
    if (!usable || abi::HasFlag(command.m_wState, LifecycleFlags) || (command.m_shtCategory < 0 && !member)) return {};

    Signature signature{ReturnType(command), {}};
    if (signature.result.empty()) return {};
    for (std::int32_t i = 0; i < command.m_nArgCount; ++i) {
        const bool variadic = i + 1 == command.m_nArgCount &&
            command.accepts_extra_arguments();
        auto argument = Argument(command.m_pBeginArgInfo[i], variadic);
        if (argument.empty()) return {};
        signature.arguments.push_back(std::move(argument));
    }
    return signature;
}

bool IsParameterIdentifier(std::string_view name) {
    if (IsIdentifier(name)) {
        // These Windows macros commonly expand even in a C++ parameter list.
        constexpr std::string_view macros[] = {"ERROR", "TRUE", "FALSE", "NULL", "CONST", "VOID", "interface", "small", "near", "far"};
        return std::ranges::find(macros, name) == std::end(macros);
    }
    const auto wide = easyc::text::Utf8ToWide(name);
    const auto han = [](wchar_t ch) {
        return (ch >= L'\u3400' && ch <= L'\u4dbf') || (ch >= L'\u4e00' && ch <= L'\u9fff');
    };
    const auto initial = [&](wchar_t ch) {
        return han(ch) || ch == L'_' || (ch >= L'A' && ch <= L'Z') || (ch >= L'a' && ch <= L'z');
    };
    return !wide.empty() && !name.starts_with("__") && initial(wide.front()) &&
        std::ranges::any_of(wide, han) && std::ranges::all_of(wide, [&](wchar_t ch) {
            return initial(ch) || (ch >= L'0' && ch <= L'9');
        });
}

std::string WriteImplementation(std::ostream& out, const abi::cmd_info& command, const Signature& signature,
                                const CommandOwner& owner, std::string_view implementation,
                                abi::lang language) {
    const bool member = command.m_shtCategory == -1 && !owner.cppType.empty();
    if (member && !command.is_error()) {
        if (const auto* lifecycle = FindLifecycle(command))
            return "edk::detail::" + std::string(lifecycle->thunk) + '<' + owner.cppType + '>';
    }
    out << "\nnamespace {\n";
    if (!signature.result.empty()) {
        const bool wrap = signature.arguments.size() + static_cast<std::size_t>(member) > 2;
        const auto* separator = wrap ? ",\n        " : ", ";
        out << "    " << signature.result << ' ' << implementation << '(';
        if (wrap) out << "\n        ";
        if (member)
            out << "[[maybe_unused]] edk::self<" << owner.cppType << "> self";
        std::unordered_set<std::string> names{std::string(implementation), "self"};
        for (std::size_t i = 0; i < signature.arguments.size(); ++i) {
            if (i || member) out << separator;
            auto name = DisplayText(command.m_pBeginArgInfo[i].m_szName, language);
            if (!IsParameterIdentifier(name)) name = std::format("arg{}", i + 1);
            if (!names.insert(name).second) {
                name += std::format("_{}", i + 1);
                while (!names.insert(name).second) name += '_';
            }
            out << "[[maybe_unused]] " << signature.arguments[i] << ' ' << name;
        }
        out << ") {\n        // TODO 实现此命令。\n";
        if (signature.result != "void") out << "        return {};\n";
        out << "    }\n} // namespace\n";
        return "edk::detail::invoke_thunk<&" + std::string(implementation) + '>';
    }

    out << "// ABI 参数布局见本文件的命令声明。\n"
        << "void " << implementation << "(\n"
        << "    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,\n"
        << "    [[maybe_unused]] abi::mdata_inf* args) {\n";
    if (command.m_shtCategory == -1)
        out << "    // args[0] 是接收者。\n";
    out << "    // TODO 实现此命令。\n"
        << "    if (result) *result = {};\n"
        << "    edk::host::report_error(\"FNE scaffold: command not implemented\");\n"
        << "}\n} // namespace\n";
    return std::string(implementation);
}

} // namespace

std::string DataTypeName(abi::data_type_t type) {
    switch (static_cast<abi::SystemDataType>(type)) {
    case abi::SystemDataType::Null: return "abi::sdt_null";
    case abi::SystemDataType::All: return "abi::sdt_all";
    case abi::SystemDataType::Byte: return "abi::sdt_byte";
    case abi::SystemDataType::Short: return "abi::sdt_short";
    case abi::SystemDataType::Int: return "abi::sdt_int";
    case abi::SystemDataType::Int64: return "abi::sdt_int64";
    case abi::SystemDataType::Float: return "abi::sdt_float";
    case abi::SystemDataType::Double: return "abi::sdt_double";
    case abi::SystemDataType::UInt32: return "abi::sdt_uint32";
    case abi::SystemDataType::UInt64: return "abi::sdt_uint64";
    case abi::SystemDataType::UInt16: return "abi::sdt_uint16";
    case abi::SystemDataType::PlatformInt: return "abi::sdt_int_ptr";
    case abi::SystemDataType::PlatformUInt: return "abi::sdt_ptr";
    case abi::SystemDataType::Bool: return "abi::sdt_bool";
    case abi::SystemDataType::DateTime: return "abi::sdt_date_time";
    case abi::SystemDataType::Text: return "abi::sdt_text";
    case abi::SystemDataType::Bin: return "abi::sdt_bin";
    case abi::SystemDataType::SubPtr: return "abi::sdt_sub_ptr";
    case abi::SystemDataType::Statement: return "abi::sdt_statement";
    }
    return std::format("{:#010x}u", type);
}

namespace {

std::string DataType(abi::data_type_t type, const abi::lib_info& library) {
    if (type > 0 && type <= static_cast<abi::data_type_t>(library.m_nDataTypeCount))
        return std::format("abi::local_type({})", type - 1);
    return DataTypeName(type);
}

std::string Level(abi::level value) {
    switch (value) {
    case abi::level::simple: return "abi::level::simple";
    case abi::level::secondary: return "abi::level::secondary";
    case abi::level::high: return "abi::level::high";
    }
    return std::format("static_cast<abi::level>({})", abi::Raw(value));
}

bool IsNumericDefault(abi::data_type_t type, const abi::lib_info& library) {
    constexpr abi::data_type_t numericGroupMask = 0xffff00ffu;
    if (type == abi::sdt_bool || (type & numericGroupMask) == (abi::sdt_int & numericGroupMask))
        return true;
    return type > 0 && type <= static_cast<abi::data_type_t>(library.m_nDataTypeCount) &&
           abi::HasFlag(library.m_pDataType[type - 1].m_dwState, abi::DataTypeState::Enum);
}

std::string ArgumentDefault(const abi::arg_info& argument, const abi::lib_info& library,
                            ArgState& flags) {
    if (!abi::HasFlag(flags, ArgState::HasDefaultValue) || !argument.m_nDefault)
        return "0";
    if (argument.m_dtType == abi::sdt_text) {
        return "reinterpret_cast<std::intptr_t>(" +
               CppString(reinterpret_cast<const char*>(argument.m_nDefault), library.m_nLanguage) + ")";
    }
    if (IsNumericDefault(argument.m_dtType, library)) {
        if (argument.m_nDefault == (std::numeric_limits<std::intptr_t>::min)())
            return std::format("({} - 1)", argument.m_nDefault + 1);
        return std::to_string(argument.m_nDefault);
    }
    flags = static_cast<ArgState>(abi::Raw(flags) & ~abi::Raw(ArgState::HasDefaultValue));
    return "0";
}

bool CanInferMetadata(const abi::cmd_info& command, const abi::lib_info& library) {
    if (command.m_wReserved != 0) return false;
    const auto arguments = std::span(command.m_pBeginArgInfo, static_cast<std::size_t>(command.m_nArgCount));
    for (const auto& argument : arguments) {
        if (argument.m_dtType != abi::sdt_all && abi::HasFlag(argument.m_dwState, ArgState::ReceiveAllType))
            return false;
        const bool hasDefault = abi::HasFlag(argument.m_dwState, ArgState::HasDefaultValue);
        if (hasDefault && abi::HasFlag(argument.m_dwState, ArgState::DefaultValueEmpty))
            return false;
        if (argument.m_nDefault && (!hasDefault || !IsNumericDefault(argument.m_dtType, library)))
            return false;
    }
    return true;
}

std::string_view StandardMacroFunction(const abi::cmd_info& command, const CommandSymbol& symbol,
                                       std::string_view registry_stem) {
    if (command.m_shtUserLevel != abi::level::simple || !command.m_szEgName ||
        command.m_szEgName != symbol.function)
        return {};
    const auto prefix = std::string(registry_stem) + '_';
    if (!symbol.function.starts_with(prefix)) return {};
    const auto function = std::string_view(symbol.function).substr(prefix.size());
    if (!IsIdentifier(function)) return {};

    constexpr auto inferred = abi::Raw(CommandState::ReturnArray | CommandState::AllowAppendNewArg);
    if (abi::Raw(command.m_wState) & ~(abi::cmd_os(abi::os_all) | inferred)) return {};
    if (command.m_nArgCount == 0 && command.accepts_extra_arguments()) return {};
    const auto os = abi::Raw(command.m_wState) & abi::cmd_os(abi::os_all);
    if (os != abi::cmd_os(abi::os_win) && (os || command.m_shtCategory == -1)) return {};
    return function;
}

void WriteTypedRegistration(std::ostream& out, std::int32_t index, const abi::lib_info& library,
                            const CommandSymbol& symbol, const CommandOwner& owner,
                            std::string_view registry_stem, std::string_view implementation,
                            bool standard) {
    const auto& command = library.m_pBeginCmdInfo[index];
    const auto language = library.m_nLanguage;
    const auto name = CppString(command.m_szName, language);
    const auto explanation = CppString(command.m_szExplain, language);
    const auto stemAndIndex = std::format("{}, {}", registry_stem, index);
    if (!standard) {
        out << "\nEDK_DEFINE_NAMED_CMD(" << stemAndIndex << ", " << symbol.function << ", " << implementation
            << ",\n    (edk::command_desc{" << name << ", " << CppString(command.m_szEgName, language)
            << ",\n        " << explanation << ", " << command.m_shtCategory;
        if (command.m_wState != CommandState::None || command.m_shtUserLevel != abi::level::simple)
            out << ", " << CommandFlags(command.m_wState);
        if (command.m_shtUserLevel != abi::level::simple) out << ", " << Level(command.m_shtUserLevel);
        out << "})";
    } else if (command.m_shtCategory == -1) {
        out << "\nEDK_DEFINE_METHOD(" << stemAndIndex << ", " << owner.typeIndex << ", " << implementation
            << ",\n    " << name << ", " << explanation;
    } else {
        const bool windows = (abi::Raw(command.m_wState) & abi::cmd_os(abi::os_win)) != 0;
        out << "\n" << (windows ? "EDK_DEFINE_CMD(" : "EDK_DEFINE_CMD_OS(") << stemAndIndex << ", ";
        if (!windows) out << "abi::Raw(abi::OsFlag::None), ";
        out << implementation << ",\n    " << name << ", " << explanation << ", " << command.m_shtCategory;
    }

    constexpr auto inferred = ArgState::ReceiveVar | ArgState::ReceiveArrayData |
        ArgState::DefaultValueEmpty | ArgState::HasDefaultValue;
    for (std::int32_t i = 0; i < command.m_nArgCount; ++i) {
        const auto& argument = command.m_pBeginArgInfo[i];
        const bool hasDefault = abi::HasFlag(argument.m_dwState, ArgState::HasDefaultValue);
        const auto flags = static_cast<ArgState>(abi::Raw(argument.m_dwState) & ~abi::Raw(inferred));
        const bool hasExtraFlags = flags != ArgState::None;
        out << ",\n    edk::arg(" << CppString(argument.m_szName, language);
        if (!argument.m_szExplain || *argument.m_szExplain || hasExtraFlags || hasDefault)
            out << ", " << CppString(argument.m_szExplain, language);
        if (hasExtraFlags || hasDefault) out << ", abi::Raw(" << ArgFlags(flags) << ')';
        if (hasDefault) {
            auto originalFlags = argument.m_dwState;
            out << ", " << ArgumentDefault(argument, library, originalFlags);
        }
        out << ')';
    }
    out << ")\n";
}

void WriteRegistration(std::ostream& out, std::int32_t index, const abi::lib_info& library,
                       const CommandSymbol& symbol, std::string_view registry_stem,
                       std::string_view abi_implementation) {
    const auto& command = library.m_pBeginCmdInfo[index];
    const auto language = library.m_nLanguage;
    const auto registration = symbol.function == "command" ? "commandRegistration" : "command";

    out << "\n#ifndef __E_STATIC_LIB\nnamespace {\n";
    if (command.m_nArgCount) {
        out << "const abi::arg_info arguments[] = {\n";
        for (std::int32_t i = 0; i < command.m_nArgCount; ++i) {
            const auto& argument = command.m_pBeginArgInfo[i];
            auto flags = argument.m_dwState;
            const auto value = ArgumentDefault(argument, library, flags);
            if (flags != argument.m_dwState)
                out << "    // 此参数的默认值格式需人工补充。\n";
            out << "    {\n"
                << "        .m_szName = " << CppString(argument.m_szName, language) << ",\n"
                << "        .m_szExplain = " << CppString(argument.m_szExplain, language) << ",\n"
                << "        .m_dtType = " << DataType(argument.m_dtType, library) << ",\n"
                << "        .m_nDefault = " << value << ",\n"
                << "        .m_dwState = " << ArgFlags(flags) << ",\n"
                << "    },\n";
        }
        out << "};\n\n";
    }
    out << "constexpr abi::cmd_info " << registration << "{\n"
        << "    .m_szName = " << CppString(command.m_szName, language) << ",\n"
        << "    .m_szEgName = " << CppString(command.m_szEgName, language) << ",\n"
        << "    .m_szExplain = " << CppString(command.m_szExplain, language) << ",\n"
        << "    .m_shtCategory = " << command.m_shtCategory << ",\n"
        << "    .m_wState = " << CommandFlags(command.m_wState) << ",\n"
        << "    .m_dtRetValType = " << DataType(command.m_dtRetValType, library) << ",\n"
        << "    .m_wReserved = " << command.m_wReserved << ",\n"
        << "    .m_shtUserLevel = " << Level(command.m_shtUserLevel) << ",\n";
    if (command.m_nArgCount)
        out << "    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),\n"
            << "    .m_pBeginArgInfo = arguments,\n";
    out << "};\n"
        << "} // namespace\n"
        << "#endif\n\n"
        << "EDK_DEFINE_NAMED_RAW_CMD(" << registry_stem << ", " << index << ", " << symbol.function
        << ",\n    " << abi_implementation << ", " << registration << ")\n";
}

} // namespace

void WriteCommand(std::ostream& out, std::int32_t index, const abi::lib_info& library,
                  const CommandSymbol& symbol, const CommandOwner& owner,
                  std::string_view registry_stem, std::string_view source_stem) {
    const auto& command = library.m_pBeginCmdInfo[index];
    const auto language = library.m_nLanguage;
    out << "#include \"../library.hpp\"\n\n"
        << "// 命令 " << index << "「" << DisplayText(command.m_szName, language) << "」\n";
    if (!owner.cppType.empty()) out << "// 所属类 " << owner.cppType << '\n';
    if (WriteCanonicalLifecycle(out, index, command, symbol, owner, language, registry_stem)) return;

    const auto signature = TypedSignature(command, owner);
    const bool inferred = !signature.result.empty() && CanInferMetadata(command, library);
    const auto standardName = inferred ? StandardMacroFunction(command, symbol, registry_stem) : std::string_view{};
    std::string implementation(standardName);
    if (implementation.empty()) {
        if (!symbol.english_fallback.empty()) {
            implementation = symbol.english_fallback.starts_with("fn") ? symbol.english_fallback
                                                                     : "fn" + symbol.english_fallback;
        } else if (!signature.result.empty() && source_stem.starts_with("fn") && IsIdentifier(source_stem) &&
                   symbol.function != source_stem) {
            implementation = source_stem;
        } else {
            implementation = symbol.function == "implement" ? "implementation" : "implement";
        }
    }
    const auto entry = WriteImplementation(out, command, signature, owner, implementation, language);
    if (inferred)
        WriteTypedRegistration(out, index, library, symbol, owner, registry_stem, implementation, !standardName.empty());
    else
        WriteRegistration(out, index, library, symbol, registry_stem, entry);
}

} // namespace fne_scaffold
