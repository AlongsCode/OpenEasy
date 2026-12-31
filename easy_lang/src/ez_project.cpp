#include "easy_lang/ez_project.hpp"
#include "easy_lang/lexer.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/ids.hpp"

#include <yyjson.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace easy_lang {

namespace {

constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS;

std::string_view strip_bom(std::string_view s) noexcept {
    if (s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        return s.substr(3);
    }
    return s;
}

std::string to_lower_ascii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool ends_with_ci(std::string_view s, std::string_view suffix) noexcept {
    if (s.size() < suffix.size()) return false;
    const std::string_view tail = s.substr(s.size() - suffix.size());
    for (size_t i = 0; i < suffix.size(); ++i) {
        char a = tail[i];
        char b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n') {
            s.remove_prefix(1);
        } else if (s.starts_with("　")) {
            s.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!s.empty()) {
        if (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n') {
            s.remove_suffix(1);
        } else if (s.size() >= 3 && s.ends_with("　")) {
            s.remove_suffix(3);
        } else {
            break;
        }
    }
    return s;
}

std::string trim_str(std::string_view s) {
    return std::string(trim_sv(s));
}

std::string normalize_rel_dir(std::string_view raw) {
    raw = trim_sv(raw);
    if (raw.empty()) return {};
    const std::string posix = normalize_posix_path(raw);
    std::string out;
    size_t pos = 0;
    while (pos < posix.size()) {
        size_t sep = posix.find('/', pos);
        if (sep == std::string::npos) sep = posix.size();
        const std::string_view seg = std::string_view(posix).substr(pos, sep - pos);
        if (!seg.empty() && seg != ".") {
            if (!out.empty()) out.push_back('/');
            out.append(seg);
        }
        pos = (sep < posix.size()) ? (sep + 1) : posix.size();
    }
    return out;
}

bool is_same_or_subdir(std::string_view child, std::string_view parent) noexcept {
    if (parent.empty() || child.size() < parent.size()) return false;
    if (!child.starts_with(parent)) return false;
    return child.size() == parent.size() || child[parent.size()] == '/';
}

bool path_is_under_dir(std::string_view rel_path, std::string_view dir) noexcept {
    return !dir.empty() && rel_path.size() > dir.size() &&
           rel_path.starts_with(dir) && rel_path[dir.size()] == '/';
}

std::vector<std::pair<std::string, std::filesystem::path>> list_eproj_files_in_dir(
    const std::filesystem::path& dir) {
    std::vector<std::pair<std::string, std::filesystem::path>> out;
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec) || ec) {
        return out;
    }
    std::filesystem::directory_iterator it(
        dir, std::filesystem::directory_options::skip_permission_denied, ec);
    std::filesystem::directory_iterator end;
    if (ec) return out;
    for (; it != end; it.increment(ec)) {
        if (ec) {
            ec.clear();
            continue;
        }
        const auto& entry = *it;
        std::error_code entry_ec;
        if (!entry.is_regular_file(entry_ec) || entry_ec) continue;
        if (!is_eproj_path(entry.path())) continue;
        out.emplace_back(fs_path_to_utf8(entry.path().filename()), entry.path());
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.first < b.first;
    });
    return out;
}

bool read_text_file(const std::filesystem::path& path, std::string& out, std::string* error) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (error) *error = "无法读取文件: " + fs_path_to_utf8(path);
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    if (!ifs.good() && !ifs.eof()) {
        if (error) *error = "读取文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    out = oss.str();
    return true;
}

bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error) {
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            if (error) *error = "无法创建目录: " + fs_path_to_utf8(path.parent_path());
            return false;
        }
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        if (error) *error = "无法写入文件: " + fs_path_to_utf8(path);
        return false;
    }
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    if (!ofs.good()) {
        if (error) *error = "写入文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

std::string get_str(yyjson_val* obj, const char* key, std::string_view def = {}) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return std::string(def);
    const char* s = yyjson_get_str(v);
    return s ? std::string(s, yyjson_get_len(v)) : std::string(def);
}

uint32_t get_u32(yyjson_val* obj, const char* key, uint32_t def = 0) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_uint(v)) return static_cast<uint32_t>(yyjson_get_uint(v));
    if (yyjson_is_sint(v)) {
        const int64_t x = yyjson_get_sint(v);
        return x >= 0 ? static_cast<uint32_t>(x) : def;
    }
    return def;
}

int32_t get_i32(yyjson_val* obj, const char* key, int32_t def = 0) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_sint(v)) return static_cast<int32_t>(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return static_cast<int32_t>(yyjson_get_uint(v));
    return def;
}

bool get_bool(yyjson_val* obj, const char* key, bool def = false) noexcept {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_bool(v)) return def;
    return yyjson_get_bool(v);
}

std::string serialize_mut_doc(yyjson_mut_doc* doc, bool pretty) {
    const yyjson_write_flag flags = pretty ? YYJSON_WRITE_PRETTY_TWO_SPACES : YYJSON_WRITE_NOFLAG;
    size_t len = 0;
    char* raw = yyjson_mut_write(doc, flags, &len);
    std::string out;
    if (raw) {
        out.assign(raw, len);
        std::free(raw);
    }
    if (pretty && !out.empty() && out.back() != '\n') out.push_back('\n');
    return out;
}

bool parse_version_string(std::string_view s, EzVersion& out) noexcept {
    EzVersion v{0, 0, 0, 0};
    uint32_t* parts[4] = {&v.major, &v.minor, &v.build, &v.revision};
    size_t idx = 0;
    size_t pos = 0;
    while (pos < s.size() && idx < 4) {
        size_t dot = s.find('.', pos);
        if (dot == std::string_view::npos) dot = s.size();
        const std::string_view seg = s.substr(pos, dot - pos);
        if (seg.empty()) return false;
        uint32_t num = 0;
        const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), num, 10);
        if (res.ec != std::errc{} || res.ptr != seg.data() + seg.size()) return false;
        *parts[idx++] = num;
        pos = (dot < s.size()) ? (dot + 1) : s.size();
    }
    if (idx == 0) return false;
    out = v;
    return true;
}

// Built-in E-Language Type Mapping

uint32_t builtin_type_from_name(std::string_view name) noexcept {
    using SDT = edk::abi::SystemDataType;
    if (name == "字节型")       return edk::abi::Raw(SDT::Byte);
    if (name == "短整数型")     return edk::abi::Raw(SDT::Short);
    if (name == "整数型")       return edk::abi::Raw(SDT::Int);
    if (name == "长整数型")     return edk::abi::Raw(SDT::Int64);
    if (name == "小数型")       return edk::abi::Raw(SDT::Float);
    if (name == "双精度小数型") return edk::abi::Raw(SDT::Double);
    if (name == "逻辑型")       return edk::abi::Raw(SDT::Bool);
    if (name == "日期时间型")   return edk::abi::Raw(SDT::DateTime);
    if (name == "子程序指针")   return edk::abi::Raw(SDT::SubPtr);
    if (name == "文本型")       return edk::abi::Raw(SDT::Text);
    if (name == "字节集")       return edk::abi::Raw(SDT::Bin);
    if (name == "通用型")       return edk::abi::Raw(SDT::All);
    if (name == "条件语句型")   return edk::abi::Raw(SDT::Statement);
    if (name == "短正整数型")   return edk::abi::Raw(SDT::UInt16);
    if (name == "正整数型")     return edk::abi::Raw(SDT::UInt32);
    if (name == "长正整数型")   return edk::abi::Raw(SDT::UInt64);
    if (name == "平台整数型")   return edk::abi::Raw(SDT::PlatformInt);
    if (name == "平台正整数型") return edk::abi::Raw(SDT::PlatformUInt);
    return 0u;
}

std::string type_name_from_id(uint32_t type_id, const eobjparse::Project& proj) {
    if (type_id == 0u) return {};
    using SDT = edk::abi::SystemDataType;
    switch (static_cast<SDT>(type_id)) {
        case SDT::Byte:         return "字节型";
        case SDT::Short:        return "短整数型";
        case SDT::Int:          return "整数型";
        case SDT::Int64:        return "长整数型";
        case SDT::Float:        return "小数型";
        case SDT::Double:       return "双精度小数型";
        case SDT::Bool:         return "逻辑型";
        case SDT::DateTime:     return "日期时间型";
        case SDT::SubPtr:       return "子程序指针";
        case SDT::Text:         return "文本型";
        case SDT::Bin:          return "字节集";
        case SDT::All:          return "通用型";
        case SDT::Statement:    return "条件语句型";
        case SDT::UInt16:       return "短正整数型";
        case SDT::UInt32:       return "正整数型";
        case SDT::UInt64:       return "长正整数型";
        case SDT::PlatformInt:  return "平台整数型";
        case SDT::PlatformUInt: return "平台正整数型";
        default: break;
    }
    for (const auto& dt : proj.program.dataTypes) {
        if (dt.id == type_id) return dt.name;
    }
    for (const auto& a : proj.program.assemblies) {
        if (a.id == type_id) return a.name;
    }
    return "整数型";
}

// Declaration Line Parsing Helpers

bool starts_with_directive(std::string_view line, std::string_view kw) noexcept {
    if (!line.starts_with(kw)) return false;
    line.remove_prefix(kw.size());
    return line.empty() || line.front() == ' ' || line.front() == '\t' ||
           line.front() == ',' || line.starts_with("，") || line.starts_with("　");
}

std::vector<std::string> split_decl_columns(std::string_view text, size_t max_fields) {
    std::vector<std::string> out;
    while (out.size() + 1 < max_fields) {
        size_t comma = std::string_view::npos;
        size_t comma_len = 1;
        bool in_ascii = false;
        int cn_depth = 0;
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '"' && cn_depth == 0) {
                in_ascii = !in_ascii;
            } else if (!in_ascii && text.substr(i).starts_with("“")) {
                ++cn_depth;
                i += 2;
            } else if (!in_ascii && cn_depth > 0 && text.substr(i).starts_with("”")) {
                --cn_depth;
                i += 2;
            } else if (!in_ascii && cn_depth == 0 && text[i] == ',') {
                comma = i;
                comma_len = 1;
                break;
            } else if (!in_ascii && cn_depth == 0 && text.substr(i).starts_with("，")) {
                comma = i;
                comma_len = 3;
                break;
            }
        }
        if (comma == std::string_view::npos) break;
        out.push_back(trim_str(text.substr(0, comma)));
        text.remove_prefix(comma + comma_len);
    }
    out.push_back(trim_str(text));
    return out;
}

void parse_array_bounds_spec(std::string_view text, eobjparse::sections::Variable& v) {
    v.arrayBounds.clear();
    v.dimensions = 0u;
    text = trim_sv(text);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        text = trim_sv(text.substr(1, text.size() - 2));
    } else if (text.size() >= 6 && text.starts_with("“") && text.ends_with("”")) {
        text = trim_sv(text.substr(3, text.size() - 6));
    }
    if (text.empty()) return;

    std::string norm;
    for (size_t i = 0; i < text.size(); ) {
        if (text.substr(i).starts_with("，")) {
            norm.push_back(',');
            i += 3;
        } else {
            norm.push_back(text[i++]);
        }
    }

    size_t pos = 0;
    while (pos < norm.size()) {
        size_t comma = norm.find(',', pos);
        if (comma == std::string::npos) comma = norm.size();
        const std::string_view seg = trim_sv(std::string_view(norm).substr(pos, comma - pos));
        if (!seg.empty()) {
            uint32_t bound = 0;
            const auto res = std::from_chars(seg.data(), seg.data() + seg.size(), bound, 10);
            if (res.ec == std::errc{} && res.ptr == seg.data() + seg.size()) {
                v.arrayBounds.push_back(bound);
            }
        }
        pos = (comma < norm.size()) ? (comma + 1) : norm.size();
    }
    v.dimensions = static_cast<uint8_t>(std::min<size_t>(v.arrayBounds.size(), 127u));
}

std::string format_array_bounds_spec(const eobjparse::sections::Variable& v) {
    if (v.arrayBounds.empty()) return {};
    std::string out = "\"";
    for (size_t i = 0; i < v.arrayBounds.size(); ++i) {
        if (i > 0) out += ",";
        out += std::to_string(v.arrayBounds[i]);
    }
    out += "\"";
    return out;
}

