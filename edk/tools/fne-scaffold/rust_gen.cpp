#include "rust_gen.hpp"

#include "easyc/util/library_text.hpp"
#include "easyc/util/text.hpp"
#include <edk/text.hpp>
#include <windows.h>

#include <algorithm>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <ostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fne_scaffold {
namespace {

namespace fs = std::filesystem;

constexpr int kMaxTableSize = 65535;

std::runtime_error WinError(std::string_view description, DWORD code) {
    return std::runtime_error(std::format("{}（Windows 错误 {}）", description, code));
}

class StagingDirectory {
public:
    explicit StagingDirectory(const fs::path& destination)
        : destination_(destination),
          staging_(destination.parent_path() /
                   std::format(L".edk-scaffold-rust-{}", GetCurrentProcessId())) {
        if (destination_.filename().empty())
            throw std::runtime_error("请指定一个新的工程目录");
        if (fs::exists(destination_))
            throw std::runtime_error("目标目录已存在，请指定一个新目录");
        if (destination_.has_parent_path())
            fs::create_directories(destination_.parent_path());
        if (!fs::create_directory(staging_))
            throw std::runtime_error("无法创建工程临时目录");
    }

    StagingDirectory(const StagingDirectory&) = delete;
    StagingDirectory& operator=(const StagingDirectory&) = delete;

    ~StagingDirectory() {
        if (!staging_.empty()) {
            std::error_code error;
            fs::remove_all(staging_, error);
        }
    }

    const fs::path& path() const { return staging_; }

    void Publish() {
        if (!MoveFileExW(staging_.c_str(), destination_.c_str(), MOVEFILE_WRITE_THROUGH))
            throw WinError("无法提交生成的工程目录", GetLastError());
        staging_.clear();
    }

private:
    fs::path destination_;
    fs::path staging_;
};

std::ofstream OpenOutput(const fs::path& path) {
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path, std::ios::binary);
    return out;
}

void CopyDirectorySkippingBuildArtifacts(const fs::path& src, const fs::path& dst) {
    fs::create_directories(dst);
    for (const auto& entry : fs::directory_iterator(src)) {
        const auto name = LowerAscii(easyc::text::WideToUtf8(entry.path().filename().wstring()));
        if (entry.is_directory()) {
            if (name == "target" || name == ".git" || name == "__pycache__") continue;
            CopyDirectorySkippingBuildArtifacts(entry.path(), dst / entry.path().filename());
        } else if (entry.is_regular_file()) {
            if (name.ends_with(".pyc")) continue;
            fs::copy_file(entry.path(), dst / entry.path().filename(),
                          fs::copy_options::overwrite_existing);
        }
    }
}

void CheckTable(std::string_view name, int count, const void* data) {
    if (count < 0 || count > kMaxTableSize || (count != 0 && !data))
        throw std::runtime_error("无效的 SDK 元数据表：" + std::string(name));
}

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

