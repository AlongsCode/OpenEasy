#include "rust_gen_internal.hpp"

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace fne_scaffold::rust_detail {
namespace {

namespace fs = std::filesystem;

bool IsRustKeyword(std::string_view word) {
    constexpr std::string_view keywords[] = {
        "as", "async", "await", "break", "const", "continue", "crate", "dyn", "else", "enum",
        "extern", "false", "fn", "for", "gen", "if", "impl", "in", "let", "loop", "match",
        "mod", "move", "mut", "pub", "ref", "return", "self", "Self", "static", "struct",
        "super", "trait", "true", "type", "unsafe", "use", "where", "while",
        "abstract", "become", "box", "do", "final", "macro", "macro_rules", "override",
        "priv", "raw", "safe", "try", "typeof", "union", "unsized", "virtual", "yield",
    };
    return std::ranges::find(keywords, word) != std::end(keywords);
}

bool IsWindowsDeviceName(std::string_view lower) {
    constexpr std::string_view devices[] = {
        "con", "prn", "aux", "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9",
    };
    return std::ranges::find(devices, lower) != std::end(devices);
}

bool IsAsciiAlpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
bool IsAsciiUpper(char c) { return c >= 'A' && c <= 'Z'; }
bool IsAsciiLower(char c) { return c >= 'a' && c <= 'z'; }
bool IsAsciiDigit(char c) { return c >= '0' && c <= '9'; }
bool IsAsciiAlnum(char c) { return IsAsciiAlpha(c) || IsAsciiDigit(c); }

std::string ToSnakeCase(std::string_view raw) {
    std::string out;
    out.reserve(raw.size() + 8);
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (!IsAsciiAlnum(c)) {
            if (!out.empty() && out.back() != '_') out.push_back('_');
            continue;
        }
        if (IsAsciiUpper(c)) {
            const bool prevLowerOrDigit = i > 0 && (IsAsciiLower(raw[i - 1]) || IsAsciiDigit(raw[i - 1]));
            const bool nextLower = i + 1 < raw.size() && IsAsciiLower(raw[i + 1]);
            const bool prevUpper = i > 0 && IsAsciiUpper(raw[i - 1]);
            if (!out.empty() && out.back() != '_' && (prevLowerOrDigit || (prevUpper && nextLower)))
                out.push_back('_');
            out.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            out.push_back(c);
        }
    }
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    while (!out.empty() && out.back() == '_') out.pop_back();
    return out;
}

struct FlagBit {
    std::uint32_t bit;
    std::string_view name;
};

// `prefix` is either "" (when `use edk::abi::*;` is in scope) or "edk::abi::".
std::string RustFlags(std::uint32_t bits,
                      std::string_view rust_type,
                      std::string_view int_suffix,
                      std::initializer_list<FlagBit> names,
                      std::string_view prefix = {}) {
    std::vector<std::string> parts;
    bool has_raw = false;
    for (const auto [bit, name] : names) {
        if (bit == 0 || (bits & bit) != bit) continue;
        parts.push_back(std::format("{}{}::{}", prefix, rust_type, name));
        bits &= ~bit;
    }
    if (bits != 0) {
        parts.push_back(std::format("{:#x}{}", bits, int_suffix));
        has_raw = true;
    }
    if (parts.empty()) return std::format("{}{}::NONE", prefix, rust_type);
    if (parts.size() == 1 && !has_raw) return parts[0];
    if (parts.size() == 1 && has_raw) return std::format("{}{}({})", prefix, rust_type, parts[0]);

    std::string expr = std::format("{}{}(", prefix, rust_type);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) expr += " | ";
        if (parts[i].find("::") != std::string::npos) {
            expr += parts[i] + ".raw()";
        } else {
            expr += parts[i];
        }
    }
    expr.push_back(')');
    return expr;
}

} // namespace

std::ofstream OpenOutput(const fs::path& path) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    return out;
}

void CheckTable(std::string_view name, int count, const void* data) {
    if (count < 0 || count > kMaxTableSize || (count != 0 && !data))
        throw std::runtime_error("无效的 SDK 元数据表：" + std::string(name));
}