eobjparse::sections::ConstantValue parse_constant_literal(std::string_view raw,
                                                          edk::ids::ResourceKind rkind) {
    eobjparse::sections::ConstantValue cv;
    raw = trim_sv(raw);
    if (rkind == edk::ids::ResourceKind::Picture || rkind == edk::ids::ResourceKind::Sound) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
            cv.text = std::string(raw.substr(1, raw.size() - 2));
        } else if (raw.size() >= 6 && raw.starts_with("“") && raw.ends_with("”")) {
            cv.text = std::string(raw.substr(3, raw.size() - 6));
        } else {
            cv.text = std::string(raw);
        }
        return cv;
    }
    if (raw.empty()) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Empty;
        return cv;
    }
    if (raw == "真" || raw == "true") {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Boolean;
        cv.booleanRaw = 1;
        return cv;
    }
    if (raw == "假" || raw == "false") {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Boolean;
        cv.booleanRaw = 0;
        return cv;
    }
    if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = std::string(raw.substr(1, raw.size() - 2));
        return cv;
    }
    if (raw.size() >= 6 && raw.starts_with("“") && raw.ends_with("”")) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = std::string(raw.substr(3, raw.size() - 6));
        return cv;
    }
    if (raw.size() >= 2 && raw.front() == '[' && raw.back() == ']') {
        double serial = 0.0;
        if (parse_ole_datetime(raw.substr(1, raw.size() - 2), serial)) {
            cv.kind = eobjparse::sections::ConstantValue::Kind::DateTime;
            cv.dateTime = serial;
            return cv;
        }
    }
    // Try number (integer or floating-point)
    std::string cleaned(raw);
    std::erase(cleaned, '_');
    char* endp = nullptr;
    const double d = std::strtod(cleaned.c_str(), &endp);
    if (endp && *endp == '\0' && !cleaned.empty()) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Number;
        cv.number = d;
        return cv;
    }
    cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
    cv.text = std::string(raw);
    return cv;
}

std::string format_constant_literal(const eobjparse::sections::ConstantValue& cv) {
    using Kind = eobjparse::sections::ConstantValue::Kind;
    switch (cv.kind) {
        case Kind::Boolean:
            return cv.booleanRaw != 0 ? "真" : "假";
        case Kind::Number: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.number;
            return oss.str();
        }
        case Kind::UInt64:
            return std::to_string(cv.uint64Value);
        case Kind::Text:
            return "“" + cv.text + "”";
        case Kind::DateTime: {
            std::ostringstream oss;
            oss.precision(15);
            oss << cv.dateTime;
            return oss.str();
        }
        case Kind::Empty:
        case Kind::Raw:
        case Kind::Binary:
        default:
            return {};
    }
}

struct LineInfo {
    uint32_t line_no = 1;
    uint32_t first_col = 1;
    std::string_view trimmed;
};

std::vector<LineInfo> split_source_lines(std::string_view content) {
    content = strip_bom(content);
    std::vector<LineInfo> lines;
    size_t pos = 0;
    uint32_t line_no = 1;
    while (pos <= content.size()) {
        size_t nl = content.find('\n', pos);
        const bool last = (nl == std::string_view::npos);
        if (last) nl = content.size();
        std::string_view raw = content.substr(pos, nl - pos);
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);

        size_t lead = 0;
        while (lead < raw.size()) {
            if (raw[lead] == ' ' || raw[lead] == '\t') ++lead;
            else if (raw.substr(lead).starts_with("　")) lead += 3;
            else break;
        }
        const std::string_view trimmed = trim_sv(raw.substr(lead));
        lines.push_back(LineInfo{line_no, static_cast<uint32_t>(lead) + 1u, trimmed});
        if (last) break;
        pos = nl + 1;
        ++line_no;
    }
    return lines;
}

bool is_comment_line(std::string_view trimmed) noexcept {
    return trimmed.empty() || trimmed.front() == '\'' || trimmed.starts_with("//") ||
           trimmed.starts_with("‘") || trimmed.starts_with("’");
}

void emit_extended_attrs_for(std::ostringstream& out,
                             const eobjparse::sections::ExtendedAttributes& attrs,
                             uint32_t target_id,
                             uint32_t owner_id,
                             std::string_view indent) {
    for (const auto& attr : attrs.entries) {
        if (attr.targetId == target_id && attr.ownerId == owner_id) {
            out << indent << ".属性 @" << attr.name;
            if (!attr.value.empty()) {
                out << ", " << attr.value;
            }
            out << "\n";
        }
    }
}

std::string strip_window_assembly_prefix(std::string_view asm_name) {
    static constexpr std::string_view kPrefix = "窗口程序集_";
    if (asm_name.starts_with(kPrefix) && asm_name.size() > kPrefix.size()) {
        return std::string(asm_name.substr(kPrefix.size()));
    }
    return std::string(asm_name);
}

} // namespace

// 1. Compound Suffix Classification & Path Helpers

EzFileKind classify_ez_file(std::string_view path) noexcept {
    const size_t slash = path.find_last_of("/\\");
    const std::string_view name = (slash == std::string_view::npos) ? path : path.substr(slash + 1);
    if (ends_with_ci(name, ".cls.ez"))    return EzFileKind::Class;
    if (ends_with_ci(name, ".win.ez"))    return EzFileKind::WindowAssembly;
    if (ends_with_ci(name, ".global.ez")) return EzFileKind::Globals;
    if (ends_with_ci(name, ".type.ez"))   return EzFileKind::DataTypes;
    if (ends_with_ci(name, ".const.ez"))  return EzFileKind::Constants;
    if (ends_with_ci(name, ".extern.ez")) return EzFileKind::ExternalLibrary;
    if (ends_with_ci(name, ".ui.ez"))     return EzFileKind::UiDsl;
    if (ends_with_ci(name, ".ui.json"))   return EzFileKind::UiJson;
    if (ends_with_ci(name, ".ez"))        return EzFileKind::Assembly;
    return EzFileKind::Unknown;
}

std::string_view ez_file_kind_name(EzFileKind kind) noexcept {
    switch (kind) {
        case EzFileKind::Unknown:         return "Unknown";
        case EzFileKind::Assembly:        return "Assembly";
        case EzFileKind::Class:           return "Class";
        case EzFileKind::WindowAssembly:  return "WindowAssembly";
        case EzFileKind::Globals:         return "Globals";
        case EzFileKind::DataTypes:       return "DataTypes";
        case EzFileKind::Constants:       return "Constants";
        case EzFileKind::ExternalLibrary: return "ExternalLibrary";
        case EzFileKind::UiDsl:           return "UiDsl";
        case EzFileKind::UiJson:          return "UiJson";
    }
    return "Unknown";
}

std::string ez_file_stem(std::string_view path) {
    const size_t slash = path.find_last_of("/\\");
    std::string_view name = (slash == std::string_view::npos) ? path : path.substr(slash + 1);
    static constexpr std::string_view kSuffixes[] = {
        ".global.ez", ".extern.ez", ".const.ez", ".ui.json",
        ".type.ez", ".cls.ez", ".win.ez", ".ui.ez", ".ez",
    };
    for (const std::string_view suf : kSuffixes) {
        if (ends_with_ci(name, suf)) {
            name.remove_suffix(suf.size());
            return std::string(name);
        }
    }
    const size_t dot = name.rfind('.');
    if (dot != std::string_view::npos) name = name.substr(0, dot);
    return std::string(name);
}

std::filesystem::path utf8_to_fs_path(std::string_view utf8) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string fs_path_to_utf8(const std::filesystem::path& path) {
    const auto u8 = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

// 2. *.eproj Manifest Reader / Writer

std::string EzManifest::effective_source_dir() const {
    const std::string norm = normalize_rel_dir(source_dir);
    return norm.empty() ? std::string("src") : norm;
}

std::string EzManifest::effective_forms_dir() const {
    const std::string norm_forms = normalize_rel_dir(forms_dir);
    if (!norm_forms.empty()) return norm_forms;
    const std::string norm_src = normalize_rel_dir(source_dir);
    if (norm_src.empty()) return std::string("forms");
    return norm_src + "/forms";
}

std::string EzManifest::effective_assets_dir() const {
    const std::string norm_assets = normalize_rel_dir(assets_dir);
    if (!norm_assets.empty()) return norm_assets;
    const std::string norm_src = normalize_rel_dir(source_dir);
    if (norm_src.empty()) return std::string("assets");
    return norm_src + "/assets";
}

bool is_eproj_path(const std::filesystem::path& path) noexcept {
    try {
        const std::string ext = fs_path_to_utf8(path.extension());
        return ext.size() == 6u && ends_with_ci(ext, ".eproj");
    } catch (...) {
        return false;
    }
}

std::filesystem::path find_eproj_in_dir(const std::filesystem::path& dir) {
    const auto candidates = list_eproj_files_in_dir(dir);
    if (candidates.empty()) return {};

    std::filesystem::path name_dir = dir;
    if (!name_dir.empty() && name_dir.filename().empty()) {
        name_dir = name_dir.parent_path();
    }
    std::string dir_name = fs_path_to_utf8(name_dir.filename());
    if (dir_name == "." || dir_name == "..") {
        std::error_code abs_ec;
        std::filesystem::path abs_dir = std::filesystem::weakly_canonical(dir, abs_ec);
        if (!abs_ec && !abs_dir.empty()) {
            if (abs_dir.filename().empty()) abs_dir = abs_dir.parent_path();
            dir_name = fs_path_to_utf8(abs_dir.filename());
        }
    }

    if (!dir_name.empty()) {
        const std::string preferred = dir_name + ".eproj";
        for (const auto& [fname, fpath] : candidates) {
            if (fname == preferred) return fpath;
        }
        const std::string preferred_ci = to_lower_ascii(preferred);
        for (const auto& [fname, fpath] : candidates) {
            if (to_lower_ascii(fname) == preferred_ci) return fpath;
        }
    }
    return candidates.front().second;
}

std::filesystem::path resolve_eproj_manifest(const std::filesystem::path& path) {
    if (path.empty()) return {};
    std::error_code ec;
    if (std::filesystem::is_directory(path, ec) && !ec) {
        return find_eproj_in_dir(path);
    }
    ec.clear();
    if (!std::filesystem::is_regular_file(path, ec) || ec) {
        return {};
    }
    if (is_eproj_path(path)) {
        return path;
    }
    if (classify_ez_file(fs_path_to_utf8(path)) == EzFileKind::Unknown) {
        return {};
    }

    std::filesystem::path work_path = path;
    if (work_path.is_relative()) {
        std::error_code abs_ec;
        const auto abs = std::filesystem::absolute(work_path, abs_ec);
        if (!abs_ec && !abs.empty()) {
            work_path = abs;
        }
    }

    std::filesystem::path cur = work_path.parent_path();
    for (int depth = 0; depth < 4 && !cur.empty(); ++depth) {
        const auto eprojs = list_eproj_files_in_dir(cur);
        if (!eprojs.empty()) {
            std::error_code rel_ec;
            const auto rel = std::filesystem::relative(work_path, cur, rel_ec);
            const std::string rel_utf8 =
                (!rel_ec && !rel.empty()) ? normalize_posix_path(fs_path_to_utf8(rel)) : std::string{};

            std::filesystem::path forms_match;
            if (!rel_utf8.empty()) {
                for (const auto& [fname, eproj_path] : eprojs) {
                    (void)fname;
                    EzManifest cand_m;
                    if (!load_ez_manifest_file(eproj_path, cand_m)) continue;
                    if (path_is_under_dir(rel_utf8, cand_m.effective_source_dir())) {
                        return eproj_path;
                    }
                    if (forms_match.empty() &&
                        path_is_under_dir(rel_utf8, cand_m.effective_forms_dir())) {
                        forms_match = eproj_path;
                    }
                }
            }
            if (!forms_match.empty()) {
                return forms_match;
            }
            if (eprojs.size() == 1u) {
                return eprojs.front().second;
            }
        }
        const std::filesystem::path parent = cur.parent_path();
        if (parent == cur) break;
        cur = parent;
    }
    return {};
}

std::filesystem::path workspace_file_for_eproj(const std::filesystem::path& manifest_path) {
    const std::filesystem::path parent = manifest_path.parent_path();
    const std::string stem = fs_path_to_utf8(manifest_path.stem());
    const std::string filename =
        stem.empty() ? std::string("workspace.json") : (stem + ".workspace.json");
    return parent / ".easy" / utf8_to_fs_path(filename);
}

std::string default_eproj_filename(std::string_view project_name) {
    const size_t nul = project_name.find('\0');
    if (nul != std::string_view::npos) {
        project_name = project_name.substr(0, nul);
    }
    project_name = trim_sv(project_name);
    if (ends_with_ci(project_name, ".eproj")) {
        project_name.remove_suffix(6);
        project_name = trim_sv(project_name);
    }
    std::string stem;
    stem.reserve(project_name.size());
    for (const char ch : project_name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            stem.push_back('_');
        } else {
            stem.push_back(ch);
        }
    }
    while (!stem.empty() && (stem.front() == ' ' || stem.front() == '\t')) {
        stem.erase(stem.begin());
    }
    while (!stem.empty() && (stem.back() == ' ' || stem.back() == '\t' || stem.back() == '.')) {
        stem.pop_back();
    }
    if (stem.empty()) stem = "project";
    return stem + ".eproj";
}