std::string MakeUniqueModName(std::string_view raw, std::string_view fallback_prefix,
                              std::int32_t index, std::unordered_set<std::string>& used) {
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

std::string MakeRustParamIdent(const char* raw, abi::lang language, int pos,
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

struct FlagBit {
    std::uint32_t bit;
    std::string_view name;
};

// `prefix` is either "" (when `use edk::abi::*;` is in scope) or "edk::abi::".
std::string RustFlags(std::uint32_t bits, std::string_view rust_type,
                      std::string_view int_suffix, std::initializer_list<FlagBit> names,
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

std::string RustArgFlags(abi::ArgState flags, std::string_view prefix = {}) {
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

std::string RustCommandFlags(abi::CommandState flags, std::string_view prefix = {}) {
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

std::string RustDataTypeFlags(abi::DataTypeState flags, std::string_view prefix = {}) {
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

std::string RustElementFlags(abi::ElementState flags, std::string_view prefix = {}) {
    return RustFlags(abi::Raw(flags), "ElementState", "u32", {
        {abi::Raw(abi::ElementState::HasDefaultValue), "HAS_DEFAULT_VALUE"},
        {abi::Raw(abi::ElementState::Hidden), "HIDDEN"},
    }, prefix);
}

std::string RustEventFlags(abi::EventState flags, std::string_view prefix = {}) {
    return RustFlags(abi::Raw(flags), "EventState", "u32", {
        {abi::Raw(abi::EventState::Hidden), "HIDDEN"},
        {abi::Raw(abi::EventState::KeyEvent), "KEY_EVENT"},
        {abi::Raw(abi::EventState::ReturnInt), "RETURN_INT"},
        {abi::Raw(abi::EventState::ReturnBool), "RETURN_BOOL"},
        {abi::Raw(abi::EventState::OsWindows), "OS_WINDOWS"},
        {abi::Raw(abi::EventState::Version2), "VERSION2"},
    }, prefix);
}

std::string RustEventArgFlags(abi::EventArgState flags, std::string_view prefix = {}) {
    return RustFlags(abi::Raw(flags), "EventArgState", "u32", {
        {abi::Raw(abi::EventArgState::Bool), "BOOL"},
        {abi::Raw(abi::EventArgState::ByRef), "BY_REF"},
    }, prefix);
}

std::string RustPropertyFlags(abi::PropertyState flags, std::string_view prefix = {}) {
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

std::string RustLibFlags(abi::LibState flags, std::string_view prefix = {}) {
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

std::string RustCommandLevel(abi::level level, std::string_view prefix = {}) {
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

std::string RustConstType(abi::ConstType type, std::string_view prefix = {}) {
    switch (type) {
    case abi::ConstType::Num: return std::format("{}ConstType::NUM", prefix);
    case abi::ConstType::Bool: return std::format("{}ConstType::BOOL", prefix);
    case abi::ConstType::Text: return std::format("{}ConstType::TEXT", prefix);
    }
    const auto raw = abi::Raw(type);
    if (raw == 0) return std::format("{}ConstType::NULL", prefix);
    return std::format("{}ConstType({})", prefix, raw);
}

std::string RustPropertyKind(abi::PropertyKind kind, std::string_view prefix = {}) {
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

std::string RustDataType(abi::data_type_t type, const abi::lib_info& library,
                         std::string_view prefix = {}) {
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

bool IsNumericDefault(abi::data_type_t type, const abi::lib_info& library) {
    constexpr abi::data_type_t numericGroupMask = 0xffff00ffu;
    if (type == abi::sdt_bool || (type & numericGroupMask) == (abi::sdt_int & numericGroupMask))
        return true;
    return type > 0 && type <= static_cast<abi::data_type_t>(library.m_nDataTypeCount) &&
           abi::HasFlag(library.m_pDataType[type - 1].m_dwState, abi::DataTypeState::Enum);
}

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
    return RustStringLiteral(DecodeText(std::string_view(start, static_cast<std::size_t>(end - start)), language));
}

bool RemovePrefix(std::string& name, std::string_view prefix) {
    if (prefix.empty() || name.size() <= prefix.size() ||
        LowerAscii(name.substr(0, prefix.size())) != prefix)
        return false;
    name.erase(0, prefix.size());
    return true;
}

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

std::vector<std::string> CollectMergedDependentLibs(std::string_view original_deps, abi::lang language) {
    static constexpr std::string_view kRustStdLibs[] = {
        "user32.lib", "gdi32.lib", "comctl32.lib", "ws2_32.lib",
        "userenv.lib", "bcrypt.lib", "ntdll.lib", "synchronization.lib", "advapi32.lib",
    };

    std::vector<std::string> merged;
    std::unordered_set<std::string> seen;
    const auto add = [&](std::string lib) {
        if (lib.empty()) return;
        const auto key = LowerAscii(lib);
        if (seen.insert(key).second) merged.push_back(std::move(lib));
    };

    for (const auto lib : kRustStdLibs) add(std::string(lib));

    while (!original_deps.empty() && original_deps.front() != '\0') {
        const auto pos = original_deps.find('\0');
        const auto item = original_deps.substr(0, pos);
        std::string decoded = edk::text::validate_utf8(item).valid
            ? std::string(item)
            : easyc::text::DecodeLibraryText(item, language);
        add(std::move(decoded));
        if (pos == std::string_view::npos) break;
        original_deps.remove_prefix(pos + 1);
    }
    return merged;
}

// ============================================================================
// 强类型 #[edk::edk_cmd] 签名识别（确保生成的 ABI 元数据与原库一致）
// ============================================================================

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

TypedCmdSignature AnalyzeTypedCommand(const abi::cmd_info& cmd, int owner_type,
                                      const abi::lib_info& library) {
    TypedCmdSignature sig;
    constexpr auto kLifecycle =
        abi::CommandState::ObjectConstruct | abi::CommandState::ObjectCopy | abi::CommandState::ObjectFree;
    if (cmd.is_error() || abi::HasFlag(cmd.m_wState, kLifecycle)) return sig;

    if (cmd.m_shtCategory < 0) {
        // Only single-owner WindowUnit member methods have an implicit UnitRef receiver.
        if (cmd.m_shtCategory != -1 || owner_type < 0 ||
            owner_type >= library.m_nDataTypeCount ||
            !HasComponentInterface(library.m_pDataType[owner_type])) {
            return sig;
        }
        sig.has_unit_receiver = true;
    }

    // Check return type
    if (cmd.m_dtRetValType == abi::sdt_null) {
        if (cmd.returns_array()) return sig;
        sig.ret_ty.clear();
    } else {
        auto scalar = RustScalarType(cmd.m_dtRetValType, true);
        if (scalar.empty()) return sig;
        sig.ret_ty = cmd.returns_array() ? ("Vec<" + scalar + ">") : std::move(scalar);
    }

    // Check variadic flag consistency
    const bool variadic = cmd.accepts_extra_arguments();
    if (variadic && cmd.m_nArgCount == 0) return sig;

    // Check every argument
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
        // Reject any unhandled or compound arg flags (preserve exact flags via edk_raw_cmd!).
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

// ============================================================================
// Project File Writers
// ============================================================================

void WriteCargoToml(const fs::path& root, std::string_view crate_name, const abi::lib_info& library) {
    const int major = (std::max)(0, library.m_nMajorVersion);
    const int minor = (std::max)(0, library.m_nMinorVersion);
    const int build = (std::max)(0, library.m_nBuildNumber);

    auto out = OpenOutput(root / L"Cargo.toml");
    out << "[workspace]\n"
        << "resolver = \"2\"\n\n"
        << "[workspace.package]\n"
        << "version = \"0.1.0\"\n"
        << "edition = \"2021\"\n"
        << "license = \"MIT OR Apache-2.0\"\n"
        << "authors = [\"OpenEasyCore\"]\n\n"
        << "[package]\n"
        << "name = " << RustStringLiteral(crate_name) << "\n"
        << "version = \"" << major << '.' << minor << '.' << build << "\"\n"
        << "edition = \"2021\"\n"
        << "publish = false\n\n"
        << "[lib]\n"
        << "name = " << RustStringLiteral(crate_name) << "\n"
        << "crate-type = [\"cdylib\", \"staticlib\", \"rlib\"]\n\n"
        << "[features]\n"
        << "default = []\n"
        << "static-lib = []\n\n"
        << "[dependencies]\n"
        << "edk = { path = \"sdk/rust/crates/edk\" }\n\n"
        << "[profile.release]\n"
        << "opt-level = 3\n"
        << "lto = \"thin\"\n"
        << "codegen-units = 1\n"
        << "strip = \"symbols\"\n";
    out.close();
}

void WriteBuildRs(const fs::path& root) {
    auto out = OpenOutput(root / L"build.rs");
    out << R"rs(use std::env;
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo:rerun-if-changed=build.rs");

    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    if target_os != "windows" {
        return;
    }

    // 静态编译模式（--features static-lib）仅产出 .lib 符号归档，不链接动态库资源。
    if env::var_os("CARGO_FEATURE_STATIC_LIB").is_some() {
        return;
    }

    // 可选：如需为窗体组件或命令嵌入工具箱位图资源，创建 res/library.rc 后自动编译并链接到 .fne。
    let manifest_dir = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let rc_file = manifest_dir.join("res").join("library.rc");
    if rc_file.is_file() {
        println!("cargo:rerun-if-changed=res/library.rc");
        let out_dir = PathBuf::from(env::var("OUT_DIR").unwrap());
        let res_file = out_dir.join("library.res");
        let rc_exe = find_rc_exe()
            .expect("未能定位 Windows SDK rc.exe，请在 VS 开发者命令行运行或在 PATH 中加入 rc.exe");
        let status = Command::new(&rc_exe)
            .arg("/nologo")
            .arg("/fo")
            .arg(&res_file)
            .arg(&rc_file)
            .status()
            .expect("调用 Windows SDK rc.exe 失败");
        assert!(
            status.success(),
            "rc.exe 编译 {} 失败，退出码: {status}",
            rc_file.display()
        );
        println!("cargo:rustc-link-arg-cdylib={}", res_file.display());
    }
}

fn find_rc_exe() -> Option<PathBuf> {
    if let Ok(path_var) = env::var("PATH") {
        for dir in env::split_paths(&path_var) {
            let candidate = dir.join("rc.exe");
            if candidate.is_file() {
                return Some(candidate);
            }
        }
    }

    let sdk = env::var_os("WindowsSdkDir").map(PathBuf::from).or_else(|| {
        env::var_os("ProgramFiles(x86)").map(|dir| PathBuf::from(dir).join(r"Windows Kits\10"))
    })?;
    let kits_bin = sdk.join("bin");
    if kits_bin.is_dir() {
        let mut versions: Vec<PathBuf> = std::fs::read_dir(kits_bin)
            .ok()?
            .filter_map(|e| e.ok().map(|e| e.path()))
            .filter(|p| p.is_dir())
            .collect();
        versions.sort();
        versions.reverse();
        for ver in versions {
            for arch in ["x64", "x86"] {
                let candidate = ver.join(arch).join("rc.exe");
                if candidate.is_file() {
                    return Some(candidate);
                }
            }
        }
    }
    None
}
)rs";
    out.close();
}

void WriteBuildPs1(const fs::path& root,
                   std::string_view binary_name,
                   std::string_view crate_name,
                   std::string_view iso_prefix,
                   std::string_view notify_symbol,
                   const std::vector<std::string>& component_export_symbols) {
    constexpr std::string_view default_target =
        sizeof(void*) == 4 ? "i686-pc-windows-msvc" : "x86_64-pc-windows-msvc";

    auto out = OpenOutput(root / L"build.ps1");
    out << "\xEF\xBB\xBF"
        << "param(\n"
        << "    [string]$Target = \"" << default_target << "\",\n"
        << "    [string]$OutDir = \"\",\n"
        << "    [string]$TargetDir = \"\",\n"
        << "    [string]$RustRoot = \"\"\n"
        << ")\n\n"
        << "$ErrorActionPreference = \"Stop\"\n\n"
        << "function Resolve-Python {\n"
        << "    $candidates = @(\n"
        << "        @{ Exe = \"python\";  Prefix = @() },\n"
        << "        @{ Exe = \"py\";      Prefix = @(\"-3\") },\n"
        << "        @{ Exe = \"python3\"; Prefix = @() }\n"
        << "    )\n"
        << "    foreach ($c in $candidates) {\n"
        << "        $cmd = Get-Command $c.Exe -ErrorAction SilentlyContinue\n"
        << "        if (-not $cmd) { continue }\n"
        << "        try {\n"
        << "            $checkArgs = @($c.Prefix) + @(\"-c\", \"import sys; print(sys.version_info[0])\")\n"
        << "            $ver = & $cmd.Source @checkArgs 2>$null\n"
        << "            if ($LASTEXITCODE -eq 0 -and ($ver | Out-String).Trim() -eq \"3\") {\n"
        << "                return @{ Exe = $cmd.Source; Prefix = $c.Prefix }\n"
        << "            }\n"
        << "        } catch { }\n"
        << "    }\n"
        << "    throw \"未找到可用的 Python 3（已检查 python / py -3 / python3）。静态库符号隔离依赖 Python 3 与 Rust llvm-tools，请安装 Python 3（https://www.python.org/downloads/）并确保加入 PATH。\"\n"
        << "}\n\n"
        << "if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {\n"
        << "    $cargoHomeDir = if ($RustRoot) { Join-Path $RustRoot 'cargo' } elseif ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $HOME '.cargo' }\n"
        << "    $candidateBin = Join-Path $cargoHomeDir 'bin'\n"
        << "    if (Test-Path (Join-Path $candidateBin 'cargo.exe')) {\n"
        << "        if ($RustRoot -and -not $env:RUSTUP_HOME) { $env:RUSTUP_HOME = Join-Path $RustRoot 'rustup' }\n"
        << "        if (-not $env:CARGO_HOME) { $env:CARGO_HOME = $cargoHomeDir }\n"
        << "        $env:Path = \"$candidateBin;$env:Path\"\n"
        << "    }\n"
        << "}\n\n"
        << "$pythonInfo = Resolve-Python\n"
        << "$isolateScript = Join-Path $PSScriptRoot \"sdk\\rust\\tools\\isolate_staticlib.py\"\n"
        << "if (-not (Test-Path -LiteralPath $isolateScript)) {\n"
        << "    throw \"缺少静态库符号隔离脚本: $isolateScript\"\n"
        << "}\n\n"
        << "if ([string]::IsNullOrWhiteSpace($OutDir)) {\n"
        << "    $OutDir = Join-Path $PSScriptRoot \"out\"\n"
        << "}\n"
        << "if ([string]::IsNullOrWhiteSpace($TargetDir)) {\n"
        << "    $TargetDir = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $PSScriptRoot \"target\" }\n"
        << "}\n"
        << "New-Item -ItemType Directory -Force -Path $OutDir, $TargetDir | Out-Null\n"
        << "$OutDir = (Resolve-Path -LiteralPath $OutDir).Path\n"
        << "$TargetDir = (Resolve-Path -LiteralPath $TargetDir).Path\n"
        << "$env:CARGO_TARGET_DIR = $TargetDir\n\n"
        << "# 仅为目标三元组开启静态 CRT（+crt-static），避免影响宿主 proc-macro（edk-macros）。\n"
        << "$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n"
        << "$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n\n"
        << "$isLinux = $Target -like \"*-linux-*\"\n";
    if (component_export_symbols.empty()) {
        out << "$extraPublicSymbols = @()\n\n";
    } else {
        out << "$extraPublicSymbols = @(\n";
        for (std::size_t i = 0; i < component_export_symbols.size(); ++i) {
            out << "    '" << component_export_symbols[i] << "'"
                << (i + 1 < component_export_symbols.size() ? "," : "") << "\n";
        }
        out << ")\n\n";
    }
    out << "Push-Location $PSScriptRoot\n"
        << "try {\n"
        << "    $fnePath = \"\"\n"
        << "    if (-not $isLinux) {\n"
        << "        Write-Host \"=== Building dynamic " << binary_name << ".fne ($Target) ===\"\n"
        << "        & cargo rustc --release --target $Target --lib --crate-type cdylib\n"
        << "        if ($LASTEXITCODE -ne 0) { throw \"cdylib 构建失败 ($Target)\" }\n"
        << "        $dllPath = Join-Path $TargetDir \"$Target\\release\\" << crate_name << ".dll\"\n"
        << "        $fnePath = Join-Path $OutDir \"" << binary_name << ".fne\"\n"
        << "        Copy-Item -Force $dllPath $fnePath\n"
        << "    }\n\n"
        << "    $rawStatic = if ($isLinux) { \"lib" << crate_name << ".a\" } else { \"" << crate_name << ".lib\" }\n"
        << "    $staticName = if ($isLinux) { \"lib" << binary_name << "_static.a\" } else { \"" << binary_name << "_static.lib\" }\n"
        << "    Write-Host \"=== Building static $staticName ($Target) ===\"\n"
        << "    & cargo rustc --release --target $Target --features static-lib --lib --crate-type staticlib\n"
        << "    if ($LASTEXITCODE -ne 0) { throw \"staticlib 构建失败 ($Target)\" }\n"
        << "    $libPath = Join-Path $TargetDir \"$Target\\release\\$rawStatic\"\n"
        << "    $staticOut = Join-Path $OutDir $staticName\n\n"
        << "    Write-Host \"=== Isolating staticlib symbols ($staticName) ===\"\n"
        << "    $isoArgs = @(\n"
        << "        \"-B\",\n"
        << "        $isolateScript,\n"
        << "        $libPath,\n"
        << "        $staticOut,\n"
        << "        \"--target\", $Target,\n"
        << "        \"--prefix\", \"__edk_" << iso_prefix << "_\",\n"
        << "        \"--commands-tsv\", (Join-Path $PSScriptRoot \"commands.tsv\"),\n"
        << "        \"--public-symbol\", '" << notify_symbol << "'\n"
        << "    )\n"
        << "    foreach ($sym in $extraPublicSymbols) {\n"
        << "        $isoArgs += @(\"--public-symbol\", $sym)\n"
        << "    }\n"
        << "    $pyArgs = @($pythonInfo.Prefix) + $isoArgs\n"
        << "    & $pythonInfo.Exe @pyArgs\n"
        << "    if ($LASTEXITCODE -ne 0) {\n"
        << "        throw \"静态库符号隔离失败 ($Target)；如提示缺少 rust-objcopy，请先运行: rustup component add llvm-tools\"\n"
        << "    }\n\n"
        << "    Write-Host \"构建完成:\"\n"
        << "    if (-not $isLinux) {\n"
        << "        Write-Host \"  FNE : $fnePath\"\n"
        << "    }\n"
        << "    Write-Host \"  LIB : $staticOut\"\n"
        << "} finally {\n"
        << "    Pop-Location\n"
        << "}\n";
    out.close();
}

void WriteRustReadme(const fs::path& root, std::string_view binary_name, std::string_view crate_name,
                     const abi::lib_info& library) {
    constexpr std::string_view arch = sizeof(void*) == 4 ? "x86" : "x64";
    constexpr std::string_view triple =
        sizeof(void*) == 4 ? "i686-pc-windows-msvc" : "x86_64-pc-windows-msvc";

    auto out = OpenOutput(root / L"README.md");
    out << "# " << binary_name << " Rust 支持库工程 (edk-rs)\n\n"
        << "本工程由 `fne-scaffold` 自动生成，使用内嵌 Rust `edk-rs` SDK（位于 `sdk/rust/`），"
        << "支持一套源码同时编译动态支持库 `" << binary_name << ".fne`（仅导出无修饰 `GetNewInf`）、"
        << "静态支持库 `" << binary_name << "_static.lib` 以及 Rust `rlib`。\n\n"
        << "## 目录结构\n\n"
        << "- `Cargo.toml`：独立 Cargo 工作区与包清单（`crate` 名 `" << crate_name
        << "`，`crate-type = [\"cdylib\", \"staticlib\", \"rlib\"]`，含 `static-lib` feature）。\n"
        << "- `sdk/rust/`：随工程打包的离线 `edk-abi` / `edk-macros` / `edk` 源码与 `tools/isolate_staticlib.py` 静态库符号隔离脚本，无需联网下载依赖。\n"
        << "- `src/lib.rs`：通过 `edk::edk_scaffold_library!` 声明库身份（UTF-8）、分类、依赖库与宿主通知。\n"
        << "- `src/commands/`：每条命令一个 `.rs` 文件（共 " << library.m_nCmdCount
        << " 条）；标准签名命令使用强类型 `#[edk::edk_cmd]`，特殊 ABI 协议命令使用 `edk::edk_raw_cmd!`。\n"
        << "- `src/types/`：每个数据类型一个 `.rs` 文件（共 " << library.m_nDataTypeCount
        << " 个），使用 `edk_host_public_props!` / `edk_unit_prop!` / `edk_event2!` / `edk_unit_stubs!` 精简声明。\n"
        << "- `src/constants.rs`：支持库常量表（共 " << library.m_nLibConstCount << " 个），一行一条 `edk_const_*!`。\n"
        << "- `commands.tsv`：命令编号、名称、原符号、生成符号与源码路径对照表。\n"
        << "- `build.rs` / `build.ps1`：一键构建脚本（目标平台 `" << arch << "` / `" << triple << "`，自动对静态库做 Rust 内部符号隔离）。\n\n"
        << "## 构建方式\n\n"
        << "直接运行自带的 PowerShell 脚本（需已安装 Python 3 与 `rustup component add llvm-tools`）：\n\n"
        << "~~~powershell\n"
        << ".\\build.ps1\n"
        << "~~~\n\n"
        << "`build.ps1` 会先构建动态 `" << binary_name << ".fne` 与原始静态库，再调用 `sdk\\rust\\tools\\isolate_staticlib.py` 将 Rust `std`/`core`/`alloc` 等内部符号隔离为库专属前缀，仅保留命令、宿主通知与组件 `GetInterface` 公开符号，避免与 `ert_static.lib` 或其它 Rust 静态支持库链接冲突。\n\n"
        << "如需手动编译原始产物（为目标三元组开启静态 CRT `+crt-static`）：\n\n"
        << "~~~powershell\n"
        << "$env:CARGO_TARGET_" << (sizeof(void*) == 4 ? "I686" : "X86_64")
        << "_PC_WINDOWS_MSVC_RUSTFLAGS = \"-C target-feature=+crt-static\"\n"
        << "cargo rustc --release --target " << triple << " --lib --crate-type cdylib\n"
        << "cargo rustc --release --target " << triple << " --features static-lib --lib --crate-type staticlib\n"
        << "~~~\n\n"
        << "产物将输出至 `out\\" << binary_name << ".fne` 与 `out\\" << binary_name << "_static.lib`。\n\n"
        << "## 开发提示\n\n"
        << "- 在 `src/commands/*.rs` 的 `implement` 函数中补齐业务逻辑；强类型命令直接读写 Rust 参数并返回值，raw 命令使用 `edk::marshal`。\n"
        << "- 实现可视化窗口组件时，将对应 `src/types/*.rs` 中的 `edk::edk_unit_stubs!` 替换为 `edk::edk_unit_interface!`，"
        << "配合 `edk::ui::wrap_hwnd_or_fallback_with_id` 与 `edk::ui::win32::attach_child_reflection` 封装原生 Win32 控件。\n"
        << "- 如需附带工具箱位图资源，创建 `res/library.rc` 后 `build.rs` 会自动调用 `rc.exe` 链接进 `.fne`。\n";
    out.close();
}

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

struct GeneratedType {
    std::string mod_name;
    bool has_text_defaults = false;
    std::string component_export_symbol;
};

struct TextDefaultPatch {
    int index;
    std::string utf8_text;
};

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

void WriteEvent2Entry(std::ostream& out, const char* name, const char* explain,
                      abi::EventState state, abi::data_type_t ret_dt,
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

std::string FormatEventArgMacro(const char* name, const char* explain, abi::EventArgState state,
                                abi::data_type_t dt, const abi::lib_info& library) {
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

GeneratedType WriteOneTypeRs(const fs::path& types_dir, const abi::lib_info& library,
                             std::int32_t type_index, std::string_view rust_stem,
                             std::unordered_set<std::string>& used_mods,
                             std::unordered_set<std::string>& used_export_symbols) {
    const auto& type = library.m_pDataType[type_index];
    const auto language = library.m_nLanguage;
    CheckTable("properties", type.m_nPropertyCount, type.m_pPropertyBegin);
    CheckTable("events", type.m_nEventCount, type.m_pEventBegin);
    CheckTable("elements", type.m_nElementCount, type.m_pElementBegin);

    const std::string_view raw_eg = type.m_szEgName ? std::string_view(type.m_szEgName) : std::string_view{};
    const std::string mod_name = MakeUniqueModName(raw_eg, "type_", type_index, used_mods);

    auto out = OpenOutput(types_dir / fs::path(mod_name + ".rs"));
    out << "//! 数据类型 " << type_index << "「" << DisplayText(type.m_szName, language) << "」";
    if (!raw_eg.empty()) out << " (" << DisplayText(type.m_szEgName, language) << ")";
    out << "\n\nuse edk::abi::*;\n\n";

    // Member command index table
    if (type.m_nCmdCount > 0) {
        out << "static CMDS_INDEX: [i32; " << type.m_nCmdCount << "] = [";
        for (int i = 0; i < type.m_nCmdCount; ++i) {
            if (i > 0) out << ", ";
            out << type.m_pnCmdsIndex[i];
        }
        out << "];\n\n";
    }

    // Properties table (collapses standard 8 host slots via edk_host_public_props!)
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

    // Events table (inline args via edk_event2! / edk_event_arg2!; upgrades legacy v1 cleanly)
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

    // Elements table (edk_enum_item! / edk_struct_field! + SyncTable for text defaults)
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

    // Window component interface stub (1 line via edk_unit_stubs!)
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

struct TypesSummary {
    std::vector<GeneratedType> items;
    bool any_text_defaults = false;
    std::vector<std::string> component_export_symbols;
};

TypesSummary WriteTypesDir(const fs::path& root, const abi::lib_info& library,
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

struct GeneratedCommand {
    std::string mod_name;
    bool has_text_defaults = false;
    bool is_typed = false;
};

void WriteTypedCommandRs(std::ostream& out, const abi::cmd_info& cmd,
                         const CommandSymbol& symbol, int owner_type,
                         const TypedCmdSignature& sig, abi::lang language) {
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

    // Preserve exact CommandState & OS bits (edk_cmd auto-ORs RETURN_ARRAY / ALLOW_APPEND_NEW_ARG).
    std::uint16_t raw_state = abi::Raw(cmd.m_wState);
    if (cmd.returns_array()) raw_state &= ~abi::Raw(abi::CommandState::ReturnArray);
    if (cmd.accepts_extra_arguments()) raw_state &= ~abi::Raw(abi::CommandState::AllowAppendNewArg);

    const std::uint16_t os_bits = raw_state & 0xE000u;
    if (os_bits == 0) {
        out << "    os = edk::abi::OsFlag::NONE,\n";
        if (raw_state != 0) {
            out << "    state = " << RustCommandFlags(static_cast<abi::CommandState>(raw_state), "edk::abi::") << ",\n";
        }
    } else if (raw_state != 0x8000u) {
        out << "    state = " << RustCommandFlags(static_cast<abi::CommandState>(raw_state), "edk::abi::") << ",\n";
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

bool WriteRawCommandRs(std::ostream& out, const abi::cmd_info& cmd, const abi::lib_info& library,
                       const CommandSymbol& symbol, int owner_type) {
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

GeneratedCommand WriteOneCommandRs(const fs::path& cmds_dir, std::int32_t index,
                                   const abi::lib_info& library, const CommandSymbol& symbol,
                                   int owner_type, const std::vector<GeneratedType>& types,
                                   std::string_view library_prefix, std::string_view notify_prefix,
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

struct CommandsSummary {
    std::vector<GeneratedCommand> items;
    bool any_text_defaults = false;
};

CommandsSummary WriteCommandsDir(const fs::path& root, const abi::lib_info& library,
                                 const Symbols& symbols, const std::vector<int>& owners,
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

void WriteLibRs(const fs::path& root, const abi::lib_info& library, const Symbols& symbols,
                std::string_view original_deps, const TypesSummary& types,
                const CommandsSummary& commands) {
    constexpr auto unsupported =
        abi::LibState::LibInfo2 | abi::LibState::IdePlugin | abi::LibState::HasSuperTemplate;
    const auto flags = static_cast<abi::LibState>(abi::Raw(library.m_dwState) & ~abi::Raw(unsupported));
    const auto merged_deps = CollectMergedDependentLibs(original_deps, library.m_nLanguage);
    const auto lang = library.m_nLanguage;

    auto out = OpenOutput(root / L"src" / L"lib.rs");
    out << "//! 支持库入口与元数据注册（动态 .fne 与静态 _static.lib 同源编译）。\n\n"
        << "pub mod commands;\n"
        << "pub mod constants;\n"
        << "pub mod types;\n\n"
        << "edk::edk_scaffold_library! {\n"
        << "    notify_name: " << RustStringLiteral(symbols.notify) << ",\n"
        << "    guid: " << RustLit(library.m_szGuid, lang) << ",\n"
        << "    name: " << RustLit(library.m_szName, lang) << ",\n"
        << "    version: (" << library.m_nMajorVersion << ", " << library.m_nMinorVersion
        << ", " << library.m_nBuildNumber << "),\n";

    out << "    rq_sys_ver: (6, 0),\n";

    const auto optField = [&](std::string_view key, const char* raw) {
        const auto s = DecodedStr(raw, lang);
        if (!s.empty()) out << "    " << key << ": " << RustStringLiteral(s) << ",\n";
    };

    optField("explain", library.m_szExplain);
    if (abi::Raw(flags) != abi::os_win) {
        out << "    state: " << RustLibFlags(flags, "edk::abi::") << ",\n";
    }
    optField("author", library.m_szAuthor);
    optField("zip_code", library.m_szZipCode);
    optField("address", library.m_szAddress);
    optField("photo", library.m_szPhoto);
    optField("fax", library.m_szFax);
    optField("email", library.m_szEmail);
    optField("home_page", library.m_szHomePage);
    optField("other", library.m_szOther);

    if (!merged_deps.empty()) {
        out << "    depend_libs: [";
        for (std::size_t i = 0; i < merged_deps.size(); ++i) {
            if (i > 0) out << ", ";
            out << RustStringLiteral(merged_deps[i]);
        }
        out << "],\n";
    }

    if (library.m_szzDependFiles && *library.m_szzDependFiles) {
        const auto dep_files = DecodeText(ReadStringList(library.m_szzDependFiles), lang);
        if (!dep_files.empty()) {
            out << "    depend_files: " << RustStringLiteral(dep_files) << ",\n";
        }
    }

    if (library.m_nCategoryCount > 0) {
        const auto raw_cats = DecodeText(ReadStringList(library.m_szzCategory, library.m_nCategoryCount), lang);
        out << "    categories: (" << library.m_nCategoryCount << ", " << RustStringLiteral(raw_cats) << "),\n";
    }
    if (!commands.items.empty()) {
        out << "    commands: commands::COMMANDS,\n";
        if (commands.any_text_defaults) {
            out << "    init_commands: commands::init_text_defaults,\n";
        }
    }
    if (library.m_nLibConstCount > 0) {
        out << "    constants: constants::CONSTANTS,\n";
    }
    if (!types.items.empty()) {
        out << "    data_types: types::TYPES,\n";
        if (types.any_text_defaults) {
            out << "    init_types: types::init_text_defaults,\n";
        }
    }
    out << "}\n";
    out.close();
}

} // namespace

void WriteRustProject(const fs::path& source,
                      const fs::path& destination,
                      const fs::path& rust_sdk,
                      const abi::lib_info& library,
                      const Symbols& symbols,
                      std::string_view dependencies) {
    StagingDirectory project(destination);
    const auto& root = project.path();

    fs::create_directories(root / L"src");
    CopyDirectorySkippingBuildArtifacts(rust_sdk, root / L"sdk" / L"rust");

    const std::string binary_name = BinaryStem(source);
    const std::string stem = SymbolStem(binary_name);
    const std::string rust_stem = MakeRustIdent(stem, "edk_lib");
    const std::string crate_name = MakeRustCrateName(binary_name);

    std::unordered_set<std::string> used_export_symbols;
    used_export_symbols.insert(symbols.notify);
    for (const auto& cmd : symbols.commands) used_export_symbols.insert(cmd.function);

    const auto owners = ComputeCommandOwners(library);
    const auto types = WriteTypesDir(root, library, rust_stem, used_export_symbols);
    const auto commands = WriteCommandsDir(root, library, symbols, owners, types.items, stem);
    WriteConstantsRs(root, library);
    WriteLibRs(root, library, symbols, dependencies, types, commands);
    WriteCargoToml(root, crate_name, library);
    WriteBuildRs(root);
    WriteBuildPs1(root, binary_name, crate_name, LowerAscii(rust_stem), symbols.notify,
                  types.component_export_symbols);
    WriteRustReadme(root, binary_name, crate_name, library);

    project.Publish();
}

} // namespace fne_scaffold