std::string MakeUniqueModName(std::string_view raw,
                              std::string_view fallback_prefix,
                              std::int32_t index,
                              std::unordered_set<std::string>& used) {
    std::string name = ToSnakeCase(raw);
    if (name.empty()) {
        name = std::string(fallback_prefix) + std::to_string(index);
    } else if (IsAsciiDigit(name.front())) {
        name = std::string(fallback_prefix) + name;
    }
    if (name.size() > 80) {
        name.resize(80);
        while (!name.empty() && name.back() == '_') name.pop_back();
        if (name.empty()) name = std::string(fallback_prefix) + std::to_string(index);
    }
    if (IsRustKeyword(name) || IsWindowsDeviceName(name) || name == "mod" || name == "lib") {
        name += "_item";
    }
    const std::string base = name;
    for (std::int32_t suffix = 0; !used.insert(LowerAscii(name)).second; ++suffix) {
        name = base + '_' + std::to_string(index);
        if (suffix) name += '_' + std::to_string(suffix);
    }
    return name;
}

std::string MakeRustCrateName(std::string_view binary_stem) {
    std::string name = ToSnakeCase(binary_stem);
    if (name.empty() || IsAsciiDigit(name.front())) name.insert(0, "edk_");
    if (name.size() > 48) {
        name.resize(48);
        while (!name.empty() && name.back() == '_') name.pop_back();
    }
    if (name.empty()) name = "edk_support_lib";
    if (IsRustKeyword(name)) name += "_lib";
    return name;
}

std::string MakeRustIdent(std::string_view raw, std::string_view fallback) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (IsAsciiAlnum(c) || c == '_') out.push_back(c);
    }
    if (out.empty() || IsAsciiDigit(out.front()) || IsRustKeyword(out))
        return std::string(fallback);
    if (out.size() > 64) out.resize(64);
    if (IsRustKeyword(out)) return std::string(fallback);
    return out;
}

std::string MakeRustParamIdent(const char* raw,
                               abi::lang language,
                               int pos,
                               std::unordered_set<std::string>& used) {
    std::string candidate;
    if (raw && *raw) {
        const std::string decoded = DecodeText(raw, language);
        const bool ascii_only = std::ranges::all_of(decoded, [](char c) {
            return static_cast<unsigned char>(c) < 0x80;
        });
        if (ascii_only) candidate = ToSnakeCase(decoded);
    }
    if (candidate.empty() || IsAsciiDigit(candidate.front()) || IsRustKeyword(candidate)) {
        candidate = "arg" + std::to_string(pos + 1);
    }
    if (candidate.size() > 40) candidate.resize(40);
    if (IsRustKeyword(candidate)) candidate += "_val";
    const std::string base = candidate;
    for (int suffix = 2; !used.insert(candidate).second; ++suffix) {
        candidate = base + '_' + std::to_string(suffix);
    }
    return candidate;
}

bool RemovePrefix(std::string& name, std::string_view prefix) {
    if (prefix.empty() || name.size() <= prefix.size() ||
        LowerAscii(name.substr(0, prefix.size())) != prefix)
        return false;
    name.erase(0, prefix.size());
    return true;
}

std::string RustStringLiteral(std::string_view utf8) {
    std::string out;
    out.reserve(utf8.size() + 8);
    out.push_back('"');
    for (const char ch : utf8) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (byte) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\0': out += "\\0"; break;
        default:
            if (byte < 0x20 || byte == 0x7F) {
                out += std::format("\\x{:02x}", byte);
            } else {
                out.push_back(ch);
            }
            break;
        }
    }
    out.push_back('"');
    return out;
}

std::string DecodedStr(const char* raw, abi::lang language) {
    return raw ? DecodeText(raw, language) : std::string{};
}

std::string RustLit(const char* raw, abi::lang language) {
    return RustStringLiteral(DecodedStr(raw, language));
}

std::string RustCStr(const char* raw, abi::lang language) {
    return raw ? "edk::cstr!(" + RustStringLiteral(DecodeText(raw, language)) + ")" : "core::ptr::null()";
}

std::string RustDouble(double value) {
    if (!std::isfinite(value)) {
        return std::format("f64::from_bits({:#018x}u64)", std::bit_cast<std::uint64_t>(value));
    }
    if (value == 0.0 && std::signbit(value)) return "-0.0";
    char buffer[64];
    const auto converted = std::to_chars(buffer, buffer + sizeof(buffer), value, std::chars_format::general);
    if (converted.ec != std::errc{})
        throw std::runtime_error("无法格式化支持库数值常量");
    std::string literal(buffer, converted.ptr);
    if (literal.find_first_of(".eE") == std::string::npos) literal += ".0";
    return literal;
}