std::string_view compile_target_to_string(eobjparse::sections::CompileTarget target) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    switch (target) {
        case CT::UniversalApp:     return "UniversalApp";
        case CT::WindowsForm:      return "WinForm";
        case CT::WindowsConsole:   return "WinConsole";
        case CT::WindowsDll:       return "WinDll";
        case CT::WindowsModule:    return "WinModule";
        case CT::LinuxConsole:     return "LinuxConsole";
        case CT::LinuxModule:      return "LinuxModule";
        case CT::AndroidNativeApp: return "AndroidApp";
        case CT::HarmonyNativeApp: return "HarmonyApp";
    }
    return "UniversalApp";
}

std::optional<eobjparse::sections::CompileTarget> compile_target_from_string(std::string_view s) noexcept {
    using CT = eobjparse::sections::CompileTarget;
    if (s == "UniversalApp")                                     return CT::UniversalApp;
    if (s == "WinForm" || s == "WindowsForm")                    return CT::WindowsForm;
    if (s == "WinConsole" || s == "WindowsConsole")              return CT::WindowsConsole;
    if (s == "WinDll" || s == "WindowsDll")                      return CT::WindowsDll;
    if (s == "WinModule" || s == "WindowsModule")                return CT::WindowsModule;
    if (s == "LinuxConsole")                                     return CT::LinuxConsole;
    if (s == "LinuxModule")                                      return CT::LinuxModule;
    if (s == "AndroidApp" || s == "AndroidNativeApp" || s == "MobileApp") return CT::AndroidNativeApp;
    if (s == "HarmonyApp" || s == "HarmonyNativeApp")            return CT::HarmonyNativeApp;
    return std::nullopt;
}

bool parse_ez_manifest(std::string_view jsonc_utf8, EzManifest& out, std::string* error) {
    const std::string_view clean = strip_bom(jsonc_utf8);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("工程清单 (.eproj) 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 根节点必须是对象";
        return false;
    }

    EzManifest m;
    m.standard = get_str(root, "standard");
    if (m.standard != "e26") {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 缺少或不支持的 standard 字段（必须为 \"e26\"）";
        return false;
    }
    m.name = get_str(root, "name");
    if (m.name.empty()) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 缺少必填字段 \"name\"";
        return false;
    }

    const std::string target_str = get_str(root, "target");
    const auto target_opt = compile_target_from_string(target_str);
    if (!target_opt.has_value()) {
        yyjson_doc_free(doc);
        if (error) *error = "工程清单 (.eproj) 包含无效的 target: \"" + target_str + "\"";
        return false;
    }
    m.target = *target_opt;

    auto parse_opt_dir = [&](const char* key, std::string& dst) -> bool {
        yyjson_val* v = yyjson_obj_get(root, key);
        if (!v || yyjson_is_null(v)) return true;
        if (!yyjson_is_str(v)) {
            if (error) {
                *error = std::string("工程清单 (.eproj) 字段 \"") + key + "\" 必须是字符串";
            }
            return false;
        }
        const std::string_view raw = trim_sv(std::string_view(yyjson_get_str(v), yyjson_get_len(v)));
        if (raw.empty()) {
            dst.clear();
            return true;
        }
        if (!is_safe_project_rel_path(raw)) {
            if (error) {
                *error = std::string("工程清单 (.eproj) 包含不安全的目录路径 \"") + key + "\": \"" +
                         std::string(raw) + "\"";
            }
            return false;
        }
        dst = normalize_rel_dir(raw);
        return true;
    };
    if (!parse_opt_dir("sourceDir", m.source_dir) ||
        !parse_opt_dir("formsDir", m.forms_dir) ||
        !parse_opt_dir("assetsDir", m.assets_dir)) {
        yyjson_doc_free(doc);
        return false;
    }

    if (yyjson_val* ver = yyjson_obj_get(root, "version")) {
        if (yyjson_is_str(ver)) {
            parse_version_string(std::string_view(yyjson_get_str(ver), yyjson_get_len(ver)), m.version);
        } else if (yyjson_is_obj(ver)) {
            m.version.major = get_u32(ver, "major", 1);
            m.version.minor = get_u32(ver, "minor", 0);
            m.version.build = get_u32(ver, "build", 0);
            m.version.revision = get_u32(ver, "revision", 0);
        }
    }

    if (yyjson_val* entry = yyjson_obj_get(root, "entry")) {
        if (yyjson_is_str(entry)) {
            const std::string e(yyjson_get_str(entry), yyjson_get_len(entry));
            if (e == "_启动子程序" || e.starts_with("_")) {
                m.entry.subprogram = e;
            } else {
                m.entry.window = e;
            }
        } else if (yyjson_is_obj(entry)) {
            m.entry.window = get_str(entry, "window");
            m.entry.subprogram = get_str(entry, "subprogram");
        }
    }

    if (yyjson_val* libs = yyjson_obj_get(root, "libraries"); libs && yyjson_is_arr(libs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(libs, idx, max, item) {
            EzLibraryRef ref;
            if (yyjson_is_str(item)) {
                ref.stem.assign(yyjson_get_str(item), yyjson_get_len(item));
            } else if (yyjson_is_obj(item)) {
                ref.stem = get_str(item, "stem");
                ref.guid = get_str(item, "guid");
                ref.min_version = get_str(item, "minVersion");
                ref.optional = get_bool(item, "optional", false);
            }
            if (!ref.stem.empty()) m.libraries.push_back(std::move(ref));
        }
    }

    if (yyjson_val* conds = yyjson_obj_get(root, "conditions"); conds && yyjson_is_obj(conds)) {
        m.conditions.active = get_str(conds, "active");
        if (yyjson_val* profs = yyjson_obj_get(conds, "profiles"); profs && yyjson_is_obj(profs)) {
            size_t idx = 0, max = 0;
            yyjson_val* k = nullptr;
            yyjson_val* v = nullptr;
            yyjson_obj_foreach(profs, idx, max, k, v) {
                if (!yyjson_is_str(k) || !yyjson_is_arr(v)) continue;
                EzConditionProfile p;
                p.label.assign(yyjson_get_str(k), yyjson_get_len(k));
                size_t mi = 0, mmax = 0;
                yyjson_val* mval = nullptr;
                yyjson_arr_foreach(v, mi, mmax, mval) {
                    if (yyjson_is_str(mval)) {
                        p.macros.emplace_back(yyjson_get_str(mval), yyjson_get_len(mval));
                    }
                }
                m.conditions.profiles.push_back(std::move(p));
            }
        }
    }

    if (yyjson_val* mods = yyjson_obj_get(root, "modules"); mods && yyjson_is_arr(mods)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(mods, idx, max, item) {
            EzModuleRef mod;
            if (yyjson_is_str(item)) {
                mod.path = normalize_posix_path(std::string_view(yyjson_get_str(item), yyjson_get_len(item)));
            } else if (yyjson_is_obj(item)) {
                mod.path = normalize_posix_path(get_str(item, "path"));
                mod.alias = get_str(item, "alias");
                mod.optional = get_bool(item, "optional", false);
                mod.re_export = get_bool(item, "reExport", get_bool(item, "continuePublic", false));
            }
            if (!mod.path.empty()) m.modules.push_back(std::move(mod));
        }
    }

    if (yyjson_val* srcs = yyjson_obj_get(root, "sources"); srcs && yyjson_is_arr(srcs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(srcs, idx, max, item) {
            if (yyjson_is_str(item)) {
                m.sources.push_back(normalize_posix_path(std::string_view(yyjson_get_str(item), yyjson_get_len(item))));
            }
        }
    }

    if (yyjson_val* meta = yyjson_obj_get(root, "metadata"); meta && yyjson_is_obj(meta)) {
        m.metadata.author = get_str(meta, "author");
        m.metadata.email = get_str(meta, "email");
        m.metadata.homepage = get_str(meta, "homepage");
        m.metadata.copyright = get_str(meta, "copyright");
        m.metadata.description = get_str(meta, "description");
        m.metadata.remark = get_str(meta, "remark");
        m.metadata.icon = get_str(meta, "icon");
        m.metadata.debug_args = get_str(meta, "debugArgs");
    }

    if (yyjson_val* bld = yyjson_obj_get(root, "build"); bld && yyjson_is_obj(bld)) {
        m.build.default_arch = get_str(bld, "defaultArch");
        m.build.link = get_str(bld, "link");
        if (yyjson_val* cb = yyjson_obj_get(bld, "checkBounds"); cb && yyjson_is_bool(cb)) {
            m.build.check_bounds = yyjson_get_bool(cb);
        }
    }

    yyjson_doc_free(doc);
    out = std::move(m);
    return true;
}

std::string write_ez_manifest(const EzManifest& m, bool pretty) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    const std::string std_str = m.standard.empty() ? "e26" : m.standard;
    yyjson_mut_obj_add_strncpy(doc, root, "standard", std_str.data(), std_str.size());
    yyjson_mut_obj_add_strncpy(doc, root, "name", m.name.data(), m.name.size());
    const std::string_view target_sv = compile_target_to_string(m.target);
    yyjson_mut_obj_add_strncpy(doc, root, "target", target_sv.data(), target_sv.size());

    if (const std::string src_dir = normalize_rel_dir(m.source_dir); !src_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "sourceDir", src_dir.data(), src_dir.size());
    }
    if (const std::string forms_dir = normalize_rel_dir(m.forms_dir); !forms_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "formsDir", forms_dir.data(), forms_dir.size());
    }
    if (const std::string assets_dir = normalize_rel_dir(m.assets_dir); !assets_dir.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "assetsDir", assets_dir.data(), assets_dir.size());
    }

    yyjson_mut_val* ver = yyjson_mut_obj(doc);
    yyjson_mut_obj_add_uint(doc, ver, "major", m.version.major);
    yyjson_mut_obj_add_uint(doc, ver, "minor", m.version.minor);
    yyjson_mut_obj_add_uint(doc, ver, "build", m.version.build);
    yyjson_mut_obj_add_uint(doc, ver, "revision", m.version.revision);
    yyjson_mut_obj_add_val(doc, root, "version", ver);

    if (!m.entry.empty()) {
        yyjson_mut_val* entry = yyjson_mut_obj(doc);
        if (!m.entry.window.empty()) {
            yyjson_mut_obj_add_strncpy(doc, entry, "window", m.entry.window.data(), m.entry.window.size());
        }
        if (!m.entry.subprogram.empty()) {
            yyjson_mut_obj_add_strncpy(doc, entry, "subprogram", m.entry.subprogram.data(), m.entry.subprogram.size());
        }
        yyjson_mut_obj_add_val(doc, root, "entry", entry);
    }

    yyjson_mut_val* libs = yyjson_mut_arr(doc);
    for (const auto& lib : m.libraries) {
        if (lib.guid.empty() && lib.min_version.empty() && !lib.optional) {
            yyjson_mut_arr_add_strncpy(doc, libs, lib.stem.data(), lib.stem.size());
        } else {
            yyjson_mut_val* obj = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strncpy(doc, obj, "stem", lib.stem.data(), lib.stem.size());
            if (!lib.guid.empty()) {
                yyjson_mut_obj_add_strncpy(doc, obj, "guid", lib.guid.data(), lib.guid.size());
            }
            if (!lib.min_version.empty()) {
                yyjson_mut_obj_add_strncpy(doc, obj, "minVersion", lib.min_version.data(), lib.min_version.size());
            }
            if (lib.optional) {
                yyjson_mut_obj_add_bool(doc, obj, "optional", true);
            }
            yyjson_mut_arr_append(libs, obj);
        }
    }
    yyjson_mut_obj_add_val(doc, root, "libraries", libs);

    if (!m.conditions.empty()) {
        yyjson_mut_val* conds = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, conds, "active", m.conditions.active.data(), m.conditions.active.size());
        yyjson_mut_val* profs = yyjson_mut_obj(doc);
        for (const auto& p : m.conditions.profiles) {
            yyjson_mut_val* arr = yyjson_mut_arr(doc);
            for (const auto& mac : p.macros) {
                yyjson_mut_arr_add_strncpy(doc, arr, mac.data(), mac.size());
            }
            yyjson_mut_val* pk = yyjson_mut_strncpy(doc, p.label.data(), p.label.size());
            yyjson_mut_obj_add(profs, pk, arr);
        }
        yyjson_mut_obj_add_val(doc, conds, "profiles", profs);
        yyjson_mut_obj_add_val(doc, root, "conditions", conds);
    }

    if (!m.modules.empty()) {
        yyjson_mut_val* mods = yyjson_mut_arr(doc);
        for (const auto& mod : m.modules) {
            if (mod.alias.empty() && !mod.optional && !mod.re_export) {
                yyjson_mut_arr_add_strncpy(doc, mods, mod.path.data(), mod.path.size());
            } else {
                yyjson_mut_val* obj = yyjson_mut_obj(doc);
                yyjson_mut_obj_add_strncpy(doc, obj, "path", mod.path.data(), mod.path.size());
                if (!mod.alias.empty()) {
                    yyjson_mut_obj_add_strncpy(doc, obj, "alias", mod.alias.data(), mod.alias.size());
                }
                if (mod.optional) {
                    yyjson_mut_obj_add_bool(doc, obj, "optional", true);
                }
                if (mod.re_export) {
                    yyjson_mut_obj_add_bool(doc, obj, "reExport", true);
                }
                yyjson_mut_arr_append(mods, obj);
            }
        }
        yyjson_mut_obj_add_val(doc, root, "modules", mods);
    }

    if (!m.sources.empty()) {
        yyjson_mut_val* srcs = yyjson_mut_arr(doc);
        for (const auto& s : m.sources) {
            yyjson_mut_arr_add_strncpy(doc, srcs, s.data(), s.size());
        }
        yyjson_mut_obj_add_val(doc, root, "sources", srcs);
    }

    if (!m.metadata.empty()) {
        yyjson_mut_val* meta = yyjson_mut_obj(doc);
        auto add_opt = [&](const char* k, const std::string& v) {
            if (!v.empty()) yyjson_mut_obj_add_strncpy(doc, meta, k, v.data(), v.size());
        };
        add_opt("author", m.metadata.author);
        add_opt("email", m.metadata.email);
        add_opt("homepage", m.metadata.homepage);
        add_opt("copyright", m.metadata.copyright);
        add_opt("description", m.metadata.description);
        add_opt("remark", m.metadata.remark);
        add_opt("icon", m.metadata.icon);
        add_opt("debugArgs", m.metadata.debug_args);
        yyjson_mut_obj_add_val(doc, root, "metadata", meta);
    }

    if (!m.build.empty()) {
        yyjson_mut_val* bld = yyjson_mut_obj(doc);
        if (!m.build.default_arch.empty()) {
            yyjson_mut_obj_add_strncpy(doc, bld, "defaultArch",
                                       m.build.default_arch.data(), m.build.default_arch.size());
        }
        if (!m.build.link.empty()) {
            yyjson_mut_obj_add_strncpy(doc, bld, "link", m.build.link.data(), m.build.link.size());
        }
        if (m.build.check_bounds.has_value()) {
            yyjson_mut_obj_add_bool(doc, bld, "checkBounds", *m.build.check_bounds);
        }
        yyjson_mut_obj_add_val(doc, root, "build", bld);
    }

    std::string out = serialize_mut_doc(doc, pretty);
    yyjson_mut_doc_free(doc);
    return out;
}

bool load_ez_manifest_file(const std::filesystem::path& path, EzManifest& out, std::string* error) {
    std::string raw;
    if (!read_text_file(path, raw, error)) return false;
    return parse_ez_manifest(raw, out, error);
}

bool save_ez_manifest_file(const std::filesystem::path& path, const EzManifest& manifest, std::string* error) {
    return write_text_file(path, write_ez_manifest(manifest, true), error);
}

// 3. .easy/<stem>.workspace.json Reader / Writer

bool parse_ez_workspace_state(std::string_view jsonc_utf8, EzWorkspaceState& out, std::string* error) {
    const std::string_view clean = strip_bom(jsonc_utf8);
    yyjson_read_err err{};
    yyjson_doc* doc = yyjson_read_opts(
        const_cast<char*>(clean.data()), clean.size(), kJsoncReadFlags, nullptr, &err);
    if (!doc) {
        if (error) {
            *error = std::string("workspace.json 解析失败 (byte ") + std::to_string(err.pos) + "): " +
                     (err.msg ? err.msg : "unknown error");
        }
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    if (!root || !yyjson_is_obj(root)) {
        yyjson_doc_free(doc);
        if (error) *error = "workspace.json 根节点必须是对象";
        return false;
    }

    EzWorkspaceState ws;
    ws.version = get_u32(root, "version", 1);

    if (yyjson_val* tabs = yyjson_obj_get(root, "openTabs"); tabs && yyjson_is_arr(tabs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(tabs, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            EzOpenTab tab;
            tab.file = normalize_posix_path(get_str(item, "file"));
            tab.kind = get_str(item, "kind", "code");
            tab.pinned = get_bool(item, "pinned", false);
            if (!tab.file.empty()) ws.open_tabs.push_back(std::move(tab));
        }
    }

    ws.active_tab = normalize_posix_path(get_str(root, "activeTab"));

    // Accept both "cursors" (canonical) and "editors" (compatible alias).
    yyjson_val* curs = yyjson_obj_get(root, "cursors");
    if (!curs) curs = yyjson_obj_get(root, "editors");
    if (curs && yyjson_is_obj(curs)) {
        size_t idx = 0, max = 0;
        yyjson_val* k = nullptr;
        yyjson_val* v = nullptr;
        yyjson_obj_foreach(curs, idx, max, k, v) {
            if (!yyjson_is_str(k) || !yyjson_is_obj(v)) continue;
            const std::string file = normalize_posix_path(std::string_view(yyjson_get_str(k), yyjson_get_len(k)));
            EzEditorCursor c;
            c.line = get_u32(v, "line", 1);
            c.col = get_u32(v, "col", 1);
            c.scroll_y = get_i32(v, "scrollY", 0);
            if (yyjson_val* folded = yyjson_obj_get(v, "foldedSubs"); folded && yyjson_is_arr(folded)) {
                size_t fi = 0, fmax = 0;
                yyjson_val* fn = nullptr;
                yyjson_arr_foreach(folded, fi, fmax, fn) {
                    if (yyjson_is_str(fn)) {
                        c.folded_subs.emplace_back(yyjson_get_str(fn), yyjson_get_len(fn));
                    }
                }
            }
            ws.cursors[file] = std::move(c);
        }
    }

    if (yyjson_val* bps = yyjson_obj_get(root, "breakpoints"); bps && yyjson_is_arr(bps)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(bps, idx, max, item) {
            if (!yyjson_is_obj(item)) continue;
            EzBreakpoint bp;
            bp.file = normalize_posix_path(get_str(item, "file"));
            bp.line = get_u32(item, "line", 1);
            bp.enabled = get_bool(item, "enabled", true);
            bp.condition = get_str(item, "condition");
            bp.hit_count = get_u32(item, "hitCount", 0);
            bp.log_message = get_str(item, "logMessage");
            if (!bp.file.empty()) ws.breakpoints.push_back(std::move(bp));
        }
    }

    if (yyjson_val* watches = yyjson_obj_get(root, "watches"); watches && yyjson_is_arr(watches)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(watches, idx, max, item) {
            if (yyjson_is_str(item)) {
                ws.watches.emplace_back(yyjson_get_str(item), yyjson_get_len(item));
            }
        }
    }

    if (yyjson_val* libs = yyjson_obj_get(root, "ideEnabledLibraries"); libs && yyjson_is_arr(libs)) {
        size_t idx = 0, max = 0;
        yyjson_val* item = nullptr;
        yyjson_arr_foreach(libs, idx, max, item) {
            if (yyjson_is_str(item)) {
                ws.ide_enabled_libraries.emplace_back(yyjson_get_str(item), yyjson_get_len(item));
            }
        }
    }

    ws.active_condition_profile = get_str(root, "activeConditionProfile");

    if (yyjson_val* tgt = yyjson_obj_get(root, "activeBuildTarget"); tgt && yyjson_is_obj(tgt)) {
        ws.active_build_target.present = true;
        ws.active_build_target.os = get_str(tgt, "os");
        ws.active_build_target.arch = get_str(tgt, "arch");
        ws.active_build_target.link = get_str(tgt, "link");
        ws.active_build_target.debug = get_bool(tgt, "debug", true);
    }

    yyjson_doc_free(doc);
    out = std::move(ws);
    return true;
}

std::string write_ez_workspace_state(const EzWorkspaceState& ws, bool pretty) {
    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) return {};
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);

    yyjson_mut_obj_add_uint(doc, root, "version", ws.version);

    yyjson_mut_val* tabs = yyjson_mut_arr(doc);
    for (const auto& t : ws.open_tabs) {
        yyjson_mut_val* obj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, obj, "file", t.file.data(), t.file.size());
        yyjson_mut_obj_add_strncpy(doc, obj, "kind", t.kind.data(), t.kind.size());
        yyjson_mut_obj_add_bool(doc, obj, "pinned", t.pinned);
        yyjson_mut_arr_append(tabs, obj);
    }
    yyjson_mut_obj_add_val(doc, root, "openTabs", tabs);

    yyjson_mut_obj_add_strncpy(doc, root, "activeTab", ws.active_tab.data(), ws.active_tab.size());

    yyjson_mut_val* curs = yyjson_mut_obj(doc);
    for (const auto& [file, c] : ws.cursors) {
        yyjson_mut_val* cobj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_uint(doc, cobj, "line", c.line);
        yyjson_mut_obj_add_uint(doc, cobj, "col", c.col);
        yyjson_mut_obj_add_sint(doc, cobj, "scrollY", c.scroll_y);
        if (!c.folded_subs.empty()) {
            yyjson_mut_val* farr = yyjson_mut_arr(doc);
            for (const auto& s : c.folded_subs) {
                yyjson_mut_arr_add_strncpy(doc, farr, s.data(), s.size());
            }
            yyjson_mut_obj_add_val(doc, cobj, "foldedSubs", farr);
        }
        yyjson_mut_val* fk = yyjson_mut_strncpy(doc, file.data(), file.size());
        yyjson_mut_obj_add(curs, fk, cobj);
    }
    yyjson_mut_obj_add_val(doc, root, "cursors", curs);

    yyjson_mut_val* bps = yyjson_mut_arr(doc);
    for (const auto& bp : ws.breakpoints) {
        yyjson_mut_val* obj = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, obj, "file", bp.file.data(), bp.file.size());
        yyjson_mut_obj_add_uint(doc, obj, "line", bp.line);
        yyjson_mut_obj_add_bool(doc, obj, "enabled", bp.enabled);
        if (!bp.condition.empty()) {
            yyjson_mut_obj_add_strncpy(doc, obj, "condition", bp.condition.data(), bp.condition.size());
        }
        if (bp.hit_count > 0) {
            yyjson_mut_obj_add_uint(doc, obj, "hitCount", bp.hit_count);
        }
        if (!bp.log_message.empty()) {
            yyjson_mut_obj_add_strncpy(doc, obj, "logMessage", bp.log_message.data(), bp.log_message.size());
        }
        yyjson_mut_arr_append(bps, obj);
    }
    yyjson_mut_obj_add_val(doc, root, "breakpoints", bps);

    if (!ws.watches.empty()) {
        yyjson_mut_val* warr = yyjson_mut_arr(doc);
        for (const auto& w : ws.watches) {
            yyjson_mut_arr_add_strncpy(doc, warr, w.data(), w.size());
        }
        yyjson_mut_obj_add_val(doc, root, "watches", warr);
    }

    yyjson_mut_val* ide_libs = yyjson_mut_arr(doc);
    for (const auto& lib : ws.ide_enabled_libraries) {
        yyjson_mut_arr_add_strncpy(doc, ide_libs, lib.data(), lib.size());
    }
    yyjson_mut_obj_add_val(doc, root, "ideEnabledLibraries", ide_libs);

    if (!ws.active_condition_profile.empty()) {
        yyjson_mut_obj_add_strncpy(doc, root, "activeConditionProfile",
                                   ws.active_condition_profile.data(),
                                   ws.active_condition_profile.size());
    }

    if (ws.active_build_target.present) {
        yyjson_mut_val* tgt = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strncpy(doc, tgt, "os", ws.active_build_target.os.data(), ws.active_build_target.os.size());
        yyjson_mut_obj_add_strncpy(doc, tgt, "arch", ws.active_build_target.arch.data(), ws.active_build_target.arch.size());
        yyjson_mut_obj_add_strncpy(doc, tgt, "link", ws.active_build_target.link.data(), ws.active_build_target.link.size());
        yyjson_mut_obj_add_bool(doc, tgt, "debug", ws.active_build_target.debug);
        yyjson_mut_obj_add_val(doc, root, "activeBuildTarget", tgt);
    }

    std::string out = serialize_mut_doc(doc, pretty);
    yyjson_mut_doc_free(doc);
    return out;
}