std::string RustIsize(std::intptr_t value) {
    if (value == (std::numeric_limits<std::intptr_t>::min)()) return "isize::MIN";
    return std::to_string(value);
}

std::string RustArgFlags(abi::ArgState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "ArgState", "u32", {
        {abi::Raw(abi::ArgState::HasDefaultValue), "HAS_DEFAULT_VALUE"},
        {abi::Raw(abi::ArgState::DefaultValueEmpty), "OPTIONAL"},
        {abi::Raw(abi::ArgState::ReceiveVar), "RECEIVE_VAR"},
        {abi::Raw(abi::ArgState::ReceiveVarArray), "RECEIVE_VAR_ARRAY"},
        {abi::Raw(abi::ArgState::ReceiveVarOrArray), "RECEIVE_VAR_OR_ARRAY"},
        {abi::Raw(abi::ArgState::ReceiveArrayData), "RECEIVE_ARRAY_DATA"},
        {abi::Raw(abi::ArgState::ReceiveAllType), "RECEIVE_ALL_TYPE"},
        {abi::Raw(abi::ArgState::ReceiveVarOrOther), "RECEIVE_VAR_OR_OTHER"},
    }, prefix);
}

std::string RustCommandFlags(abi::CommandState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "CommandState", "u16", {
        {abi::Raw(abi::CommandState::Hidden), "HIDDEN"},
        {abi::Raw(abi::CommandState::Error), "ERROR"},
        {abi::Raw(abi::CommandState::DisabledInRelease), "DISABLED_IN_RELEASE"},
        {abi::Raw(abi::CommandState::AllowAppendNewArg), "ALLOW_APPEND_NEW_ARG"},
        {abi::Raw(abi::CommandState::ReturnArray), "RETURN_ARRAY"},
        {abi::Raw(abi::CommandState::ObjectCopy), "OBJECT_COPY"},
        {abi::Raw(abi::CommandState::ObjectFree), "OBJECT_FREE"},
        {abi::Raw(abi::CommandState::ObjectConstruct), "OBJECT_CONSTRUCT"},
        {0x8000u, "OS_WIN"},
        {0x4000u, "OS_LINUX"},
        {0x2000u, "OS_UNIX"},
    }, prefix);
}

std::string RustDataTypeFlags(abi::DataTypeState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "DataTypeState", "u32", {
        {abi::Raw(abi::DataTypeState::Hidden), "HIDDEN"},
        {abi::Raw(abi::DataTypeState::Error), "ERROR"},
        {abi::Raw(abi::DataTypeState::ExternalEvent), "EXTERNAL_EVENT"},
        {abi::Raw(abi::DataTypeState::MsgFilterControl), "MSG_FILTER_CONTROL"},
        {abi::Raw(abi::DataTypeState::WindowUnit), "WINDOW_UNIT"},
        {abi::Raw(abi::DataTypeState::Container), "CONTAINER"},
        {abi::Raw(abi::DataTypeState::TabUnit), "TAB_UNIT"},
        {abi::Raw(abi::DataTypeState::ForceTabStop), "FORCE_TAB_STOP"},
        {abi::Raw(abi::DataTypeState::FunctionProvider), "FUNCTION_PROVIDER"},
        {abi::Raw(abi::DataTypeState::CannotGetFocus), "CANNOT_GET_FOCUS"},
        {abi::Raw(abi::DataTypeState::DefaultNoTabStop), "DEFAULT_NO_TAB_STOP"},
        {abi::Raw(abi::DataTypeState::ExternalComponent), "EXTERNAL_COMPONENT"},
        {abi::Raw(abi::DataTypeState::Enum), "ENUM"},
        {abi::Raw(abi::DataTypeState::NoElementTable), "NO_ELEMENT_TABLE"},
        {abi::Raw(abi::DataTypeState::HasPropertyConverter), "HAS_PROPERTY_CONVERTER"},
        {abi::os_win, "OS_WIN"},
        {abi::os_linux, "OS_LINUX"},
        {abi::os_unix, "OS_UNIX"},
    }, prefix);
}

std::string RustElementFlags(abi::ElementState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "ElementState", "u32", {
        {abi::Raw(abi::ElementState::HasDefaultValue), "HAS_DEFAULT_VALUE"},
        {abi::Raw(abi::ElementState::Hidden), "HIDDEN"},
    }, prefix);
}