bool load_ez_workspace_state_file(const std::filesystem::path& path, EzWorkspaceState& out, std::string* error) {
    std::string raw;
    if (!read_text_file(path, raw, error)) return false;
    return parse_ez_workspace_state(raw, out, error);
}

bool save_ez_workspace_state_file(const std::filesystem::path& path, const EzWorkspaceState& state, std::string* error) {
    return write_text_file(path, write_ez_workspace_state(state, true), error);
}

// 4. Deterministic Project Directory Scanner

bool scan_ez_project_dir(const std::filesystem::path& root_dir,
                         EzProjectScan& out,
                         std::string* error,
                         const EzManifest* manifest,
                         const std::filesystem::path& manifest_path) {
    std::error_code ec;
    if (!std::filesystem::exists(root_dir, ec) || !std::filesystem::is_directory(root_dir, ec)) {
        if (error) *error = "工程目录不存在或不是目录: " + fs_path_to_utf8(root_dir);
        return false;
    }

    EzProjectScan scan;
    scan.root_dir = root_dir;

    std::filesystem::path resolved_manifest = manifest_path;
    if (resolved_manifest.empty()) {
        resolved_manifest = find_eproj_in_dir(root_dir);
    } else if (resolved_manifest.is_relative() && !resolved_manifest.has_parent_path()) {
        const auto under_root = root_dir / resolved_manifest;
        std::error_code cand_ec;
        if (std::filesystem::is_regular_file(under_root, cand_ec) && !cand_ec) {
            resolved_manifest = under_root;
        }
    }

    ec.clear();
    const bool manifest_exists =
        !resolved_manifest.empty() && std::filesystem::is_regular_file(resolved_manifest, ec) && !ec;
    if (manifest_exists) {
        scan.has_manifest = true;
        std::error_code rel_ec;
        const auto rel_m = std::filesystem::relative(resolved_manifest, root_dir, rel_ec);
        const std::string rel_m_utf8 =
            (!rel_ec && !rel_m.empty()) ? normalize_posix_path(fs_path_to_utf8(rel_m)) : std::string{};
        if (!rel_m_utf8.empty() && !rel_m_utf8.starts_with("..")) {
            scan.manifest_rel_path = rel_m_utf8;
        } else {
            scan.manifest_rel_path = fs_path_to_utf8(resolved_manifest.filename());
        }
    }

    EzManifest local_manifest;
    const EzManifest* eff_manifest = manifest;
    if (!eff_manifest) {
        if (manifest_exists) {
            std::string load_err;
            if (load_ez_manifest_file(resolved_manifest, local_manifest, &load_err)) {
                eff_manifest = &local_manifest;
            }
        }
        if (!eff_manifest) {
            eff_manifest = &local_manifest;
        }
    }

    if (!resolved_manifest.empty()) {
        const auto ws_path = workspace_file_for_eproj(resolved_manifest);
        ec.clear();
        if (std::filesystem::is_regular_file(ws_path, ec) && !ec) {
            scan.has_workspace = true;
            std::error_code rel_ec;
            const auto rel_ws = std::filesystem::relative(ws_path, root_dir, rel_ec);
            const std::string rel_ws_utf8 =
                (!rel_ec && !rel_ws.empty()) ? normalize_posix_path(fs_path_to_utf8(rel_ws)) : std::string{};
            if (!rel_ws_utf8.empty() && !rel_ws_utf8.starts_with("..")) {
                scan.workspace_rel_path = rel_ws_utf8;
            } else {
                scan.workspace_rel_path = ".easy/" + fs_path_to_utf8(ws_path.filename());
            }
        }
    }
    if (!scan.has_workspace) {
        const auto legacy_ws = root_dir / ".easy" / "workspace.json";
        ec.clear();
        if (std::filesystem::is_regular_file(legacy_ws, ec) && !ec) {
            scan.has_workspace = true;
            scan.workspace_rel_path = ".easy/workspace.json";
        }
    }

    const std::string src_dir = eff_manifest->effective_source_dir();
    const std::string forms_dir = eff_manifest->effective_forms_dir();
    const std::string assets_dir = eff_manifest->effective_assets_dir();

    std::vector<std::string> candidates;
    for (const std::string* d : {&src_dir, &forms_dir, &assets_dir}) {
        if (!d->empty() && is_safe_project_rel_path(*d)) {
            candidates.push_back(*d);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const std::string& a, const std::string& b) {
        if (a.size() != b.size()) return a.size() < b.size();
        return a < b;
    });
    std::vector<std::string> scan_roots;
    for (const auto& cand : candidates) {
        bool covered = false;
        for (const auto& existing : scan_roots) {
            if (is_same_or_subdir(cand, existing)) {
                covered = true;
                break;
            }
        }
        if (!covered) {
            scan_roots.push_back(cand);
        }
    }

    std::unordered_set<std::string> seen_files;
    for (const auto& rel_root : scan_roots) {
        const std::filesystem::path sub_dir = root_dir / utf8_to_fs_path(rel_root);
        ec.clear();
        if (!std::filesystem::exists(sub_dir, ec) || ec ||
            !std::filesystem::is_directory(sub_dir, ec) || ec) {
            continue;
        }

        std::filesystem::recursive_directory_iterator it(
            sub_dir, std::filesystem::directory_options::skip_permission_denied, ec);
        std::filesystem::recursive_directory_iterator end;
        if (ec) {
            if (error) *error = "遍历工程目录失败: " + ec.message();
            return false;
        }

        for (; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            const auto& entry = *it;
            ec.clear();
            if (entry.is_directory(ec) && !ec) {
                const std::string base = fs_path_to_utf8(entry.path().filename());
                if (base == ".easy" || base == ".git" || base == "build" || base.starts_with("build-")) {
                    it.disable_recursion_pending();
                }
                continue;
            }
            ec.clear();
            if (!entry.is_regular_file(ec) || ec) continue;

            ec.clear();
            const auto rel = std::filesystem::relative(entry.path(), root_dir, ec);
            if (ec) {
                ec.clear();
                continue;
            }
            const std::string rel_utf8 = normalize_posix_path(fs_path_to_utf8(rel));
            if (rel_utf8.empty() || !seen_files.insert(rel_utf8).second) {
                continue;
            }

            if (path_is_under_dir(rel_utf8, assets_dir)) {
                scan.asset_files.push_back(rel_utf8);
                continue;
            }

            if (path_is_under_dir(rel_utf8, src_dir) || path_is_under_dir(rel_utf8, forms_dir)) {
                const EzFileKind kind = classify_ez_file(rel_utf8);
                if (kind == EzFileKind::UiDsl || kind == EzFileKind::UiJson) {
                    scan.ui_files.push_back(EzScannedFile{rel_utf8, kind, ez_file_stem(rel_utf8)});
                } else if (kind != EzFileKind::Unknown) {
                    scan.source_files.push_back(EzScannedFile{rel_utf8, kind, ez_file_stem(rel_utf8)});
                } else if (ends_with_ci(rel_utf8, ".bin")) {
                    scan.blob_files.push_back(rel_utf8);
                }
            }
        }
    }

    auto by_rel = [](const EzScannedFile& a, const EzScannedFile& b) { return a.rel_path < b.rel_path; };
    std::sort(scan.source_files.begin(), scan.source_files.end(), by_rel);
    std::sort(scan.ui_files.begin(), scan.ui_files.end(), by_rel);
    std::sort(scan.asset_files.begin(), scan.asset_files.end());
    std::sort(scan.blob_files.begin(), scan.blob_files.end());

    out = std::move(scan);
    return true;
}

std::optional<EzScannedFile> find_paired_ui_file(const EzProjectScan& scan, std::string_view win_ez_rel_path) {
    const std::string norm = normalize_posix_path(win_ez_rel_path);
    const size_t slash = norm.rfind('/');
    const std::string dir = (slash == std::string::npos) ? "" : norm.substr(0, slash + 1);
    const std::string stem = ez_file_stem(norm);

    const std::string want_dsl = dir + stem + ".ui.ez";
    const std::string want_json = dir + stem + ".ui.json";
    std::optional<EzScannedFile> json_fallback;
    for (const auto& ui : scan.ui_files) {
        if (ui.rel_path == want_dsl) return ui;
        if (ui.rel_path == want_json) json_fallback = ui;
    }
    return json_fallback;
}

// 5. Two-Pass Declaration Skeleton Loader

namespace {

struct Pass1AssemblySlot {
    size_t source_index = 0;
    size_t asm_index = 0;
    uint32_t id = 0;
    std::string base_class_name;
    uint32_t decl_line = 1;
};

struct Pass1HandlerSlot {
    size_t handler_index = 0;
    uint32_t id = 0;
    uint32_t assembly_id = 0;
    std::string result_type_name;
};

struct Pass1GlobalSlot {
    size_t global_index = 0;
    std::string type_name;
};

struct Pass1DllSlot {
    size_t dll_index = 0;
    std::string return_type_name;
};

} // namespace

EzSkeletonResult parse_ez_declarations(
    const EzManifest& manifest,
    const std::vector<EzSourceInput>& sources,
    const std::vector<EzUiInput>& ui_files) {
    EzSkeletonResult res;
    auto& proj = res.project;
    auto& smap = res.source_map;

    // ------------------------------------------------------------------------
    // Populate SystemInfo, UserInfo, CompileConditions, and Program::libraries
    // ------------------------------------------------------------------------
    proj.hasSystemInfo = true;
    proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
    proj.systemInfo.target = manifest.target;
    proj.systemInfo.fileType =
        (manifest.target == eobjparse::sections::CompileTarget::WindowsModule ||
         manifest.target == eobjparse::sections::CompileTarget::LinuxModule)
            ? eobjparse::sections::FileType::Module
            : eobjparse::sections::FileType::Source;

    proj.hasUserInfo = true;
    proj.userInfo.programName = manifest.name;
    proj.userInfo.programDescription = manifest.metadata.description;
    proj.userInfo.author = manifest.metadata.author;
    proj.userInfo.email = manifest.metadata.email;
    proj.userInfo.homepage = manifest.metadata.homepage;
    proj.userInfo.copyright = manifest.metadata.copyright;
    proj.userInfo.major = manifest.version.major;
    proj.userInfo.minor = manifest.version.minor;
    proj.userInfo.build = manifest.version.build;
    proj.userInfo.revision = manifest.version.revision;

    proj.hasProgram = true;
    proj.program.debugCommand = manifest.metadata.debug_args;

    // Libraries (real project dependencies ONLY; ensure core slot 0 "ert" is present).
    bool has_ert = false;
    for (const auto& lib : manifest.libraries) {
        if (to_lower_ascii(lib.stem) == "ert" || to_lower_ascii(lib.stem) == "krnln") {
            has_ert = true;
            break;
        }
    }
    auto push_lib = [&](const EzLibraryRef& ref) {
        eobjparse::sections::LibraryDescriptor desc;
        desc.file = ref.stem;
        desc.guid = ref.guid;
        desc.name = ref.stem;
        desc.wellFormed = true;
        if (!ref.min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(ref.min_version, lv)) {
                desc.major = lv.major;
                desc.minor = lv.minor;
            }
        }
        desc.raw = eobjparse::sections::FormatLibraryDescriptor(desc);
        proj.program.libraries.push_back(std::move(desc));
    };
    if (!has_ert) {
        push_lib(EzLibraryRef{"ert", "", "", false});
    }
    for (const auto& lib : manifest.libraries) {
        push_lib(lib);
    }

    if (!manifest.conditions.empty()) {
        proj.compileConditions.present = true;
        proj.compileConditions.activeIndex = -1;
        for (size_t i = 0; i < manifest.conditions.profiles.size(); ++i) {
            const auto& p = manifest.conditions.profiles[i];
            proj.compileConditions.labels.push_back(p.label);
            std::string joined;
            for (size_t j = 0; j < p.macros.size(); ++j) {
                if (j > 0) joined.push_back(',');
                joined += p.macros[j];
            }
            proj.compileConditions.macros.push_back(std::move(joined));
            if (p.label == manifest.conditions.active) {
                proj.compileConditions.activeIndex = static_cast<int32_t>(i);
            }
        }
    }

    // Deterministic sequential ID allocator
    uint32_t next_seq = 1u;
    auto alloc_id = [&](uint32_t high_prefix) -> uint32_t {
        return (high_prefix & edk::ids::kHighByteMask) | (next_seq++ & edk::ids::kLow24Mask);
    };

    // Sort source indices deterministically by normalized rel_path
    std::vector<size_t> ordered_src(sources.size());
    for (size_t i = 0; i < sources.size(); ++i) ordered_src[i] = i;
    std::sort(ordered_src.begin(), ordered_src.end(), [&](size_t a, size_t b) {
        return normalize_posix_path(sources[a].rel_path) < normalize_posix_path(sources[b].rel_path);
    });

    // Symbol lookup tables populated in Pass 1 for Pass 2 resolution
    std::unordered_map<std::string, uint32_t> user_type_ids; // DataType & Class names -> ID
    std::unordered_map<std::string, uint32_t> class_ids;
    std::unordered_map<std::string, size_t> form_index_by_name;
    std::unordered_map<size_t, std::vector<LineInfo>> cached_lines;

    // Register UI forms first so WindowAssembly can link against them
    std::vector<size_t> ordered_ui(ui_files.size());
    for (size_t i = 0; i < ui_files.size(); ++i) ordered_ui[i] = i;
    std::sort(ordered_ui.begin(), ordered_ui.end(), [&](size_t a, size_t b) {
        return normalize_posix_path(ui_files[a].rel_path) < normalize_posix_path(ui_files[b].rel_path);
    });
    for (const size_t idx : ordered_ui) {
        const auto& ui = ui_files[idx];
        const std::string rel = normalize_posix_path(ui.rel_path);
        const std::string fname = ui.stem.empty() ? ez_file_stem(rel) : ui.stem;
        if (form_index_by_name.contains(fname)) continue;
        eobjparse::sections::Form form;
        form.id = alloc_id(edk::ids::kKindForm);
        form.name = fname;
        proj.resource.present = true;
        form_index_by_name[fname] = proj.resource.forms.size();
        proj.resource.forms.push_back(std::move(form));
        const SourceLocation loc{rel, 1, 1};
        smap.add_symbol(proj.resource.forms.back().id, loc);
        smap.add_declaration("form:" + fname, loc);
    }

    // Per-file line-level Pass 1 discovery tracking
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_asm;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_handler;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dt;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_global;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dll;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_const;

    // ------------------------------------------------------------------------
    // PASS 1: Discover all top-level declarations and allocate deterministic IDs
    // ------------------------------------------------------------------------
    for (const size_t sidx : ordered_src) {
        const auto& src = sources[sidx];
        const std::string rel = normalize_posix_path(src.rel_path);
        const EzFileKind fkind = (src.kind != EzFileKind::Unknown) ? src.kind : classify_ez_file(rel);
        auto lines = split_source_lines(src.content);

        size_t cur_asm_idx = std::string::npos;

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if ((starts_with_directive(t, ".程序集") && !starts_with_directive(t, ".程序集变量")) ||
                starts_with_directive(t, ".类")) {
                const bool explicit_class = starts_with_directive(t, ".类");
                const size_t kw_len = explicit_class ? std::string_view(".类").size()
                                                     : std::string_view(".程序集").size();
                const auto f = split_decl_columns(t.substr(kw_len), 4);
                const std::string name = (!f.empty() && !f[0].empty()) ? f[0] : ez_file_stem(rel);

                uint32_t kind_prefix = edk::ids::kKindAssembly; // 0x09 Ordinary
                if (explicit_class || fkind == EzFileKind::Class) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u; // 0x49
                } else if (fkind == EzFileKind::WindowAssembly || name.starts_with("窗口程序集_")) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u; // 0x19
                }

                eobjparse::sections::Assembly a;
                a.id = alloc_id(kind_prefix);
                a.name = name;
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) a.classFlags |= 1u;
                if (f.size() > 3) a.remark = f[3];

                if (a.IsWindow()) {
                    const std::string form_stem = strip_window_assembly_prefix(a.name);
                    if (auto fit = form_index_by_name.find(form_stem); fit != form_index_by_name.end()) {
                        proj.resource.forms[fit->second].record.assemblyId = a.id;
                        a.owner = proj.resource.forms[fit->second].id;
                    }
                }

                cur_asm_idx = proj.program.assemblies.size();
                line_to_asm[sidx][ln.line_no] = cur_asm_idx;
                if (a.IsClass()) {
                    if (const auto dup_it = user_type_ids.find(a.name); dup_it != user_type_ids.end()) {
                        std::string msg = "重复定义类或与已有数据类型重名: \"" + a.name + "\"";
                        if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                            msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                        }
                        res.ok = false;
                        res.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    } else {
                        user_type_ids[a.name] = a.id;
                        class_ids[a.name] = a.id;
                    }
                }
                smap.add_symbol(a.id, loc);
                smap.add_declaration("assembly:" + a.name, loc);
                proj.program.assemblies.push_back(std::move(a));
                continue;
            }

            if (starts_with_directive(t, ".子程序")) {
                const auto f = split_decl_columns(t.substr(std::string_view(".子程序").size()), 5);
                if (f.empty() || f[0].empty()) continue;

                // Ensure an implicit assembly exists if file omitted .程序集 header.
                if (cur_asm_idx == std::string::npos) {
                    eobjparse::sections::Assembly a;
                    const uint32_t prefix =
                        (fkind == EzFileKind::Class)
                            ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u)
                            : (fkind == EzFileKind::WindowAssembly
                                   ? (static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u)
                                   : edk::ids::kKindAssembly);
                    a.id = alloc_id(prefix);
                    a.name = ez_file_stem(rel);
                    cur_asm_idx = proj.program.assemblies.size();
                    smap.add_symbol(a.id, SourceLocation{rel, 1, 1});
                    smap.add_declaration("assembly:" + a.name, SourceLocation{rel, 1, 1});
                    proj.program.assemblies.push_back(std::move(a));
                }

                eobjparse::sections::Handler h;
                h.id = alloc_id(edk::ids::kKindSubprogram);
                h.assembly = proj.program.assemblies[cur_asm_idx].id;
                h.name = f[0];
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) h.flags |= 0x08u;
                if (proj.program.assemblies[cur_asm_idx].IsWindow() && h.name.starts_with("_")) {
                    h.flags |= 0x04u;
                }
                if (f.size() > 3) h.remark = f[3];

                const size_t hidx = proj.program.handlers.size();
                line_to_handler[sidx][ln.line_no] = hidx;
                proj.program.assemblies[cur_asm_idx].members.push_back(h.id);
                smap.set_handler(h.id, h.name, loc);
                smap.add_symbol(h.id, loc);
                smap.add_declaration("handler:" + proj.program.assemblies[cur_asm_idx].name + "." + h.name, loc);
                proj.program.handlers.push_back(std::move(h));
                continue;
            }

            if (starts_with_directive(t, ".数据类型")) {
                const auto f = split_decl_columns(t.substr(std::string_view(".数据类型").size()), 3);
                if (f.empty() || f[0].empty()) continue;
                if (const auto dup_it = user_type_ids.find(f[0]); dup_it != user_type_ids.end()) {
                    std::string msg = "重复定义自定义数据类型或与已有类重名: \"" + f[0] + "\"";
                    if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                        msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                    }
                    res.ok = false;
                    res.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
                    continue;
                }
                eobjparse::sections::DataType dt;
                dt.id = alloc_id(edk::ids::kKindDataType);
                dt.name = f[0];
                if (f.size() > 1 && f[1].find("公开") != std::string::npos) dt.flags |= 0x01u;
                if (f.size() > 2) dt.remark = f[2];
                const size_t dtidx = proj.program.dataTypes.size();
                line_to_dt[sidx][ln.line_no] = dtidx;
                user_type_ids[dt.name] = dt.id;
                smap.add_symbol(dt.id, loc);
                smap.add_declaration("datatype:" + dt.name, loc);
                proj.program.dataTypes.push_back(std::move(dt));
                continue;
            }

            if (starts_with_directive(t, ".全局变量")) {
                const auto f = split_decl_columns(t.substr(std::string_view(".全局变量").size()), 5);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = alloc_id(edk::ids::kKindVariable);
                v.name = f[0];
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) v.flags |= 0x0100u;
                if (f.size() > 3) parse_array_bounds_spec(f[3], v);
                if (f.size() > 4 && !f[4].empty()) {
                    v.remark = f[4];
                    v.hadRemarkField = true;
                }
                const size_t gidx = proj.program.globals.size();
                line_to_global[sidx][ln.line_no] = gidx;
                smap.add_symbol(v.id, loc);
                smap.add_declaration("global:" + v.name, loc);
                proj.program.globals.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".DLL命令")) {
                const auto f = split_decl_columns(t.substr(std::string_view(".DLL命令").size()), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::DllCommand cmd;
                cmd.id = alloc_id(edk::ids::kKindDllCommand);
                cmd.name = f[0];
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                if (f.size() > 3) cmd.remark = f[3];
                const size_t didx = proj.program.dllCommands.size();
                line_to_dll[sidx][ln.line_no] = didx;
                smap.add_symbol(cmd.id, loc);
                smap.add_declaration("dll:" + cmd.name, loc);
                proj.program.dllCommands.push_back(std::move(cmd));
                continue;
            }

            if (starts_with_directive(t, ".常量") || starts_with_directive(t, ".图片") ||
                starts_with_directive(t, ".声音")) {
                edk::ids::ResourceKind rkind = edk::ids::ResourceKind::Constant;
                uint32_t prefix = edk::ids::kKindResource; // 0x08
                size_t kw_len = std::string_view(".常量").size();
                if (starts_with_directive(t, ".图片")) {
                    rkind = edk::ids::ResourceKind::Picture;
                    prefix = 0x28000000u;
                    kw_len = std::string_view(".图片").size();
                } else if (starts_with_directive(t, ".声音")) {
                    rkind = edk::ids::ResourceKind::Sound;
                    prefix = 0x38000000u;
                    kw_len = std::string_view(".声音").size();
                }
                const auto f = split_decl_columns(t.substr(kw_len), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ResourceConstant rc;
                rc.id = alloc_id(prefix);
                rc.kind = rkind;
                rc.name = f[0];
                rc.complete = true;
                if (f.size() > 1) rc.decodedValue = parse_constant_literal(f[1], rkind);
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) rc.type |= eobjparse::sections::kConstantPublicFlag;
                if (f.size() > 3) rc.remark = f[3];
                proj.resource.present = true;
                const size_t cidx = proj.resource.constants.size();
                line_to_const[sidx][ln.line_no] = cidx;
                smap.add_symbol(rc.id, loc);
                smap.add_declaration("const:" + rc.name, loc);
                proj.resource.constants.push_back(std::move(rc));
                continue;
            }
        }

        cached_lines[sidx] = std::move(lines);
    }

    auto resolve_type = [&](std::string_view type_name, const SourceLocation& loc, bool allow_empty) -> uint32_t {
        type_name = trim_sv(type_name);
        if (type_name.empty()) {
            return allow_empty ? 0u : edk::abi::Raw(edk::abi::SystemDataType::Int);
        }
        if (const uint32_t builtin = builtin_type_from_name(type_name); builtin != 0u) {
            return builtin;
        }
        if (const auto it = user_type_ids.find(std::string(type_name)); it != user_type_ids.end()) {
            return it->second;
        }
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            loc,
            "E2001",
            "未知数据类型: \"" + std::string(type_name) + "\"",
            true,
        });
        return 0u;
    };

    // ------------------------------------------------------------------------
    // PASS 2: Resolve all types, members, params, locals, DLL details, attributes, statements
    // ------------------------------------------------------------------------
    for (const size_t sidx : ordered_src) {
        const auto& src = sources[sidx];
        const std::string rel = normalize_posix_path(src.rel_path);
        const auto& lines = cached_lines[sidx];

        size_t cur_asm_idx = std::string::npos;
        size_t cur_handler_idx = std::string::npos;
        size_t cur_dt_idx = std::string::npos;
        size_t cur_dll_idx = std::string::npos;
        uint32_t stmt_seq = 0;

        uint32_t last_attr_target = 0;
        uint32_t last_attr_owner = 0;
        eobjparse::sections::AttrTargetKind last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (starts_with_directive(t, ".版本")) continue;

            if (starts_with_directive(t, ".属性")) {
                if (last_attr_target == 0) continue;
                const auto f = split_decl_columns(t.substr(std::string_view(".属性").size()), 2);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ExtendedAttribute attr;
                attr.targetId = last_attr_target;
                attr.ownerId = last_attr_owner;
                attr.targetKind = last_attr_kind;
                attr.name = eobjparse::sections::NormalizeAttributeName(f[0]);
                if (f.size() > 1) attr.value = f[1];
                proj.extendedAttributes.present = true;
                proj.extendedAttributes.Add(std::move(attr));
                continue;
            }

            if ((starts_with_directive(t, ".程序集") && !starts_with_directive(t, ".程序集变量")) ||
                starts_with_directive(t, ".类")) {
                cur_handler_idx = std::string::npos;
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = line_to_asm[sidx].find(ln.line_no);
                if (it != line_to_asm[sidx].end()) {
                    cur_asm_idx = it->second;
                    auto& a = proj.program.assemblies[cur_asm_idx];
                    const bool explicit_class = starts_with_directive(t, ".类");
                    const size_t kw_len = explicit_class ? std::string_view(".类").size()
                                                         : std::string_view(".程序集").size();
                    const auto f = split_decl_columns(t.substr(kw_len), 4);
                    if (a.IsClass() && f.size() > 1 && !f[1].empty()) {
                        if (auto cit = class_ids.find(f[1]); cit != class_ids.end()) {
                            a.baseClass = cit->second;
                        } else {
                            res.ok = false;
                            res.diagnostics.push_back(EzDiagnostic{
                                loc, "E2002", "未知基类: \"" + f[1] + "\"", true});
                        }
                    }
                    last_attr_target = a.id;
                    last_attr_owner = 0;
                    last_attr_kind = a.IsClass() ? eobjparse::sections::AttrTargetKind::Class
                                                 : eobjparse::sections::AttrTargetKind::Assembly;
                }
                continue;
            }

            if (starts_with_directive(t, ".程序集变量") && cur_asm_idx != std::string::npos) {
                const auto f = split_decl_columns(t.substr(std::string_view(".程序集变量").size()), 5);
                if (f.empty() || f[0].empty()) continue;
                auto& a = proj.program.assemblies[cur_asm_idx];
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = alloc_id(edk::ids::kKindAssemblyVariable);
                v.name = f[0];
                v.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) v.flags |= 0x0100u;
                if (f.size() > 3) parse_array_bounds_spec(f[3], v);
                if (f.size() > 4 && !f[4].empty()) {
                    v.remark = f[4];
                    v.hadRemarkField = true;
                }
                last_attr_target = v.id;
                last_attr_owner = a.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
                smap.add_symbol(v.id, loc);
                a.variableList.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".子程序")) {
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                stmt_seq = 0;
                auto it = line_to_handler[sidx].find(ln.line_no);
                if (it != line_to_handler[sidx].end()) {
                    cur_handler_idx = it->second;
                    auto& h = proj.program.handlers[cur_handler_idx];
                    const auto f = split_decl_columns(t.substr(std::string_view(".子程序").size()), 5);
                    if (f.size() > 1 && !f[1].empty()) {
                        h.resultType = resolve_type(f[1], loc, true);
                    }
                    last_attr_target = h.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Handler;
                }
                continue;
            }

            if (starts_with_directive(t, ".参数") && cur_handler_idx != std::string::npos) {
                const auto f = split_decl_columns(t.substr(std::string_view(".参数").size()), 4);
                if (f.empty() || f[0].empty()) continue;
                auto& h = proj.program.handlers[cur_handler_idx];
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                v.name = f[0];
                v.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2) {
                    if (f[2].find("参考") != std::string::npos) v.flags |= 0x02u;
                    if (f[2].find("可空") != std::string::npos) v.flags |= 0x04u;
                    if (f[2].find("数组") != std::string::npos) v.flags |= 0x08u;
                }
                if (f.size() > 3 && !f[3].empty()) {
                    v.remark = f[3];
                    v.hadRemarkField = true;
                }
                last_attr_target = v.id;
                last_attr_owner = h.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
                h.argumentVariables.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".局部变量") && cur_handler_idx != std::string::npos) {
                const auto f = split_decl_columns(t.substr(std::string_view(".局部变量").size()), 5);
                if (f.empty() || f[0].empty()) continue;
                auto& h = proj.program.handlers[cur_handler_idx];
                eobjparse::sections::Variable v;
                v.decoded = true;
                v.id = alloc_id(edk::ids::kScopeLocal | edk::ids::kKindVariable);
                v.name = f[0];
                v.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2 && f[2].find("静态") != std::string::npos) v.flags |= 0x01u;
                if (f.size() > 3) parse_array_bounds_spec(f[3], v);
                if (f.size() > 4 && !f[4].empty()) {
                    v.remark = f[4];
                    v.hadRemarkField = true;
                }
                last_attr_target = v.id;
                last_attr_owner = h.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
                h.localVariables.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".数据类型")) {
                cur_handler_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = line_to_dt[sidx].find(ln.line_no);
                if (it != line_to_dt[sidx].end()) {
                    cur_dt_idx = it->second;
                    last_attr_target = proj.program.dataTypes[cur_dt_idx].id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DataType;
                } else {
                    cur_dt_idx = std::string::npos;
                    last_attr_target = 0;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                }
                continue;
            }

            if (starts_with_directive(t, ".成员") && cur_dt_idx != std::string::npos) {
                const auto f = split_decl_columns(t.substr(std::string_view(".成员").size()), 5);
                if (f.empty() || f[0].empty()) continue;
                auto& dt = proj.program.dataTypes[cur_dt_idx];
                const bool dup_member = std::any_of(
                    dt.memberList.begin(), dt.memberList.end(),
                    [&](const auto& existing_m) { return existing_m.name == f[0]; });
                if (dup_member) {
                    res.ok = false;
                    res.diagnostics.push_back(EzDiagnostic{
                        loc,
                        "E2004",
                        "自定义数据类型\"" + dt.name + "\"内存在重复成员名: \"" + f[0] + "\"",
                        true,
                    });
                    last_attr_target = 0;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;
                    continue;
                }
                eobjparse::sections::Variable m;
                m.decoded = true;
                m.id = alloc_id(edk::ids::kScopeMember | edk::ids::kKindVariable);
                m.name = f[0];
                m.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2 && f[2].find("传址") != std::string::npos) m.flags |= 0x01u;
                if (f.size() > 3) parse_array_bounds_spec(f[3], m);
                if (f.size() > 4 && !f[4].empty()) {
                    m.remark = f[4];
                    m.hadRemarkField = true;
                }
                last_attr_target = m.id;
                last_attr_owner = dt.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Member;
                dt.memberList.push_back(std::move(m));
                continue;
            }

            if (starts_with_directive(t, ".全局变量")) {
                auto it = line_to_global[sidx].find(ln.line_no);
                if (it != line_to_global[sidx].end()) {
                    auto& g = proj.program.globals[it->second];
                    const auto f = split_decl_columns(t.substr(std::string_view(".全局变量").size()), 5);
                    g.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                    last_attr_target = g.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::Global;
                }
                continue;
            }

            if (starts_with_directive(t, ".DLL命令")) {
                cur_handler_idx = std::string::npos;
                cur_dt_idx = std::string::npos;
                auto it = line_to_dll[sidx].find(ln.line_no);
                if (it != line_to_dll[sidx].end()) {
                    cur_dll_idx = it->second;
                    auto& cmd = proj.program.dllCommands[cur_dll_idx];
                    const auto f = split_decl_columns(t.substr(std::string_view(".DLL命令").size()), 4);
                    if (f.size() > 1 && !f[1].empty()) {
                        cmd.returnType = resolve_type(f[1], loc, true);
                    }
                    last_attr_target = cmd.id;
                    last_attr_owner = 0;
                    last_attr_kind = eobjparse::sections::AttrTargetKind::DllCommand;
                }
                continue;
            }

            if (starts_with_directive(t, ".DLL库") && cur_dll_idx != std::string::npos) {
                proj.program.dllCommands[cur_dll_idx].library =
                    trim_str(t.substr(std::string_view(".DLL库").size()));
                continue;
            }

            if (starts_with_directive(t, ".DLL入口") && cur_dll_idx != std::string::npos) {
                proj.program.dllCommands[cur_dll_idx].api =
                    trim_str(t.substr(std::string_view(".DLL入口").size()));
                continue;
            }

            if (starts_with_directive(t, ".DLL参数") && cur_dll_idx != std::string::npos) {
                const auto f = split_decl_columns(t.substr(std::string_view(".DLL参数").size()), 5);
                if (f.empty() || f[0].empty()) continue;
                auto& cmd = proj.program.dllCommands[cur_dll_idx];
                eobjparse::sections::Variable p;
                p.decoded = true;
                p.id = alloc_id(edk::ids::kScopeDllParam | edk::ids::kKindVariable);
                p.name = f[0];
                p.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2 && f[2].find("传址") != std::string::npos) p.flags |= 0x02u;
                if (f.size() > 3 && f[3].find("数组") != std::string::npos) p.flags |= 0x08u;
                if (f.size() > 4 && !f[4].empty()) {
                    p.remark = f[4];
                    p.hadRemarkField = true;
                }
                last_attr_target = p.id;
                last_attr_owner = cmd.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::DllParam;
                cmd.parameterList.push_back(std::move(p));
                continue;
            }

            if (starts_with_directive(t, ".常量") || starts_with_directive(t, ".图片") ||
                starts_with_directive(t, ".声音")) {
                last_attr_target = 0;
                continue;
            }

            // Executable statement line inside a .子程序: record statement position in SourceMap.
            if (cur_handler_idx != std::string::npos) {
                const auto& h = proj.program.handlers[cur_handler_idx];
                smap.add_statement(h.id, stmt_seq++, loc, static_cast<uint32_t>(t.size()));
            }
        }
    }

    // Finalize counts & mainMethod
    proj.program.allocatedId = next_seq;
    proj.program.storedGlobalVariableCount = static_cast<uint32_t>(proj.program.globals.size());
    for (auto& a : proj.program.assemblies) {
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
    }
    for (auto& h : proj.program.handlers) {
        h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
        h.localCount = static_cast<uint32_t>(h.localVariables.size());
    }
    for (auto& dt : proj.program.dataTypes) {
        dt.memberCount = static_cast<uint32_t>(dt.memberList.size());
    }
    for (auto& cmd : proj.program.dllCommands) {
        cmd.parameterCount = static_cast<uint32_t>(cmd.parameterList.size());
    }

    const std::string entry_sub = manifest.entry.subprogram.empty() ? "_启动子程序" : manifest.entry.subprogram;
    for (const auto& h : proj.program.handlers) {
        if (h.name == entry_sub) {
            proj.program.mainMethod = h.id;
            break;
        }
    }

    return res;
}