std::string RustEventFlags(abi::EventState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "EventState", "u32", {
        {abi::Raw(abi::EventState::Hidden), "HIDDEN"},
        {abi::Raw(abi::EventState::KeyEvent), "KEY_EVENT"},
        {abi::Raw(abi::EventState::ReturnInt), "RETURN_INT"},
        {abi::Raw(abi::EventState::ReturnBool), "RETURN_BOOL"},
        {abi::Raw(abi::EventState::OsWindows), "OS_WINDOWS"},
        {abi::Raw(abi::EventState::Version2), "VERSION2"},
    }, prefix);
}

std::string RustEventArgFlags(abi::EventArgState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "EventArgState", "u32", {
        {abi::Raw(abi::EventArgState::Bool), "BOOL"},
        {abi::Raw(abi::EventArgState::ByRef), "BY_REF"},
    }, prefix);
}

std::string RustPropertyFlags(abi::PropertyState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "PropertyState", "u16", {
        {abi::Raw(abi::PropertyState::FixedSlotMask), "FIXED_SLOT_MASK"},
        {abi::Raw(abi::PropertyState::HasIndent), "HAS_INDENT"},
        {abi::Raw(abi::PropertyState::GroupLine), "GROUP_LINE"},
        {abi::Raw(abi::PropertyState::ReadOnly), "READ_ONLY"},
        {abi::Raw(abi::PropertyState::CannotInit), "CANNOT_INIT"},
        {abi::Raw(abi::PropertyState::Hidden), "HIDDEN"},
        {abi::Raw(abi::PropertyState::OsWindows), "OS_WINDOWS"},
    }, prefix);
}

std::string RustLibFlags(abi::LibState flags, std::string_view prefix) {
    return RustFlags(abi::Raw(flags), "LibState", "u32", {
        {abi::Raw(abi::LibState::FuncNoRunCode), "FUNC_NO_RUN_CODE"},
        {abi::Raw(abi::LibState::NoEditInfo), "NO_EDIT_INFO"},
        {abi::Raw(abi::LibState::IsDbLib), "IS_DB_LIB"},
        {abi::Raw(abi::LibState::HasSuperTemplate), "HAS_SUPER_TEMPLATE"},
        {abi::Raw(abi::LibState::LibInfo2), "LIB_INFO2"},
        {abi::Raw(abi::LibState::IdePlugin), "IDE_PLUGIN"},
        {abi::os_win, "OS_WIN"},
        {abi::os_linux, "OS_LINUX"},
        {abi::os_unix, "OS_UNIX"},
    }, prefix);
}

std::string RustCommandLevel(abi::level level, std::string_view prefix) {
    switch (level) {
    case abi::level::simple: return std::format("{}CommandLevel::SIMPLE", prefix);
    case abi::level::secondary: return std::format("{}CommandLevel::SECONDARY", prefix);
    case abi::level::high: return std::format("{}CommandLevel::HIGH", prefix);
    }
    return std::format("{}CommandLevel({})", prefix, abi::Raw(level));
}

std::string RustCommandLevelAttr(abi::level level) {
    switch (level) {
    case abi::level::simple: return "simple";
    case abi::level::secondary: return "secondary";
    case abi::level::high: return "high";
    }
    return std::format("edk::abi::CommandLevel({})", abi::Raw(level));
}

std::string RustConstType(abi::ConstType type, std::string_view prefix) {
    switch (type) {
    case abi::ConstType::Num: return std::format("{}ConstType::NUM", prefix);
    case abi::ConstType::Bool: return std::format("{}ConstType::BOOL", prefix);
    case abi::ConstType::Text: return std::format("{}ConstType::TEXT", prefix);
    }
    const auto raw = abi::Raw(type);
    if (raw == 0) return std::format("{}ConstType::NULL", prefix);
    return std::format("{}ConstType({})", prefix, raw);
}