EzSkeletonResult load_ez_project_skeleton(const std::filesystem::path& root_dir,
                                          EzManifest* out_manifest,
                                          EzProjectScan* out_scan) {
    EzSkeletonResult res;
    std::error_code ec;
    if (!std::filesystem::exists(root_dir, ec) || ec) {
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1},
            "E1001",
            "工程路径不存在: " + fs_path_to_utf8(root_dir),
            true});
        return res;
    }

    const std::filesystem::path manifest_path = resolve_eproj_manifest(root_dir);
    std::filesystem::path resolved_root;
    if (!manifest_path.empty()) {
        resolved_root = manifest_path.parent_path();
        if (resolved_root.empty()) resolved_root = ".";
    } else if (std::filesystem::is_directory(root_dir, ec) && !ec) {
        resolved_root = root_dir;
    } else {
        resolved_root = root_dir.parent_path();
        if (resolved_root.empty()) resolved_root = ".";
    }

    std::string err;
    EzManifest manifest;
    if (!manifest_path.empty()) {
        if (!load_ez_manifest_file(manifest_path, manifest, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{
                SourceLocation{fs_path_to_utf8(manifest_path.filename()), 1, 1}, "E1002", err, true});
            return res;
        }
    } else {
        std::filesystem::path name_dir = resolved_root;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        manifest.name = fs_path_to_utf8(name_dir.filename());
        if (manifest.name.empty() || manifest.name == "." || manifest.name == "..") {
            manifest.name = "untitled";
        }
    }

    EzProjectScan scan;
    if (!scan_ez_project_dir(resolved_root, scan, &err, &manifest, manifest_path)) {
        res.ok = false;
        res.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(resolved_root), 1, 1}, "E1001", err, true});
        return res;
    }

    std::vector<EzSourceInput> sources;
    sources.reserve(scan.source_files.size());
    for (const auto& sf : scan.source_files) {
        std::string content;
        if (!read_text_file(resolved_root / utf8_to_fs_path(sf.rel_path), content, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{SourceLocation{sf.rel_path, 1, 1}, "E1003", err, true});
            return res;
        }
        sources.push_back(EzSourceInput{sf.rel_path, sf.kind, std::move(content)});
    }

    std::vector<EzUiInput> ui_inputs;
    ui_inputs.reserve(scan.ui_files.size());
    for (const auto& uf : scan.ui_files) {
        std::string content;
        if (!read_text_file(resolved_root / utf8_to_fs_path(uf.rel_path), content, &err)) {
            res.ok = false;
            res.diagnostics.push_back(EzDiagnostic{SourceLocation{uf.rel_path, 1, 1}, "E1004", err, true});
            return res;
        }
        ui_inputs.push_back(EzUiInput{uf.rel_path, uf.kind, uf.stem, std::move(content)});
    }

    res = parse_ez_declarations(manifest, sources, ui_inputs);
    res.source_map.project_root = ".";
    if (out_manifest) *out_manifest = std::move(manifest);
    if (out_scan) *out_scan = std::move(scan);
    return res;
}

// 6. Deterministic Skeleton Exporter

std::vector<EzExportedFile> format_ez_project_skeleton(
    const eobjparse::Project& proj,
    const EzManifest* manifest_override) {
    std::vector<EzExportedFile> files;

    // 1. <name>.eproj
    EzManifest manifest;
    if (manifest_override) {
        manifest = *manifest_override;
    } else {
        manifest.standard = "e26";
        manifest.name = proj.userInfo.programName.empty() ? "EasyProject" : proj.userInfo.programName;
        manifest.target = proj.hasSystemInfo ? proj.systemInfo.target
                                             : eobjparse::sections::CompileTarget::UniversalApp;
        manifest.version = EzVersion{
            proj.userInfo.major, proj.userInfo.minor, proj.userInfo.build, proj.userInfo.revision};
        manifest.metadata.author = proj.userInfo.author;
        manifest.metadata.email = proj.userInfo.email;
        manifest.metadata.homepage = proj.userInfo.homepage;
        manifest.metadata.copyright = proj.userInfo.copyright;
        manifest.metadata.description = proj.userInfo.programDescription;
        manifest.metadata.debug_args = proj.program.debugCommand;
        if (const auto* main_h = proj.program.FindHandler(proj.program.mainMethod)) {
            manifest.entry.subprogram = main_h->name;
        }
        for (const auto& lib : proj.program.libraries) {
            EzLibraryRef lr;
            lr.stem = lib.file.empty() ? lib.name : lib.file;
            lr.guid = lib.guid;
            if (lib.major > 0 || lib.minor > 0) {
                lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
        }
        if (proj.compileConditions.present) {
            if (const std::string* act = proj.compileConditions.ActiveLabel()) {
                manifest.conditions.active = *act;
            }
            for (size_t i = 0; i < proj.compileConditions.labels.size(); ++i) {
                EzConditionProfile cp;
                cp.label = proj.compileConditions.labels[i];
                if (i < proj.compileConditions.macros.size()) {
                    std::string_view ml = proj.compileConditions.macros[i];
                    size_t pos = 0;
                    while (pos < ml.size()) {
                        size_t comma = ml.find(',', pos);
                        if (comma == std::string_view::npos) comma = ml.size();
                        const std::string_view m = trim_sv(ml.substr(pos, comma - pos));
                        if (!m.empty()) cp.macros.emplace_back(m);
                        pos = (comma < ml.size()) ? (comma + 1) : ml.size();
                    }
                }
                manifest.conditions.profiles.push_back(std::move(cp));
            }
        }
    }
    const std::string src_dir = manifest.effective_source_dir();
    const std::string forms_dir = manifest.effective_forms_dir();
    files.push_back(EzExportedFile{
        default_eproj_filename(manifest.name), EzFileKind::Unknown, write_ez_manifest(manifest, true)});

    // 2. Assemblies (Ordinary -> <src_dir>/<name>.ez, Class -> <src_dir>/<name>.cls.ez, Window -> <forms_dir>/<stem>.win.ez)
    std::vector<const eobjparse::sections::Assembly*> sorted_asms;
    sorted_asms.reserve(proj.program.assemblies.size());
    for (const auto& a : proj.program.assemblies) sorted_asms.push_back(&a);
    std::sort(sorted_asms.begin(), sorted_asms.end(),
              [](const auto* a, const auto* b) { return a->name < b->name; });

    for (const auto* a : sorted_asms) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        if (a->IsClass()) {
            const std::string base = (a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu)
                                         ? type_name_from_id(a->baseClass, proj)
                                         : "";
            out << ".程序集 " << a->name << ", " << base << ", " << (a->IsPublicClass() ? "公开" : "");
            if (!a->remark.empty()) out << ", " << a->remark;
            out << "\n";
        } else {
            out << ".程序集 " << a->name;
            if (!a->remark.empty()) out << ", , , " << a->remark;
            out << "\n";
        }
        emit_extended_attrs_for(out, proj.extendedAttributes, a->id, 0, "    ");

        for (const auto& v : a->variableList) {
            out << ".程序集变量 " << v.name << ", " << type_name_from_id(v.type, proj)
                << ", " << ((v.flags & 0x0100u) ? "公开" : "")
                << ", " << format_array_bounds_spec(v);
            if (!v.remark.empty()) out << ", " << v.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, v.id, a->id, "    ");
        }

        for (const uint32_t hid : a->members) {
            const auto* h = proj.program.FindHandler(hid);
            if (!h) continue;
            out << "\n.子程序 " << h->name << ", " << type_name_from_id(h->resultType, proj)
                << ", " << (h->IsPublic() ? "公开" : "");
            if (!h->remark.empty()) out << ", " << h->remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, h->id, 0, "    ");

            for (const auto& p : h->argumentVariables) {
                std::string mods;
                if (p.flags & 0x02u) mods += "参考";
                if (p.flags & 0x04u) { if (!mods.empty()) mods += " "; mods += "可空"; }
                if (p.flags & 0x08u) { if (!mods.empty()) mods += " "; mods += "数组"; }
                out << ".参数 " << p.name << ", " << type_name_from_id(p.type, proj)
                    << ", " << mods;
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, h->id, "    ");
            }

            for (const auto& l : h->localVariables) {
                out << ".局部变量 " << l.name << ", " << type_name_from_id(l.type, proj)
                    << ", " << ((l.flags & 0x01u) ? "静态" : "")
                    << ", " << format_array_bounds_spec(l);
                if (!l.remark.empty()) out << ", " << l.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, l.id, h->id, "    ");
            }
        }

        std::string rel;
        EzFileKind kind = EzFileKind::Assembly;
        if (a->IsClass()) {
            rel = src_dir + "/" + a->name + ".cls.ez";
            kind = EzFileKind::Class;
        } else if (a->IsWindow()) {
            rel = forms_dir + "/" + strip_window_assembly_prefix(a->name) + ".win.ez";
            kind = EzFileKind::WindowAssembly;
        } else {
            rel = src_dir + "/" + a->name + ".ez";
            kind = EzFileKind::Assembly;
        }
        files.push_back(EzExportedFile{std::move(rel), kind, out.str()});
    }

    // 3. Globals -> <src_dir>/globals.global.ez
    if (!proj.program.globals.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& g : proj.program.globals) {
            out << ".全局变量 " << g.name << ", " << type_name_from_id(g.type, proj)
                << ", " << ((g.flags & 0x0100u) ? "公开" : "")
                << ", " << format_array_bounds_spec(g);
            if (!g.remark.empty()) out << ", " << g.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, g.id, 0, "    ");
        }
        files.push_back(EzExportedFile{src_dir + "/globals.global.ez", EzFileKind::Globals, out.str()});
    }

    // 4. DataTypes -> <src_dir>/types.type.ez
    if (!proj.program.dataTypes.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dataTypes.size(); ++i) {
            const auto& dt = proj.program.dataTypes[i];
            if (i > 0) out << "\n";
            out << ".数据类型 " << dt.name << ", " << ((dt.flags & 0x01u) ? "公开" : "");
            if (!dt.remark.empty()) out << ", " << dt.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, dt.id, 0, "    ");
            for (const auto& m : dt.memberList) {
                out << "    .成员 " << m.name << ", " << type_name_from_id(m.type, proj)
                    << ", " << ((m.flags & 0x01u) ? "传址" : "")
                    << ", " << format_array_bounds_spec(m);
                if (!m.remark.empty()) out << ", " << m.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, m.id, dt.id, "        ");
            }
        }
        files.push_back(EzExportedFile{src_dir + "/types.type.ez", EzFileKind::DataTypes, out.str()});
    }

    // 5. Constants / Resources -> <src_dir>/consts.const.ez
    if (!proj.resource.constants.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& rc : proj.resource.constants) {
            const char* kw = ".常量";
            if (rc.kind == edk::ids::ResourceKind::Picture) kw = ".图片";
            else if (rc.kind == edk::ids::ResourceKind::Sound) kw = ".声音";
            out << kw << " " << rc.name << ", " << format_constant_literal(rc.decodedValue)
                << ", " << (eobjparse::sections::IsConstantPublic(rc.type) ? "公开" : "");
            if (!rc.remark.empty()) out << ", " << rc.remark;
            out << "\n";
        }
        files.push_back(EzExportedFile{src_dir + "/consts.const.ez", EzFileKind::Constants, out.str()});
    }

    // 6. External Native Library Commands -> <src_dir>/extern.extern.ez
    if (!proj.program.dllCommands.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dllCommands.size(); ++i) {
            const auto& cmd = proj.program.dllCommands[i];
            if (i > 0) out << "\n";
            out << ".DLL命令 " << cmd.name << ", " << type_name_from_id(cmd.returnType, proj)
                << ", " << (cmd.IsPublic() ? "公开" : "");
            if (!cmd.remark.empty()) out << ", " << cmd.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, cmd.id, 0, "    ");
            if (!cmd.library.empty()) out << "    .DLL库 " << cmd.library << "\n";
            if (!cmd.api.empty())     out << "    .DLL入口 " << cmd.api << "\n";
            for (const auto& p : cmd.parameterList) {
                out << "    .DLL参数 " << p.name << ", " << type_name_from_id(p.type, proj)
                    << ", " << ((p.flags & 0x02u) ? "传址" : "")
                    << ", " << ((p.flags & 0x08u) ? "数组" : "");
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, cmd.id, "        ");
            }
        }
        files.push_back(EzExportedFile{src_dir + "/extern.extern.ez", EzFileKind::ExternalLibrary, out.str()});
    }

    std::sort(files.begin(), files.end(),
              [](const EzExportedFile& a, const EzExportedFile& b) { return a.rel_path < b.rel_path; });
    return files;
}

bool write_ez_project_skeleton(const std::filesystem::path& root_dir,
                               const eobjparse::Project& project,
                               const EzManifest* manifest_override,
                               std::string* error) {
    const auto files = format_ez_project_skeleton(project, manifest_override);
    for (const auto& f : files) {
        const auto dst = root_dir / utf8_to_fs_path(f.rel_path);
        if (!write_text_file(dst, f.content, error)) {
            return false;
        }
    }
    return true;
}

} // namespace easy_lang