std::string RustPropertyKind(abi::PropertyKind kind, std::string_view prefix) {
    switch (kind) {
    case abi::PropertyKind::PickSpecInt: return std::format("{}PropertyKind::PICK_SPEC_INT", prefix);
    case abi::PropertyKind::Int: return std::format("{}PropertyKind::INT", prefix);
    case abi::PropertyKind::Double: return std::format("{}PropertyKind::DOUBLE", prefix);
    case abi::PropertyKind::Bool: return std::format("{}PropertyKind::BOOL", prefix);
    case abi::PropertyKind::DateTime: return std::format("{}PropertyKind::DATE_TIME", prefix);
    case abi::PropertyKind::Text: return std::format("{}PropertyKind::TEXT", prefix);
    case abi::PropertyKind::PickInt: return std::format("{}PropertyKind::PICK_INT", prefix);
    case abi::PropertyKind::PickText: return std::format("{}PropertyKind::PICK_TEXT", prefix);
    case abi::PropertyKind::EditPickText: return std::format("{}PropertyKind::EDIT_PICK_TEXT", prefix);
    case abi::PropertyKind::Pic: return std::format("{}PropertyKind::PIC", prefix);
    case abi::PropertyKind::Icon: return std::format("{}PropertyKind::ICON", prefix);
    case abi::PropertyKind::Cursor: return std::format("{}PropertyKind::CURSOR", prefix);
    case abi::PropertyKind::Music: return std::format("{}PropertyKind::MUSIC", prefix);
    case abi::PropertyKind::Font: return std::format("{}PropertyKind::FONT", prefix);
    case abi::PropertyKind::Color: return std::format("{}PropertyKind::COLOR", prefix);
    case abi::PropertyKind::ColorTrans: return std::format("{}PropertyKind::COLOR_TRANS", prefix);
    case abi::PropertyKind::FileName: return std::format("{}PropertyKind::FILE_NAME", prefix);
    case abi::PropertyKind::ColorBack: return std::format("{}PropertyKind::COLOR_BACK", prefix);
    case abi::PropertyKind::DataSource: return std::format("{}PropertyKind::DATA_SOURCE", prefix);
    case abi::PropertyKind::DataProvider: return std::format("{}PropertyKind::DATA_PROVIDER", prefix);
    case abi::PropertyKind::DataColumn: return std::format("{}PropertyKind::DATA_COLUMN", prefix);
    case abi::PropertyKind::QueryText: return std::format("{}PropertyKind::QUERY_TEXT", prefix);
    case abi::PropertyKind::QuerySql: return std::format("{}PropertyKind::QUERY_SQL", prefix);
    case abi::PropertyKind::ImageList: return std::format("{}PropertyKind::IMAGE_LIST", prefix);
    case abi::PropertyKind::Customize: return std::format("{}PropertyKind::CUSTOMIZE", prefix);
    }
    return std::format("{}PropertyKind({})", prefix, abi::Raw(kind));
}

std::string RustDataType(abi::data_type_t type,
                         const abi::lib_info& library,
                         std::string_view prefix) {
    if (type > 0 && type <= static_cast<abi::data_type_t>(library.m_nDataTypeCount))
        return std::format("{}local_type({})", prefix, type - 1);
    switch (static_cast<abi::SystemDataType>(type)) {
    case abi::SystemDataType::Null: return std::format("{}SDT_NULL", prefix);
    case abi::SystemDataType::All: return std::format("{}SDT_ALL", prefix);
    case abi::SystemDataType::Byte: return std::format("{}SDT_BYTE", prefix);
    case abi::SystemDataType::Short: return std::format("{}SDT_SHORT", prefix);
    case abi::SystemDataType::Int: return std::format("{}SDT_INT", prefix);
    case abi::SystemDataType::Int64: return std::format("{}SDT_INT64", prefix);
    case abi::SystemDataType::Float: return std::format("{}SDT_FLOAT", prefix);
    case abi::SystemDataType::Double: return std::format("{}SDT_DOUBLE", prefix);
    case abi::SystemDataType::UInt32: return std::format("{}SDT_UINT32", prefix);
    case abi::SystemDataType::UInt64: return std::format("{}SDT_UINT64", prefix);
    case abi::SystemDataType::UInt16: return std::format("{}SDT_UINT16", prefix);
    case abi::SystemDataType::PlatformInt: return std::format("{}SDT_INT_PTR", prefix);
    case abi::SystemDataType::PlatformUInt: return std::format("{}SDT_PTR", prefix);
    case abi::SystemDataType::Bool: return std::format("{}SDT_BOOL", prefix);
    case abi::SystemDataType::DateTime: return std::format("{}SDT_DATE_TIME", prefix);
    case abi::SystemDataType::Text: return std::format("{}SDT_TEXT", prefix);
    case abi::SystemDataType::Bin: return std::format("{}SDT_BIN", prefix);
    case abi::SystemDataType::SubPtr: return std::format("{}SDT_SUB_PTR", prefix);
    case abi::SystemDataType::Statement: return std::format("{}SDT_STATEMENT", prefix);
    }
    return std::format("{:#010x}u32", type);
}

} // namespace fne_scaffold::rust_detail
