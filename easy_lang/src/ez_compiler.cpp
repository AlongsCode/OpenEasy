#include "easy_lang/ez_compiler.hpp"
#include "easy_lang/lexer.hpp"
#include "easy_lang/ui_dsl.hpp"

#include "edk/abi.hpp"
#include "edk/form_layout.hpp"
#include "edk/ids.hpp"
#include "eobjparse/archive/loader.hpp"
#include "eobjparse/library_identity.hpp"
#include "eobjparse/program/statement.hpp"
#include "eobjparse/program/token.hpp"
#include "eobjparse/universal_controls.hpp"
#include "eobjparse/text.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <memory>
#include <optional>
#include <set>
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

bool is_valid_utf8_text(std::string_view s) noexcept {
    size_t i = 0;
    const size_t n = s.size();
    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80u) { ++i; continue; }
        size_t need = 0;
        uint32_t cp = 0;
        if ((c & 0xE0u) == 0xC0u) { need = 1; cp = c & 0x1Fu; }
        else if ((c & 0xF0u) == 0xE0u) { need = 2; cp = c & 0x0Fu; }
        else if ((c & 0xF8u) == 0xF0u) { need = 3; cp = c & 0x07u; }
        else return false;
        if (i + need >= n) return false;
        for (size_t k = 1; k <= need; ++k) {
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0u) != 0x80u) return false;
            cp = (cp << 6) | (cc & 0x3Fu);
        }
        if ((need == 1 && cp < 0x80u) || (need == 2 && cp < 0x800u) ||
            (need == 3 && cp < 0x10000u) || cp > 0x10FFFFu ||
            (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
        i += need + 1;
    }
    return true;
}

std::string_view trim_sv(std::string_view s) noexcept {
    while (!s.empty()) {
        if (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n') {
            s.remove_prefix(1);
        } else if (s.starts_with("\xE3\x80\x80")) { // full-width space U+3000
            s.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!s.empty()) {
        if (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n') {
            s.remove_suffix(1);
        } else if (s.size() >= 3 && s.ends_with("\xE3\x80\x80")) {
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

std::string_view strip_embedded_nul_prefix(std::string_view s) noexcept {
    const size_t nul = s.find('\0');
    return (nul == std::string_view::npos) ? s : s.substr(0, nul);
}

std::string strip_all_nuls(std::string_view s) {
    if (s.find('\0') == std::string_view::npos) return std::string(s);
    std::string out;
    out.reserve(s.size());
    for (char ch : s) {
        if (ch != '\0') out.push_back(ch);
    }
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
    out = strip_all_nuls(oss.str());
    return true;
}

bool read_binary_file(const std::filesystem::path& path, eobjparse::bytes& out, std::string* error) {
    std::ifstream ifs(path, std::ios::binary | std::ios::ate);
    if (!ifs) {
        if (error) *error = "无法读取二进制文件: " + fs_path_to_utf8(path);
        return false;
    }
    const auto sz = ifs.tellg();
    if (sz < 0) {
        if (error) *error = "获取文件大小失败: " + fs_path_to_utf8(path);
        return false;
    }
    ifs.seekg(0);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0 && !ifs.read(reinterpret_cast<char*>(out.mutable_data()), sz)) {
        if (error) *error = "读取二进制文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

bool write_bytes_file(const std::filesystem::path& path,
                      const void* data,
                      size_t size,
                      std::string* error) {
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
    if (size > 0) {
        ofs.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    if (!ofs.good()) {
        if (error) *error = "写入文件失败: " + fs_path_to_utf8(path);
        return false;
    }
    return true;
}

bool write_text_file(const std::filesystem::path& path, std::string_view content, std::string* error) {
    if (content.find('\0') == std::string_view::npos) {
        return write_bytes_file(path, content.data(), content.size(), error);
    }
    const std::string cleaned = strip_all_nuls(content);
    return write_bytes_file(path, cleaned.data(), cleaned.size(), error);
}

std::string sanitize_filename_component(std::string_view raw, std::string_view fallback) {
    raw = strip_embedded_nul_prefix(raw);
    std::string out;
    out.reserve(raw.size());
    for (const char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            out.push_back('_');
        } else {
            out.push_back(ch);
        }
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) {
        out.pop_back();
    }
    if (out.empty()) out = std::string(fallback);
    return out;
}

std::string strip_window_assembly_prefix(std::string_view asm_name) {
    static constexpr std::string_view kPrefix = "窗口程序集_";
    if (asm_name.starts_with(kPrefix) && asm_name.size() > kPrefix.size()) {
        return std::string(asm_name.substr(kPrefix.size()));
    }
    return std::string(asm_name);
}

std::string infer_asset_extension(const uint8_t* data, size_t size, edk::ids::ResourceKind kind) {
    if (data && size >= 8 &&
        data[0] == 0x89u && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {
        return ".png";
    }
    if (data && size >= 3 && data[0] == 0xFFu && data[1] == 0xD8u && data[2] == 0xFFu) {
        return ".jpg";
    }
    if (data && size >= 6 &&
        (std::memcmp(data, "GIF87a", 6) == 0 || std::memcmp(data, "GIF89a", 6) == 0)) {
        return ".gif";
    }
    if (data && size >= 2 && data[0] == 'B' && data[1] == 'M') {
        return ".bmp";
    }
    if (data && size >= 4 && data[0] == 0 && data[1] == 0 && data[2] == 1 && data[3] == 0) {
        return ".ico";
    }
    if (data && size >= 12 &&
        std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WEBP", 4) == 0) {
        return ".webp";
    }
    if (data && size >= 12 &&
        std::memcmp(data, "RIFF", 4) == 0 && std::memcmp(data + 8, "WAVE", 4) == 0) {
        return ".wav";
    }
    if (data && size >= 4 && std::memcmp(data, "OggS", 4) == 0) {
        return ".ogg";
    }
    if (data && size >= 4 && std::memcmp(data, "fLaC", 4) == 0) {
        return ".flac";
    }
    if (data && size >= 4 && std::memcmp(data, "MThd", 4) == 0) {
        return ".mid";
    }
    if (data && ((size >= 3 && std::memcmp(data, "ID3", 3) == 0) ||
                 (size >= 2 && data[0] == 0xFFu && (data[1] & 0xE0u) == 0xE0u))) {
        return ".mp3";
    }
    if (kind == edk::ids::ResourceKind::Sound) return ".snd.bin";
    return ".bin";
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
    if (name == "短正整数型" || name == "无符号短整数型")   return edk::abi::Raw(SDT::UInt16);
    if (name == "正整数型" || name == "无符号整数型")       return edk::abi::Raw(SDT::UInt32);
    if (name == "长正整数型" || name == "无符号长整数型")   return edk::abi::Raw(SDT::UInt64);
    if (name == "平台整数型" || name == "整数指针型")       return edk::abi::Raw(SDT::PlatformInt);
    if (name == "平台正整数型" || name == "无符号平台整数型" || name == "指针型")
                                                            return edk::abi::Raw(SDT::PlatformUInt);
    return 0u;
}

std::string type_name_from_id(uint32_t type_id,
                              const eobjparse::Project& proj,
                              const std::function<std::string(uint32_t)>& resolver) {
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
    if (resolver) {
        if (std::string resolved = resolver(type_id); !resolved.empty()) {
            return resolved;
        }
    }
    return "整数型";
}

bool starts_with_directive(std::string_view line, std::string_view kw) noexcept {
    if (!line.starts_with(kw)) return false;
    line.remove_prefix(kw.size());
    return line.empty() || line.front() == ' ' || line.front() == '\t' ||
           line.front() == ',' || line.front() == '(' ||
           line.starts_with("\xEF\xBC\x8C") || // ，
           line.starts_with("\xE3\x80\x80") || // full-width space
           line.starts_with("\xEF\xBC\x88");   // （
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
            } else if (!in_ascii && text.substr(i).starts_with("\xE2\x80\x9C")) { // “
                ++cn_depth;
                i += 2;
            } else if (!in_ascii && cn_depth > 0 && text.substr(i).starts_with("\xE2\x80\x9D")) { // ”
                --cn_depth;
                i += 2;
            } else if (!in_ascii && cn_depth == 0 && text[i] == ',') {
                comma = i;
                comma_len = 1;
                break;
            } else if (!in_ascii && cn_depth == 0 && text.substr(i).starts_with("\xEF\xBC\x8C")) { // ，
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
    } else if (text.size() >= 6 &&
               text.starts_with("\xE2\x80\x9C") && text.ends_with("\xE2\x80\x9D")) {
        text = trim_sv(text.substr(3, text.size() - 6));
    }
    if (text.empty()) return;

    std::string norm;
    for (size_t i = 0; i < text.size();) {
        if (text.substr(i).starts_with("\xEF\xBC\x8C")) {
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

std::string strip_lib_stem(std::string_view raw) {
    raw = trim_sv(raw);
    const size_t slash = raw.find_last_of("/\\");
    if (slash != std::string_view::npos) raw = raw.substr(slash + 1);
    const std::string low = to_lower_ascii(raw);
    for (std::string_view ext : {".meta.json", ".fne", ".fnr", ".npk", ".opk", ".so", ".dll", ".dylib"}) {
        if (low.size() > ext.size() && low.ends_with(ext)) {
            raw.remove_suffix(ext.size());
            break;
        }
    }
    return std::string(raw);
}

bool same_guid(std::string_view a, std::string_view b) noexcept {
    auto next_hex = [](std::string_view s, size_t& idx) -> char {
        while (idx < s.size()) {
            char ch = s[idx++];
            if (ch == '{' || ch == '}' || ch == '-' || ch == ' ' || ch == '\t') continue;
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            return ch;
        }
        return '\0';
    };
    size_t ia = 0;
    size_t ib = 0;
    bool any = false;
    for (;;) {
        const char ca = next_hex(a, ia);
        const char cb = next_hex(b, ib);
        if (ca != cb) return false;
        if (ca == '\0') return any;
        any = true;
    }
}

bool is_quoted_literal(std::string_view raw) noexcept {
    raw = trim_sv(raw);
    return (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') ||
           (raw.size() >= 6 &&
            raw.starts_with("\xE2\x80\x9C") && raw.ends_with("\xE2\x80\x9D"));
}

std::string unquote_simple(std::string_view raw) {
    raw = trim_sv(raw);
    if (raw.size() >= 2 && raw.front() == '"' && raw.back() == '"') {
        return std::string(raw.substr(1, raw.size() - 2));
    }
    if (raw.size() >= 6 &&
        raw.starts_with("\xE2\x80\x9C") && raw.ends_with("\xE2\x80\x9D")) {
        return std::string(raw.substr(3, raw.size() - 6));
    }
    return std::string(raw);
}

bool parse_unsigned_literal(std::string_view text, uint64_t& value) noexcept {
    if (text.empty()) return false;
    const bool hex = text.starts_with("0x") || text.starts_with("0X");
    if (hex) text.remove_prefix(2);
    if (text.empty()) return false;
    const char* end = text.data() + text.size();
    const auto res = std::from_chars(text.data(), end, value, hex ? 16 : 10);
    return res.ec == std::errc{} && res.ptr == end;
}

bool parse_wide_uint64_literal(std::string_view text, uint64_t& value) noexcept {
    return parse_unsigned_literal(text, value) &&
           value >= (uint64_t{1} << std::numeric_limits<double>::digits);
}

eobjparse::sections::ConstantValue parse_constant_literal(std::string_view raw,
                                                          edk::ids::ResourceKind rkind) {
    eobjparse::sections::ConstantValue cv;
    raw = trim_sv(raw);
    if (rkind == edk::ids::ResourceKind::Picture || rkind == edk::ids::ResourceKind::Sound) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = unquote_simple(raw);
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
    if (is_quoted_literal(raw)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Text;
        cv.text = unquote_simple(raw);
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
    std::string cleaned(raw);
    std::erase(cleaned, '_');
    uint64_t wide = 0;
    if (parse_wide_uint64_literal(cleaned, wide)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::UInt64;
        cv.uint64Value = wide;
        return cv;
    }
    if ((cleaned.starts_with("0x") || cleaned.starts_with("0X")) &&
        parse_unsigned_literal(cleaned, wide)) {
        cv.kind = eobjparse::sections::ConstantValue::Kind::Number;
        cv.number = static_cast<double>(wide);
        return cv;
    }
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
            return "\xE2\x80\x9C" + cv.text + "\xE2\x80\x9D";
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

bool is_core_library_ref(const eobjparse::sections::LibraryDescriptor& lib) noexcept {
    const std::string stem = to_lower_ascii(eobjparse::library_identity::stem(lib.file));
    return stem == "ert" || stem == "krnln" || stem == "krnl" ||
           eobjparse::library_identity::matches(lib.guid, edk::abi::kErtLibraryGuid) ||
           eobjparse::library_identity::matches(lib.guid, edk::abi::kCoreLibraryGuid);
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

std::string get_json_str(yyjson_val* obj, const char* key, std::string_view def = {}) {
    if (!obj || !yyjson_is_obj(obj)) return std::string(def);
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_str(v)) return std::string(def);
    const char* s = yyjson_get_str(v);
    return s ? std::string(s, yyjson_get_len(v)) : std::string(def);
}

int32_t get_json_i32(yyjson_val* obj, const char* key, int32_t def = 0) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return def;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_num(v)) return def;
    if (yyjson_is_sint(v)) return static_cast<int32_t>(yyjson_get_sint(v));
    if (yyjson_is_uint(v)) return static_cast<int32_t>(yyjson_get_uint(v));
    if (yyjson_is_real(v)) return static_cast<int32_t>(yyjson_get_real(v));
    return def;
}

bool get_json_bool(yyjson_val* obj, const char* key, bool def = false) noexcept {
    if (!obj || !yyjson_is_obj(obj)) return def;
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || !yyjson_is_bool(v)) return def;
    return yyjson_get_bool(v);
}

// Source Line Splitting & Inline Comment Separation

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
            else if (raw.substr(lead).starts_with("\xE3\x80\x80")) lead += 3;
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
           trimmed.starts_with("\xE2\x80\x98") || // ‘
           trimmed.starts_with("\xE2\x80\x99");   // ’
}

// Splits an executable statement line into code and optional trailing comment (//, ', ‘, ’)
// while respecting ASCII "..." and Chinese “...” string literals.
void split_inline_comment(std::string_view line, std::string& code_out, std::string& comment_out) {
    bool in_ascii = false;
    int cn_depth = 0;
    for (size_t i = 0; i < line.size();) {
        if (in_ascii) {
            if (line[i] == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                i += 2;
                continue;
            }
            if (line[i] == '"') {
                in_ascii = false;
            }
            ++i;
            continue;
        }
        if (cn_depth > 0) {
            if (line.substr(i).starts_with("\xE2\x80\x9C")) {
                ++cn_depth;
                i += 3;
                continue;
            }
            if (line.substr(i).starts_with("\xE2\x80\x9D")) {
                --cn_depth;
                i += 3;
                continue;
            }
            i += utf8_char_length(static_cast<unsigned char>(line[i]));
            continue;
        }
        if (line[i] == '"') {
            in_ascii = true;
            ++i;
            continue;
        }
        if (line.substr(i).starts_with("\xE2\x80\x9C")) {
            cn_depth = 1;
            i += 3;
            continue;
        }
        if (line[i] == '\'') {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 1));
            return;
        }
        if (line.substr(i).starts_with("//")) {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 2));
            return;
        }
        if (line.substr(i).starts_with("\xE2\x80\x98") || line.substr(i).starts_with("\xE2\x80\x99")) {
            code_out = trim_str(line.substr(0, i));
            comment_out = trim_str(line.substr(i + 3));
            return;
        }
        i += utf8_char_length(static_cast<unsigned char>(line[i]));
    }
    code_out = trim_str(line);
    comment_out.clear();
}

// Pending Binary Statement Encoding (Compatible with easycl RestoreSavedStatements)

void append_u16_le(eobjparse::bytes& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
}

void append_u32_le(eobjparse::bytes& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    out.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
}

void append_pending_row(eobjparse::bytes& stream,
                        uint8_t tag,
                        uint32_t command,
                        uint16_t library,
                        uint16_t flags,
                        std::string_view first_text,
                        std::string_view second_text) {
    stream.push_back(tag);
    append_u32_le(stream, command);
    append_u16_le(stream, library);
    append_u16_le(stream, flags);
    append_u32_le(stream, static_cast<uint32_t>(first_text.size()));
    if (!first_text.empty()) {
        stream.append(first_text.data(), first_text.size());
    }
    append_u32_le(stream, static_cast<uint32_t>(second_text.size()));
    if (!second_text.empty()) {
        stream.append(second_text.data(), second_text.size());
    }
    stream.push_back(eobjparse::program::TokenByte(eobjparse::program::Token::NoCallTarget));
    stream.push_back(eobjparse::program::TokenByte(eobjparse::program::Token::ArgumentsEnd));
}

std::string normalize_call_parens(std::string_view keyword, std::string_view tail) {
    tail = trim_sv(tail);
    if (tail.empty()) {
        return std::string(keyword) + " ()";
    }
    if (tail.front() == '(' || tail.starts_with("\xEF\xBC\x88")) {
        return std::string(keyword) + " " + std::string(tail);
    }
    return std::string(keyword) + " (" + std::string(tail) + ")";
}

struct ControlFrame {
    enum class Kind : uint8_t { If, IfTrue, Switch, Loop } kind = Kind::If;
    uint32_t open_line = 0;
    bool seen_else_or_default = false;
    uint32_t expected_tail_cmd = 0;
};

struct HandlerStreamBuilder {
    eobjparse::bytes stream;
    std::vector<ControlFrame> stack;

    void emit_statement(uint32_t handler_id,
                        std::string_view raw_trimmed,
                        const SourceLocation& loc,
                        SourceMap& smap,
                        std::vector<EzDiagnostic>& diags,
                        bool& ok) {
        std::string code;
        std::string comment;
        split_inline_comment(raw_trimmed, code, comment);
        if (code.empty()) return;

        using Tok = eobjparse::program::Token;
        const auto tb = [](Tok t) noexcept { return eobjparse::program::TokenByte(t); };

        // Conditional compilation markers (.条件判断开始 / .条件否则 / .条件判断结束)
        // must remain verbatim 0x6A pending text rows for easycl::project::FilterConditionalMethods.
        if (starts_with_directive(code, ".条件判断开始") ||
            starts_with_directive(code, ".条件否则") ||
            starts_with_directive(code, ".条件判断结束")) {
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CallStatement), 0u,
                               eobjparse::program::CallLibrary::kPendingText,
                               0x0040u, code, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }

        std::string_view body = code;
        const bool had_dot = (!body.empty() && body.front() == '.');
        if (had_dot) body.remove_prefix(1);

        auto fail = [&](std::string msg) {
            ok = false;
            diags.push_back(EzDiagnostic{loc, "E2101", std::move(msg), true});
        };

        // 1. Structural block closers & separators
        if (starts_with_directive(body, "如果结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::If) {
                fail("多余的 '如果结束'，找不到匹配的 '如果'");
                return;
            }
            if (!stack.back().seen_else_or_default) stream.push_back(tb(Tok::ElseSeparator));
            stack.pop_back();
            stream.push_back(tb(Tok::IfBranchEnd));
            stream.push_back(tb(Tok::IfEnd));
            return;
        }
        if (starts_with_directive(body, "如果真结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::IfTrue) {
                fail("多余的 '如果真结束'，找不到匹配的 '如果真'");
                return;
            }
            stack.pop_back();
            stream.push_back(tb(Tok::IfTrueBranchEnd));
            stream.push_back(tb(Tok::IfTrueEnd));
            return;
        }
        if (starts_with_directive(body, "否则")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::If ||
                stack.back().seen_else_or_default) {
                fail("'否则' 必须位于 '如果' 块内且只能出现一次");
                return;
            }
            stack.back().seen_else_or_default = true;
            stream.push_back(tb(Tok::ElseSeparator));
            return;
        }
        if (starts_with_directive(body, "判断结束")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch) {
                fail("多余的 '判断结束'，找不到匹配的 '判断开始'");
                return;
            }
            if (!stack.back().seen_else_or_default) {
                stream.push_back(tb(Tok::CaseBranchEnd));
                stream.push_back(tb(Tok::DefaultSeparator));
            }
            stack.pop_back();
            stream.push_back(tb(Tok::DefaultBranchEnd));
            stream.push_back(tb(Tok::SwitchEnd));
            return;
        }
        if (starts_with_directive(body, "默认")) {
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch ||
                stack.back().seen_else_or_default) {
                fail("'默认' 必须位于 '判断' 块内且只能出现一次");
                return;
            }
            stack.back().seen_else_or_default = true;
            stream.push_back(tb(Tok::CaseBranchEnd));
            stream.push_back(tb(Tok::DefaultSeparator));
            return;
        }

        // 2. Control-flow headers & loop tails (pending rows with exact block tag)
        if (starts_with_directive(body, "如果真")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::IfTrue, loc.line, false, 0u});
            const std::string norm =
                normalize_call_parens("如果真", body.substr(std::string_view("如果真").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::IfTrueStatement), 1u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        if (starts_with_directive(body, "如果")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::If, loc.line, false, 0u});
            const std::string norm =
                normalize_call_parens("如果", body.substr(std::string_view("如果").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::IfStatement), 0u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        if (starts_with_directive(body, "判断开始")) {
            stack.push_back(ControlFrame{ControlFrame::Kind::Switch, loc.line, false, 0u});
            stream.push_back(tb(Tok::SwitchBegin));
            const std::string norm =
                normalize_call_parens("判断", body.substr(std::string_view("判断开始").size()));
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CaseStatement), 2u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }
        // Note: must check loop keywords before "判断" because "判断循环首/尾" starts with "判断"!
        struct LoopSpec {
            std::string_view head;
            std::string_view tail;
            uint32_t head_cmd;
            uint32_t tail_cmd;
        };
        static constexpr LoopSpec kLoops[] = {
            {"计次循环首", "计次循环尾", 7u, 8u},
            {"判断循环首", "判断循环尾", 3u, 4u},
            {"循环判断首", "循环判断尾", 5u, 6u},
            {"变量循环首", "变量循环尾", 9u, 10u},
        };
        for (const auto& lp : kLoops) {
            if (starts_with_directive(body, lp.head)) {
                stack.push_back(ControlFrame{ControlFrame::Kind::Loop, loc.line, false, lp.tail_cmd});
                const std::string norm = normalize_call_parens(lp.head, body.substr(lp.head.size()));
                const uint32_t off = static_cast<uint32_t>(stream.size());
                append_pending_row(stream, tb(Tok::LoopBegin), lp.head_cmd, 0u, 0x0040u, norm, comment);
                smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
                return;
            }
            if (starts_with_directive(body, lp.tail)) {
                if (stack.empty() || stack.back().kind != ControlFrame::Kind::Loop ||
                    stack.back().expected_tail_cmd != lp.tail_cmd) {
                    fail("循环尾 '" + std::string(lp.tail) + "' 与当前循环首不匹配");
                    return;
                }
                stack.pop_back();
                stream.push_back(tb(Tok::LoopBodyEnd));
                const std::string norm = normalize_call_parens(lp.tail, body.substr(lp.tail.size()));
                const uint32_t off = static_cast<uint32_t>(stream.size());
                append_pending_row(stream, tb(Tok::LoopTail), lp.tail_cmd, 0u, 0x0040u, norm, comment);
                smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
                return;
            }
        }
        if (starts_with_directive(body, "判断")) {
            const std::string norm =
                normalize_call_parens("判断", body.substr(std::string_view("判断").size()));
            if (stack.empty() || stack.back().kind != ControlFrame::Kind::Switch) {
                // First bare `判断 (...)` opens a Switch block (matches source_export output).
                stack.push_back(ControlFrame{ControlFrame::Kind::Switch, loc.line, false, 0u});
                stream.push_back(tb(Tok::SwitchBegin));
            } else {
                stream.push_back(tb(Tok::CaseBranchEnd));
            }
            const uint32_t off = static_cast<uint32_t>(stream.size());
            append_pending_row(stream, tb(Tok::CaseStatement), 2u, 0u, 0x0040u, norm, comment);
            smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
            return;
        }

        // 3. Modern structured statements (.尝试 / .出错 / .尝试结束 / .并发 / .并发结束)
        std::string stmt_text = code;
        if (starts_with_directive(body, "尝试结束")) {
            stmt_text = normalize_call_parens("_尝试结束", body.substr(std::string_view("尝试结束").size()));
        } else if (starts_with_directive(body, "尝试")) {
            stmt_text = normalize_call_parens("尝试", body.substr(std::string_view("尝试").size()));
        } else if (starts_with_directive(body, "出错")) {
            stmt_text = normalize_call_parens("出错", body.substr(std::string_view("出错").size()));
        } else if (starts_with_directive(body, "并发结束")) {
            stmt_text = normalize_call_parens("_并发结束", body.substr(std::string_view("并发结束").size()));
        } else if (starts_with_directive(body, "并发")) {
            stmt_text = normalize_call_parens("并发", body.substr(std::string_view("并发").size()));
        } else if (!had_dot) {
            // Normalize bare keyword statements without parens (e.g. `返回 42`, `返回`, `跳出循环`, `到循环尾`, `结束`).
            static constexpr std::string_view kBareKeywords[] = {
                "返回", "跳出循环", "到循环尾", "结束",
            };
            for (const std::string_view kw : kBareKeywords) {
                if (starts_with_directive(body, kw)) {
                    const std::string_view tail = trim_sv(body.substr(kw.size()));
                    if (tail.empty() ||
                        (tail.front() != '(' && !tail.starts_with("\xEF\xBC\x88") &&
                         tail.front() != '=' && !tail.starts_with("\xEF\xBC\x9D"))) {
                        stmt_text = normalize_call_parens(kw, tail);
                    }
                    break;
                }
            }
        }

        const uint32_t off = static_cast<uint32_t>(stream.size());
        append_pending_row(stream, tb(Tok::CallStatement), 0u,
                           eobjparse::program::CallLibrary::kPendingText,
                           0x0040u, stmt_text, comment);
        smap.add_statement(handler_id, off, loc, static_cast<uint32_t>(stream.size() - off));
    }

    void finalize(eobjparse::sections::Handler& h,
                  const std::string& rel_file,
                  std::vector<EzDiagnostic>& diags,
                  bool& ok) {
        if (!stack.empty()) {
            ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{rel_file, stack.back().open_line, 1u},
                "E2102",
                "子程序 \"" + h.name + "\" 存在未闭合的控制块",
                true,
            });
            return;
        }
        h.code = {};
        if (stream.empty()) return;
        h.code.statements = std::move(stream);
        if (!eobjparse::program::ReindexHandlerBlocks(h.code)) {
            ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{rel_file, 1u, 1u},
                "E2103",
                "子程序 \"" + h.name + "\" 语句流重建索引失败",
                true,
            });
            return;
        }
        h.code.offsets = eobjparse::program::DecodeStatementOffsets(h.code.statementOffsets);
    }
};

// UI Form Export & Import Helpers (AlGUI + Win32)

void add_str_field(yyjson_mut_doc* doc, yyjson_mut_val* obj, const char* key, std::string_view val) {
    yyjson_mut_obj_add_strncpy(doc, obj, key, val.data(), val.size());
}

void build_win32_menu_json_tree(yyjson_mut_doc* doc,
                                yyjson_mut_val* arr,
                                const std::vector<eobjparse::sections::FormMenu>& menus,
                                size_t& idx,
                                int32_t parent_level) {
    while (idx < menus.size()) {
        const auto& m = menus[idx];
        if (m.level <= parent_level) break;
        const int32_t my_level = m.level;
        ++idx;

        yyjson_mut_val* node = yyjson_mut_obj(doc);
        if (!m.name.empty()) add_str_field(doc, node, "name", m.name);
        if (!m.caption.empty()) add_str_field(doc, node, "caption", m.caption);
        if (m.hotKey != 0) yyjson_mut_obj_add_uint(doc, node, "hotKey", m.hotKey);
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Checked)) {
            yyjson_mut_obj_add_bool(doc, node, "checked", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Disabled)) {
            yyjson_mut_obj_add_bool(doc, node, "disabled", true);
        }
        if (edk::form::HasMenuFlag(m.flags, edk::form::MenuFlag::Hidden)) {
            yyjson_mut_obj_add_bool(doc, node, "visible", false);
        }
        if (!m.remark.empty()) add_str_field(doc, node, "remark", m.remark);

        if (idx < menus.size() && menus[idx].level > my_level) {
            yyjson_mut_val* children = yyjson_mut_arr(doc);
            build_win32_menu_json_tree(doc, children, menus, idx, my_level);
            if (yyjson_mut_arr_size(children) > 0) {
                yyjson_mut_obj_add_val(doc, node, "children", children);
            }
        }
        yyjson_mut_arr_append(arr, node);
    }
}

void flatten_win32_menus_from_json(yyjson_val* arr,
                                   int32_t level,
                                   uint32_t menu_dt,
                                   std::vector<eobjparse::sections::FormMenu>& out,
                                   const std::function<uint32_t(uint32_t)>& alloc_id) {
    if (!arr || !yyjson_is_arr(arr)) return;
    size_t idx = 0, max = 0;
    yyjson_val* item = nullptr;
    yyjson_arr_foreach(arr, idx, max, item) {
        if (!yyjson_is_obj(item)) continue;
        eobjparse::sections::FormMenu m;
        m.id = alloc_id(edk::ids::kKindFormMenu);
        m.dataType = menu_dt ? menu_dt : edk::ids::kFormMenuDataType;
        m.name = get_json_str(item, "name");
        m.caption = get_json_str(item, "caption");
        m.remark = get_json_str(item, "remark");
        m.hotKey = static_cast<uint32_t>(std::max<int32_t>(0, get_json_i32(item, "hotKey", 0)));
        m.level = level;
        if (get_json_bool(item, "checked", false)) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Checked);
        }
        bool disabled = get_json_bool(item, "disabled", false);
        if (yyjson_val* ev = yyjson_obj_get(item, "enabled"); ev && yyjson_is_bool(ev)) {
            disabled = !yyjson_get_bool(ev);
        }
        if (disabled) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Disabled);
        }
        if (!get_json_bool(item, "visible", true)) {
            m.flags |= static_cast<uint32_t>(edk::form::MenuFlag::Hidden);
        }
        m.complete = true;
        out.push_back(std::move(m));
        if (yyjson_val* children = yyjson_obj_get(item, "children")) {
            flatten_win32_menus_from_json(children, level + 1, menu_dt, out, alloc_id);
        }
    }
}

void collect_algui_units_from_json(yyjson_val* arr,
                                   size_t parent_idx,
                                   std::vector<eobjparse::sections::FormUnit>& units,
                                   std::unordered_set<std::string>& seen_names,
                                   const std::function<uint32_t(uint32_t)>& alloc_id,
                                   const std::function<uint32_t(std::string_view)>& resolve_ext_type,
                                   unsigned depth = 0) {
    if (!arr || !yyjson_is_arr(arr) || depth > 64 || parent_idx >= units.size()) return;
    size_t idx = 0, max = 0;
    yyjson_val* node = nullptr;
    yyjson_arr_foreach(arr, idx, max, node) {
        if (!yyjson_is_obj(node)) continue;
        std::string name = get_json_str(node, "name");
        if (name.empty()) name = get_json_str(node, "id");
        size_t next_parent_idx = parent_idx;
        if (!name.empty() && seen_names.insert(name).second) {
            eobjparse::sections::FormUnit u;
            u.id = alloc_id(edk::ids::kKindFormUnit);
            u.name = std::move(name);
            u.parent = units[parent_idx].id;
            u.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
            if (yyjson_val* rect = yyjson_obj_get(node, "rect");
                rect && yyjson_is_arr(rect) && yyjson_arr_size(rect) == 4) {
                auto arr_i32 = [&](size_t ri) -> int32_t {
                    yyjson_val* v = yyjson_arr_get(rect, ri);
                    return (v && yyjson_is_num(v)) ? static_cast<int32_t>(yyjson_get_num(v)) : 0;
                };
                u.left = arr_i32(0);
                u.top = arr_i32(1);
                u.width = arr_i32(2);
                u.height = arr_i32(3);
            }
            if (resolve_ext_type) {
                const std::string tag = get_json_str(node, "type");
                if (!tag.empty()) {
                    const std::string_view canon = eobjparse::universal::canonical_tag(tag);
                    u.dataType = resolve_ext_type(canon);
                    if (u.dataType == 0u && canon != tag) {
                        u.dataType = resolve_ext_type(tag);
                    }
                }
            }
            u.cursorData.resize(4u);
            u.complete = true;
            const uint32_t uid = u.id;
            next_parent_idx = units.size();
            units.push_back(std::move(u));
            units[parent_idx].childIds.push_back(uid);
        }
        if (yyjson_val* children = yyjson_obj_get(node, "children")) {
            collect_algui_units_from_json(children, next_parent_idx, units, seen_names, alloc_id, resolve_ext_type, depth + 1);
        }
        if (yyjson_val* pages = yyjson_obj_get(node, "pages")) {
            collect_algui_units_from_json(pages, next_parent_idx, units, seen_names, alloc_id, resolve_ext_type, depth + 1);
        }
    }
}

void populate_win32_unit_from_json(yyjson_val* node,
                                   bool is_root,
                                   uint32_t parent_id,
                                   const std::string& form_name,
                                   uint32_t win32_root_dt,
                                   size_t project_lib_count,
                                   bool lenient_unknown_types,
                                   const std::filesystem::path& root_dir,
                                   std::vector<eobjparse::sections::FormUnit>& units,
                                   const std::function<uint32_t(uint32_t)>& alloc_id,
                                   const std::function<uint32_t(std::string_view)>& resolve_ext_type,
                                   const std::string& ui_rel,
                                   bool strict_win32_blobs,
                                   std::vector<EzDiagnostic>& diags,
                                   bool& ok,
                                   unsigned depth = 0) {
    if (!node || !yyjson_is_obj(node) || depth > 64) return;
    const size_t my_idx = units.size();
    eobjparse::sections::FormUnit u;
    u.id = alloc_id(is_root ? edk::ids::kKindUnit : edk::ids::kKindFormUnit);
    u.name = get_json_str(node, "name");
    if (u.name.empty()) {
        u.name = is_root ? form_name : ("组件" + std::to_string(my_idx));
    }
    u.remark = get_json_str(node, "remark");
    u.tag = get_json_str(node, "tag");
    u.parent = parent_id;
    u.tabIndex = get_json_i32(node, "tabIndex", is_root ? -1 : 0);
    if (yyjson_val* rect = yyjson_obj_get(node, "rect"); rect && yyjson_is_arr(rect) && yyjson_arr_size(rect) == 4) {
        auto arr_i32 = [&](size_t ri, int32_t def) -> int32_t {
            yyjson_val* v = yyjson_arr_get(rect, ri);
            if (!v || !yyjson_is_num(v)) return def;
            return static_cast<int32_t>(yyjson_get_num(v));
        };
        u.left = arr_i32(0, 0);
        u.top = arr_i32(1, 0);
        u.width = arr_i32(2, is_root ? 380 : 80);
        u.height = arr_i32(3, is_root ? 250 : 32);
    } else {
        u.left = get_json_i32(node, "left", is_root ? 50 : 0);
        u.top = get_json_i32(node, "top", is_root ? 50 : 0);
        u.width = get_json_i32(node, "width", is_root ? 380 : 80);
        u.height = get_json_i32(node, "height", is_root ? 250 : 32);
    }
    if (get_json_bool(node, "visible", true)) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Visible);
    }
    bool disabled = get_json_bool(node, "disabled", false);
    if (yyjson_val* ev = yyjson_obj_get(node, "enabled"); ev && yyjson_is_bool(ev)) {
        disabled = !yyjson_get_bool(ev);
    }
    if (disabled) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::Disabled);
    }
    if (get_json_bool(node, "tabStop", false)) {
        u.flags |= static_cast<uint32_t>(edk::form::UnitFlag::TabStop);
    }
    // Load optional @file: sidecar binary blob into FormUnit::properties
    std::string blob_ref = get_json_str(node, "legacyBlob");
    if (blob_ref.empty()) blob_ref = get_json_str(node, "opaqueBlob");
    if (blob_ref.starts_with("@file:")) {
        const std::string rel_blob = normalize_posix_path(blob_ref.substr(6));
        if (!is_safe_project_rel_path(rel_blob)) {
            if (strict_win32_blobs) ok = false;
            diags.push_back(EzDiagnostic{
                SourceLocation{ui_rel, 1, 1},
                strict_win32_blobs ? "E2203" : "W2001",
                "不安全的窗体二进制属性路径: " + rel_blob,
                strict_win32_blobs,
            });
        } else {
            std::string berr;
            if (!read_binary_file(root_dir / utf8_to_fs_path(rel_blob), u.properties, &berr)) {
                if (strict_win32_blobs) ok = false;
                diags.push_back(EzDiagnostic{
                    SourceLocation{ui_rel, 1, 1},
                    strict_win32_blobs ? "E2203" : "W2001",
                    berr,
                    strict_win32_blobs,
                });
            }
        }
    }
    const std::string type_name = get_json_str(node, "type");
    const bool is_placeholder_type = type_name.empty() || type_name.starts_with("组件_");
    // 纯文本类型优先：按当前工程实际支持库槽位动态解析，彻底避免旧 dataType 固定槽位号随支持库增删漂移。
    if (is_root) {
        u.dataType = win32_root_dt;
    } else if (!is_placeholder_type && resolve_ext_type) {
        u.dataType = resolve_ext_type(type_name);
    }
    if (u.dataType == 0u && is_placeholder_type) {
        uint32_t legacy_dt = 0u;
        if (yyjson_val* dt_v = yyjson_obj_get(node, "dataType")) {
            if (yyjson_is_uint(dt_v)) {
                legacy_dt = static_cast<uint32_t>(yyjson_get_uint(dt_v));
            } else if (yyjson_is_sint(dt_v) && yyjson_get_sint(dt_v) > 0) {
                legacy_dt = static_cast<uint32_t>(yyjson_get_sint(dt_v));
            }
        }
        const uint32_t slot_1b = legacy_dt >> 16u;
        if (legacy_dt != 0u && slot_1b >= 1u && static_cast<size_t>(slot_1b) <= project_lib_count) {
            u.dataType = legacy_dt;
        }
    }
    if (u.dataType == 0u) {
        if (!lenient_unknown_types) ok = false;
        diags.push_back(EzDiagnostic{
            SourceLocation{ui_rel, 1, 1},
            "E2205",
            "找不到组件类型「" + (type_name.empty() ? std::string("窗口") : type_name) +
                "」（组件 " + u.name + "），请确认工程已引用对应支持库",
            !lenient_unknown_types,
        });
    }
    if (u.cursorData.empty()) {
        u.cursorData.resize(4u);
    }
    u.complete = true;
    const uint32_t my_id = u.id;
    units.push_back(std::move(u));

    if (yyjson_val* children = yyjson_obj_get(node, "children"); children && yyjson_is_arr(children)) {
        struct ChildEntry {
            uint32_t id = 0;
            int32_t tab_page = 0;
        };
        std::vector<ChildEntry> child_entries;
        bool has_tab_pages = false;
        int32_t max_tab_page = 0;
        size_t i = 0, max = 0;
        yyjson_val* child = nullptr;
        yyjson_arr_foreach(children, i, max, child) {
            const size_t child_idx = units.size();
            populate_win32_unit_from_json(
                child, false, my_id, form_name, win32_root_dt, project_lib_count, lenient_unknown_types,
                root_dir, units, alloc_id, resolve_ext_type, ui_rel, strict_win32_blobs, diags, ok, depth + 1);
            if (child_idx < units.size()) {
                int32_t tp = 0;
                if (yyjson_val* tpv = yyjson_obj_get(child, "tabPage"); tpv && yyjson_is_num(tpv)) {
                    tp = std::max<int32_t>(0, static_cast<int32_t>(yyjson_get_num(tpv)));
                    has_tab_pages = true;
                    if (tp > max_tab_page) max_tab_page = tp;
                }
                child_entries.push_back(ChildEntry{units[child_idx].id, tp});
            }
        }
        if (has_tab_pages) {
            for (int32_t p = 0; p <= max_tab_page; ++p) {
                if (p > 0) units[my_idx].childIds.push_back(0u);
                for (const auto& ce : child_entries) {
                    if (ce.tab_page == p) units[my_idx].childIds.push_back(ce.id);
                }
            }
        } else {
            for (const auto& ce : child_entries) {
                units[my_idx].childIds.push_back(ce.id);
            }
        }
    }
}

bool build_and_write_form_ui(const eobjparse::Project& proj,
                             const eobjparse::sections::Form& form,
                             const std::filesystem::path& out_dir,
                             const std::string& src_dir,
                             const std::string& forms_dir,
                             const ExportEzOptions& opts,
                             std::string* err) {
    const std::string stem = sanitize_filename_component(form.name, "Form");
    std::string paired_asm;
    if (const auto* a = proj.program.FindAssembly(form.record.assemblyId)) {
        paired_asm = a->name;
    }

    yyjson_mut_doc* doc = yyjson_mut_doc_new(nullptr);
    if (!doc) {
        if (err) *err = "分配 JSON 文档失败";
        return false;
    }
    yyjson_mut_val* root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_uint(doc, root, "version", 1);

    const auto algui_info = eobjparse::universal::describe(form);
    const bool is_algui = (algui_info.id != 0);

    if (is_algui) {
        add_str_field(doc, root, "backend", "algui");
        add_str_field(doc, root, "kind", algui_info.page ? "algui_page" : "algui_window");
        add_str_field(doc, root, "name", form.name);
        if (!paired_asm.empty()) add_str_field(doc, root, "assembly", paired_asm);

        yyjson_doc* layout_doc = nullptr;
        if (const auto* lc = eobjparse::universal::layout(proj.resource, form)) {
            const std::string_view lt = strip_bom(lc->decodedValue.text);
            layout_doc = yyjson_read_opts(const_cast<char*>(lt.data()), lt.size(),
                                          kJsoncReadFlags, nullptr, nullptr);
        }
        yyjson_mut_val* win_obj = nullptr;
        if (layout_doc) {
            yyjson_val* lroot = yyjson_doc_get_root(layout_doc);
            if (yyjson_val* lw = (lroot && yyjson_is_obj(lroot)) ? yyjson_obj_get(lroot, "window") : nullptr;
                lw && yyjson_is_obj(lw)) {
                win_obj = yyjson_val_mut_copy(doc, lw);
            } else if (lroot && yyjson_is_obj(lroot)) {
                win_obj = yyjson_val_mut_copy(doc, lroot);
            }
            yyjson_doc_free(layout_doc);
        }
        if (!win_obj) {
            win_obj = yyjson_mut_obj(doc);
            add_str_field(doc, win_obj, "title", form.name);
        }
        yyjson_mut_obj_add_val(doc, root, "window", win_obj);

        if (const auto* sc = eobjparse::universal::style(proj.resource, form);
            sc && !sc->decodedValue.text.empty()) {
            add_str_field(doc, root, "styleCss", sc->decodedValue.text);
        }
    } else {
        // Win32 form
        add_str_field(doc, root, "backend", "win32");
        add_str_field(doc, root, "kind", "win32_form");
        add_str_field(doc, root, "name", form.name);
        if (!paired_asm.empty()) add_str_field(doc, root, "assembly", paired_asm);

        yyjson_mut_val* win_obj = yyjson_mut_obj(doc);
        auto emit_unit = [&](auto&& self, const eobjparse::sections::FormUnit& u, bool is_root,
                             std::optional<int32_t> tab_page) -> yyjson_mut_val* {
            yyjson_mut_val* obj = is_root ? win_obj : yyjson_mut_obj(doc);
            if (!is_root) {
                const std::string tname = type_name_from_id(u.dataType, proj, opts.resolve_type_name);
                add_str_field(doc, obj, "type", tname.empty() ? "组件" : tname);
                add_str_field(doc, obj, "name", u.name);
            }
            if (u.complete) {
                yyjson_mut_val* rect = yyjson_mut_arr(doc);
                yyjson_mut_arr_add_sint(doc, rect, u.left);
                yyjson_mut_arr_add_sint(doc, rect, u.top);
                yyjson_mut_arr_add_sint(doc, rect, u.width);
                yyjson_mut_arr_add_sint(doc, rect, u.height);
                yyjson_mut_obj_add_val(doc, obj, "rect", rect);
                if (!edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible)) {
                    yyjson_mut_obj_add_bool(doc, obj, "visible", false);
                }
                if (edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled)) {
                    yyjson_mut_obj_add_bool(doc, obj, "disabled", true);
                }
                if (edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::TabStop)) {
                    yyjson_mut_obj_add_bool(doc, obj, "tabStop", true);
                }
                if (u.tabIndex != 0) yyjson_mut_obj_add_sint(doc, obj, "tabIndex", u.tabIndex);
                if (!u.tag.empty()) add_str_field(doc, obj, "tag", u.tag);
            }
            if (tab_page.has_value()) {
                yyjson_mut_obj_add_sint(doc, obj, "tabPage", *tab_page);
            }
            if (!u.remark.empty()) add_str_field(doc, obj, "remark", u.remark);

            if (opts.write_win32_blobs && !u.properties.empty()) {
                const std::string uname = sanitize_filename_component(
                    u.name.empty() ? (is_root ? "root" : ("unit_" + std::to_string(u.id))) : u.name,
                    "unit");
                const std::string blob_rel = forms_dir + "/" + stem + "." + uname + ".win32.bin";
                if (!write_bytes_file(out_dir / utf8_to_fs_path(blob_rel),
                                      u.properties.data(), u.properties.size(), err)) {
                    return nullptr;
                }
                const std::string ref = "@file:" + blob_rel;
                add_str_field(doc, obj, "legacyBlob", ref);
            }

            if (!u.childIds.empty()) {
                const bool has_tab_seps =
                    std::find(u.childIds.begin(), u.childIds.end(), 0u) != u.childIds.end();
                int32_t cur_tab_page = 0;
                yyjson_mut_val* children = yyjson_mut_arr(doc);
                for (uint32_t cid : u.childIds) {
                    if (cid == 0u) {
                        ++cur_tab_page;
                        continue;
                    }
                    for (const auto& cand : form.units) {
                        if (cand.id == cid) {
                            yyjson_mut_val* cobj = self(
                                self, cand, false,
                                has_tab_seps ? std::optional<int32_t>(cur_tab_page) : std::nullopt);
                            if (!cobj) return nullptr;
                            yyjson_mut_arr_append(children, cobj);
                            break;
                        }
                    }
                }
                if (yyjson_mut_arr_size(children) > 0) {
                    yyjson_mut_obj_add_val(doc, obj, "children", children);
                }
            }
            return obj;
        };

        if (!form.units.empty()) {
            std::unordered_set<uint32_t> referenced_children;
            for (const auto& u : form.units) {
                for (uint32_t cid : u.childIds) {
                    if (cid != 0) referenced_children.insert(cid);
                }
            }
            if (!emit_unit(emit_unit, form.units.front(), true, std::nullopt)) {
                yyjson_mut_doc_free(doc);
                return false;
            }
            // Attach any orphan non-root units directly under window.children
            yyjson_mut_val* existing_children = yyjson_mut_obj_get(win_obj, "children");
            for (size_t ui = 1; ui < form.units.size(); ++ui) {
                if (referenced_children.contains(form.units[ui].id)) continue;
                if (!existing_children) {
                    existing_children = yyjson_mut_arr(doc);
                    yyjson_mut_obj_add_val(doc, win_obj, "children", existing_children);
                }
                yyjson_mut_val* cobj = emit_unit(emit_unit, form.units[ui], false, std::nullopt);
                if (!cobj) {
                    yyjson_mut_doc_free(doc);
                    return false;
                }
                yyjson_mut_arr_append(existing_children, cobj);
            }
        }
        yyjson_mut_obj_add_val(doc, root, "window", win_obj);

        if (!form.menus.empty()) {
            yyjson_mut_val* menus_arr = yyjson_mut_arr(doc);
            size_t midx = 0;
            build_win32_menu_json_tree(doc, menus_arr, form.menus, midx, -1);
            if (yyjson_mut_arr_size(menus_arr) > 0) {
                yyjson_mut_obj_add_val(doc, root, "menus", menus_arr);
            }
        }
    }

    const std::string ui_json = serialize_mut_doc(doc, true);
    yyjson_mut_doc_free(doc);

    if (opts.prefer_ui_dsl) {
        UiConvertOptions conv_opts;
        conv_opts.pretty = true;
        conv_opts.default_backend = is_algui ? "algui" : "win32";
        const auto conv = json_to_eui(ui_json, conv_opts);
        if (conv.ok) {
            return write_text_file(out_dir / utf8_to_fs_path(src_dir + "/" + stem + ".ui.ez"),
                                   conv.output, err);
        }
    }
    return write_text_file(out_dir / utf8_to_fs_path(src_dir + "/" + stem + ".ui.json"), ui_json, err);
}

} // namespace

// 1. export_project_to_ez_dir

bool export_project_to_ez_dir(const eobjparse::Project& proj,
                              const std::filesystem::path& out_dir,
                              const ExportEzOptions& opts,
                              std::string* err,
                              ExportEzResult* out_result) {
    if (out_result) *out_result = ExportEzResult{};
    std::error_code ec;
    std::filesystem::create_directories(out_dir, ec);
    if (ec) {
        if (err) *err = "无法创建输出目录: " + fs_path_to_utf8(out_dir);
        return false;
    }

    // Collect hidden AlGUI layout/style constant IDs so they are NOT duplicated into consts.const.ez.
    std::unordered_set<uint32_t> algui_internal_const_ids;
    for (const auto& form : proj.resource.forms) {
        const auto w = eobjparse::universal::describe(form);
        if (w.id != 0) {
            if (w.layoutId != 0) algui_internal_const_ids.insert(w.layoutId);
            if (w.styleId != 0) algui_internal_const_ids.insert(w.styleId);
        }
    }

    // 1. Build *.eproj manifest
    EzManifest manifest;
    if (opts.manifest_override) {
        manifest = *opts.manifest_override;
    } else {
        manifest.standard = "e26";
        manifest.name = strip_all_nuls(proj.userInfo.programName);
        if (manifest.name.empty()) manifest.name = "EasyProject";
        manifest.target = proj.hasSystemInfo ? proj.systemInfo.target
                                             : eobjparse::sections::CompileTarget::UniversalApp;
        manifest.version = EzVersion{
            proj.userInfo.major, proj.userInfo.minor, proj.userInfo.build, proj.userInfo.revision};
        if (manifest.version.major == 0 && manifest.version.minor == 0 &&
            manifest.version.build == 0 && manifest.version.revision == 0) {
            manifest.version.major = 1;
        }
        manifest.metadata.author = strip_all_nuls(proj.userInfo.author);
        manifest.metadata.email = strip_all_nuls(proj.userInfo.email);
        manifest.metadata.homepage = strip_all_nuls(proj.userInfo.homepage);
        manifest.metadata.copyright = strip_all_nuls(proj.userInfo.copyright);
        manifest.metadata.description = strip_all_nuls(proj.userInfo.programDescription);
        manifest.metadata.debug_args = strip_all_nuls(proj.program.debugCommand);

        if (const auto* main_h = proj.program.FindHandler(proj.program.mainMethod)) {
            manifest.entry.subprogram = strip_all_nuls(main_h->name);
        } else {
            for (const auto& h : proj.program.handlers) {
                const std::string clean_h = strip_all_nuls(h.name);
                if (clean_h == "_启动子程序") {
                    manifest.entry.subprogram = clean_h;
                    break;
                }
            }
        }
        if (!proj.resource.forms.empty() &&
            (manifest.target == eobjparse::sections::CompileTarget::WindowsForm ||
             manifest.target == eobjparse::sections::CompileTarget::UniversalApp)) {
            for (const auto& f : proj.resource.forms) {
                const std::string clean_f = strip_all_nuls(f.name);
                if (clean_f == "_启动窗口") {
                    manifest.entry.window = clean_f;
                    break;
                }
            }
            if (manifest.entry.window.empty()) {
                manifest.entry.window = strip_all_nuls(proj.resource.forms.front().name);
            }
        }

        // Real project dependencies: normalize core slot 0 (krnln/ert) -> "ert" for e26.
        bool emitted_core = false;
        for (size_t i = 0; i < proj.program.libraries.size(); ++i) {
            const auto& lib = proj.program.libraries[i];
            if (is_core_library_ref(lib)) {
                if (!emitted_core) {
                    manifest.libraries.push_back(EzLibraryRef{"ert", "", "", false});
                    emitted_core = true;
                }
                continue;
            }
            EzLibraryRef lr;
            lr.stem = eobjparse::library_identity::stem(lib.file.empty() ? lib.name : lib.file);
            lr.guid = lib.guid;
            if (lib.major > 0 || lib.minor > 0) {
                lr.min_version = std::to_string(lib.major) + "." + std::to_string(lib.minor);
            }
            if (!lr.stem.empty()) manifest.libraries.push_back(std::move(lr));
        }
        if (!emitted_core) {
            manifest.libraries.insert(manifest.libraries.begin(), EzLibraryRef{"ert", "", "", false});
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

        if (!proj.moduleRecords.modules.empty()) {
            for (const auto& mod : proj.moduleRecords.modules) {
                EzModuleRef mr;
                mr.path = normalize_posix_path(mod.path.empty() ? mod.name : mod.path);
                if (!mod.name.empty() && mod.name != mr.path) mr.alias = mod.name;
                mr.re_export = (!mod.legacy && ((mod.flags & 1u) != 0u || mod.hidden));
                if (!mr.path.empty()) manifest.modules.push_back(std::move(mr));
            }
        }
    }

    if (!opts.source_dir.empty()) manifest.source_dir = opts.source_dir;
    if (!opts.forms_dir.empty()) manifest.forms_dir = opts.forms_dir;
    if (!opts.assets_dir.empty()) manifest.assets_dir = opts.assets_dir;

    if (!manifest.source_dir.empty() && !is_safe_project_rel_path(manifest.source_dir)) {
        if (err) *err = "不安全的 sourceDir 路径: " + manifest.source_dir;
        return false;
    }
    if (!manifest.forms_dir.empty() && !is_safe_project_rel_path(manifest.forms_dir)) {
        if (err) *err = "不安全的 formsDir 路径: " + manifest.forms_dir;
        return false;
    }
    if (!manifest.assets_dir.empty() && !is_safe_project_rel_path(manifest.assets_dir)) {
        if (err) *err = "不安全的 assetsDir 路径: " + manifest.assets_dir;
        return false;
    }

    const std::string src_dir = manifest.effective_source_dir();
    const std::string forms_dir = manifest.effective_forms_dir();
    const std::string assets_dir = manifest.effective_assets_dir();

    if (!opts.manifest_override && opts.write_assets && !proj.program.programIcon.empty()) {
        const std::string icon_rel = assets_dir + "/app.ico";
        if (!write_bytes_file(out_dir / utf8_to_fs_path(icon_rel),
                              proj.program.programIcon.data(),
                              proj.program.programIcon.size(), err)) {
            return false;
        }
        manifest.metadata.icon = "@file:" + icon_rel;
    }

    std::filesystem::path target_manifest_path = opts.manifest_path;
    if (target_manifest_path.empty()) {
        target_manifest_path = out_dir / utf8_to_fs_path(default_eproj_filename(manifest.name));
    } else if (target_manifest_path.is_relative() && !target_manifest_path.has_parent_path()) {
        target_manifest_path = out_dir / target_manifest_path;
    }

    if (!save_ez_manifest_file(target_manifest_path, manifest, err)) {
        return false;
    }
    if (out_result) {
        out_result->manifest_path = target_manifest_path;
    }

    // 2. Assemblies (Ordinary -> <src_dir>/<name>.ez, Class -> <src_dir>/<name>.cls.ez, Window -> <src_dir>/<stem>.win.ez)
    std::vector<const eobjparse::sections::Assembly*> sorted_asms;
    sorted_asms.reserve(proj.program.assemblies.size());
    for (const auto& a : proj.program.assemblies) sorted_asms.push_back(&a);
    std::sort(sorted_asms.begin(), sorted_asms.end(),
              [](const auto* a, const auto* b) { return a->name < b->name; });

    auto fmt_type = [&](uint32_t tid) { return type_name_from_id(tid, proj, opts.resolve_type_name); };

    for (const auto* a : sorted_asms) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        if (a->IsClass()) {
            const std::string base = (a->baseClass != 0 && a->baseClass != 0xFFFFFFFFu)
                                         ? fmt_type(a->baseClass)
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
            out << ".程序集变量 " << v.name << ", " << fmt_type(v.type)
                << ", " << ((v.flags & 0x0100u) ? "公开" : "")
                << ", " << format_array_bounds_spec(v);
            if (!v.remark.empty()) out << ", " << v.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, v.id, a->id, "    ");
        }

        // Preserve order in a->members, plus any handlers linked via h.assembly == a->id not in members.
        std::vector<const eobjparse::sections::Handler*> asm_handlers;
        std::unordered_set<uint32_t> seen_hids;
        for (const uint32_t hid : a->members) {
            if (const auto* h = proj.program.FindHandler(hid); h && seen_hids.insert(h->id).second) {
                asm_handlers.push_back(h);
            }
        }
        for (const auto& h : proj.program.handlers) {
            if (h.assembly == a->id && seen_hids.insert(h.id).second) {
                asm_handlers.push_back(&h);
            }
        }

        for (const auto* h : asm_handlers) {
            out << "\n.子程序 " << h->name << ", " << fmt_type(h->resultType)
                << ", " << (h->IsPublic() ? "公开" : "");
            if (!h->remark.empty()) out << ", " << h->remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, h->id, 0, "    ");

            for (const auto& p : h->argumentVariables) {
                std::string mods;
                if (p.flags & 0x02u) mods += "参考";
                if (p.flags & 0x04u) { if (!mods.empty()) mods += " "; mods += "可空"; }
                if (p.flags & 0x08u) { if (!mods.empty()) mods += " "; mods += "数组"; }
                out << ".参数 " << p.name << ", " << fmt_type(p.type) << ", " << mods;
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, h->id, "    ");
            }

            for (const auto& l : h->localVariables) {
                out << ".局部变量 " << l.name << ", " << fmt_type(l.type)
                    << ", " << ((l.flags & 0x01u) ? "静态" : "")
                    << ", " << format_array_bounds_spec(l);
                if (!l.remark.empty()) out << ", " << l.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, l.id, h->id, "    ");
            }

            if (opts.render_handler_body) {
                const auto body_lines = opts.render_handler_body(proj, *a, *h);
                if (!body_lines.empty()) {
                    out << "\n";
                    for (const auto& ln : body_lines) {
                        out << ln << "\n";
                    }
                }
            }
        }

        std::string rel;
        if (a->IsClass()) {
            rel = src_dir + "/" + sanitize_filename_component(a->name, "Class") + ".cls.ez";
        } else if (a->IsWindow()) {
            const std::string stem = strip_window_assembly_prefix(a->name);
            rel = src_dir + "/" + sanitize_filename_component(stem, "Window") + ".win.ez";
        } else {
            rel = src_dir + "/" + sanitize_filename_component(a->name, "Assembly") + ".ez";
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(rel), out.str(), err)) {
            return false;
        }
    }

    // 3. Forms -> <src_dir>/<form>.ui.ez (or .ui.json) + optional <forms_dir>/*.win32.bin
    for (const auto& form : proj.resource.forms) {
        if (!build_and_write_form_ui(proj, form, out_dir, src_dir, forms_dir, opts, err)) {
            return false;
        }
    }

    // 4. Globals -> <src_dir>/globals.global.ez
    if (!proj.program.globals.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (const auto& g : proj.program.globals) {
            out << ".全局变量 " << g.name << ", " << fmt_type(g.type)
                << ", " << (((g.flags & 0x0100u) || (g.flags & 0x01u)) ? "公开" : "")
                << ", " << format_array_bounds_spec(g);
            if (!g.remark.empty()) out << ", " << g.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, g.id, 0, "    ");
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/globals.global.ez"), out.str(), err)) {
            return false;
        }
    }

    // 5. DataTypes -> <src_dir>/types.type.ez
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
                out << "    .成员 " << m.name << ", " << fmt_type(m.type)
                    << ", " << ((m.flags & 0x01u) ? "传址" : "")
                    << ", " << format_array_bounds_spec(m);
                if (!m.remark.empty()) out << ", " << m.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, m.id, dt.id, "        ");
            }
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/types.type.ez"), out.str(), err)) {
            return false;
        }
    }

    // 6. Constants / Resources -> <src_dir>/consts.const.ez + <assets_dir>/
    {
        std::ostringstream out;
        bool any_const = false;
        std::unordered_set<std::string> used_asset_paths;
        auto alloc_asset_rel = [&](std::string_view raw_name, std::string_view fallback, std::string_view ext) {
            const std::string base = sanitize_filename_component(raw_name, fallback);
            std::string rel = assets_dir + "/" + base + std::string(ext);
            for (int suffix = 2; used_asset_paths.contains(rel); ++suffix) {
                rel = assets_dir + "/" + base + "_" + std::to_string(suffix) + std::string(ext);
            }
            used_asset_paths.insert(rel);
            return rel;
        };
        for (const auto& rc : proj.resource.constants) {
            if (algui_internal_const_ids.contains(rc.id)) continue;
            if (!any_const) {
                out << ".版本 2\n\n";
                any_const = true;
            }
            const char* kw = ".常量";
            std::string val_text;
            if (rc.kind == edk::ids::ResourceKind::Picture || rc.kind == edk::ids::ResourceKind::Sound) {
                kw = (rc.kind == edk::ids::ResourceKind::Picture) ? ".图片" : ".声音";
                const uint8_t* bin_ptr = nullptr;
                size_t bin_size = 0u;
                if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Binary) {
                    bin_ptr = rc.decodedValue.binary.data();
                    bin_size = rc.decodedValue.binary.size();
                } else if (!rc.rawValue.empty()) {
                    bin_ptr = rc.rawValue.data();
                    bin_size = rc.rawValue.size();
                    if (bin_size >= 4u) {
                        const uint32_t declared =
                            static_cast<uint32_t>(bin_ptr[0]) |
                            (static_cast<uint32_t>(bin_ptr[1]) << 8u) |
                            (static_cast<uint32_t>(bin_ptr[2]) << 16u) |
                            (static_cast<uint32_t>(bin_ptr[3]) << 24u);
                        if (declared == bin_size - 4u) {
                            bin_ptr += 4u;
                            bin_size -= 4u;
                        }
                    }
                }
                if (opts.write_assets && bin_ptr && bin_size > 0u) {
                    const std::string ext = infer_asset_extension(bin_ptr, bin_size, rc.kind);
                    const std::string asset_rel = alloc_asset_rel(rc.name, "res", ext);
                    if (!write_bytes_file(out_dir / utf8_to_fs_path(asset_rel),
                                          bin_ptr, bin_size, err)) {
                        return false;
                    }
                    val_text = "\"@file:" + asset_rel + "\"";
                } else {
                    val_text = format_constant_literal(rc.decodedValue);
                }
            } else if (opts.write_assets &&
                       rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text) {
                const std::string& txt = rc.decodedValue.text;
                const bool externalize_text =
                    (rc.type & eobjparse::sections::kConstantLongTextFlag) != 0u ||
                    txt.size() > 200u ||
                    txt.find('\r') != std::string::npos ||
                    txt.find('\n') != std::string::npos ||
                    txt.find('"') != std::string::npos ||
                    txt.find('\0') != std::string::npos ||
                    txt.starts_with("@file:");
                if (externalize_text) {
                    const std::string asset_rel = alloc_asset_rel(rc.name, "const", ".txt");
                    if (!write_bytes_file(out_dir / utf8_to_fs_path(asset_rel),
                                          txt.data(), txt.size(), err)) {
                        return false;
                    }
                    val_text = "\"@file:" + asset_rel + "\"";
                } else {
                    val_text = format_constant_literal(rc.decodedValue);
                }
            } else {
                val_text = format_constant_literal(rc.decodedValue);
            }
            out << kw << " " << rc.name << ", " << val_text
                << ", " << (eobjparse::sections::IsConstantPublic(rc.type) ? "公开" : "");
            if (!rc.remark.empty()) out << ", " << rc.remark;
            out << "\n";
        }
        if (any_const) {
            if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/consts.const.ez"), out.str(), err)) {
                return false;
            }
        }
    }

    // 7. External Library Commands -> <src_dir>/extern.extern.ez
    if (!proj.program.dllCommands.empty()) {
        std::ostringstream out;
        out << ".版本 2\n\n";
        for (size_t i = 0; i < proj.program.dllCommands.size(); ++i) {
            const auto& cmd = proj.program.dllCommands[i];
            if (i > 0) out << "\n";
            out << ".DLL命令 " << cmd.name << ", " << fmt_type(cmd.returnType)
                << ", " << (cmd.IsPublic() ? "公开" : "");
            if (!cmd.remark.empty()) out << ", " << cmd.remark;
            out << "\n";
            emit_extended_attrs_for(out, proj.extendedAttributes, cmd.id, 0, "    ");
            if (!cmd.library.empty()) out << "    .DLL库 " << cmd.library << "\n";
            if (!cmd.api.empty())     out << "    .DLL入口 " << cmd.api << "\n";
            for (const auto& p : cmd.parameterList) {
                out << "    .DLL参数 " << p.name << ", " << fmt_type(p.type)
                    << ", " << ((p.flags & 0x02u) ? "传址" : "")
                    << ", " << ((p.flags & 0x08u) ? "数组" : "");
                if (!p.remark.empty()) out << ", " << p.remark;
                out << "\n";
                emit_extended_attrs_for(out, proj.extendedAttributes, p.id, cmd.id, "        ");
            }
        }
        if (!write_text_file(out_dir / utf8_to_fs_path(src_dir + "/extern.extern.ez"), out.str(), err)) {
            return false;
        }
    }

    return true;
}

// 2. load_ez_project_for_compile

bool load_ez_project_for_compile(const std::filesystem::path& dir_or_manifest,
                                 EzCompileLoadResult& out,
                                 const EzCompileLoadOptions& opts) {
    out = EzCompileLoadResult{};
    std::error_code ec;
    const bool is_reg = std::filesystem::is_regular_file(dir_or_manifest, ec) && !ec;
    ec.clear();
    const bool is_dir = !is_reg && std::filesystem::is_directory(dir_or_manifest, ec) && !ec;
    if (!is_reg && !is_dir) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(dir_or_manifest), 1, 1},
            "E1001",
            "工程路径不存在: " + fs_path_to_utf8(dir_or_manifest),
            true,
        });
        return false;
    }

    const std::filesystem::path manifest_path = resolve_eproj_manifest(dir_or_manifest);
    std::filesystem::path root_dir;
    if (!manifest_path.empty()) {
        root_dir = manifest_path.parent_path();
        if (root_dir.empty()) root_dir = ".";
    } else if (is_dir) {
        root_dir = dir_or_manifest;
    } else {
        root_dir = dir_or_manifest.parent_path();
        if (root_dir.empty()) root_dir = ".";
    }
    out.root_dir = root_dir;

    ec.clear();
    const bool has_manifest =
        !manifest_path.empty() && std::filesystem::is_regular_file(manifest_path, ec) && !ec;
    if (!has_manifest && opts.require_manifest) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1},
            "E1002",
            "目录中未找到 *.eproj 工程清单: " + fs_path_to_utf8(root_dir),
            true,
        });
        return false;
    }

    std::string io_err;
    if (has_manifest) {
        if (!load_ez_manifest_file(manifest_path, out.manifest, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{fs_path_to_utf8(manifest_path.filename()), 1, 1},
                "E1002",
                io_err,
                true,
            });
            return false;
        }
        out.manifest_path = manifest_path;
    } else {
        out.manifest.standard = "e26";
        std::filesystem::path name_dir = root_dir;
        if (!name_dir.empty() && name_dir.filename().empty()) {
            name_dir = name_dir.parent_path();
        }
        out.manifest.name = fs_path_to_utf8(name_dir.filename());
        if (out.manifest.name.empty() || out.manifest.name == "." || out.manifest.name == "..") {
            out.manifest.name = "untitled";
        }
    }

    std::string scan_err;
    if (!scan_ez_project_dir(root_dir, out.scan, &scan_err, &out.manifest, manifest_path)) {
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            SourceLocation{fs_path_to_utf8(root_dir), 1, 1}, "E1001", scan_err, true});
        return false;
    }

    // Read all source and UI files
    std::vector<EzSourceInput> sources;
    sources.reserve(out.scan.source_files.size());
    for (const auto& sf : out.scan.source_files) {
        std::string content;
        if (!read_text_file(root_dir / utf8_to_fs_path(sf.rel_path), content, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{sf.rel_path, 1, 1}, "E1003", io_err, true});
            return false;
        }
        sources.push_back(EzSourceInput{sf.rel_path, sf.kind, std::move(content)});
    }

    std::vector<EzUiInput> ui_inputs;
    ui_inputs.reserve(out.scan.ui_files.size());
    for (const auto& uf : out.scan.ui_files) {
        std::string content;
        if (!read_text_file(root_dir / utf8_to_fs_path(uf.rel_path), content, &io_err)) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{uf.rel_path, 1, 1}, "E1004", io_err, true});
            return false;
        }
        ui_inputs.push_back(EzUiInput{uf.rel_path, uf.kind, uf.stem, std::move(content)});
    }

    auto& proj = out.project;
    auto& smap = out.source_map;
    smap.project_root = ".";

    // ------------------------------------------------------------------------
    // Populate SystemInfo, UserInfo, CompileConditions, Libraries, Icon
    // ------------------------------------------------------------------------
    proj.hasSystemInfo = true;
    proj.systemInfo.major = 5;
    proj.systemInfo.minor = 9;
    proj.systemInfo.sourceMajor = 5;
    proj.systemInfo.sourceMinor = 1;
    proj.systemInfo.charset = eobjparse::text::Charset::Utf8;
    proj.systemInfo.target = out.manifest.target;
    // e26 .ez directories are always source projects (even when CompileTarget is WindowsModule/LinuxModule).
    proj.systemInfo.fileType = eobjparse::sections::FileType::Source;

    proj.hasUserInfo = true;
    proj.userInfo.programName = out.manifest.name;
    proj.userInfo.programDescription = !out.manifest.metadata.description.empty()
                                           ? out.manifest.metadata.description
                                           : out.manifest.metadata.remark;
    proj.userInfo.author = out.manifest.metadata.author;
    proj.userInfo.email = out.manifest.metadata.email;
    proj.userInfo.homepage = out.manifest.metadata.homepage;
    proj.userInfo.copyright = out.manifest.metadata.copyright;
    proj.userInfo.major = out.manifest.version.major;
    proj.userInfo.minor = out.manifest.version.minor;
    proj.userInfo.build = out.manifest.version.build;
    proj.userInfo.revision = out.manifest.version.revision;

    proj.hasProgram = true;
    proj.program.debugCommand = out.manifest.metadata.debug_args;

    if (out.manifest.metadata.icon.starts_with("@file:")) {
        const std::string icon_rel = normalize_posix_path(out.manifest.metadata.icon.substr(6));
        if (is_safe_project_rel_path(icon_rel)) {
            std::string icon_err;
            (void)read_binary_file(root_dir / utf8_to_fs_path(icon_rel), proj.program.programIcon, &icon_err);
        }
    }

    // Core slot 0 MUST be ERT with valid GUID & major=1 so easycl::project::RuntimeError passes!
    auto is_core_manifest_ref = [](const EzLibraryRef& ref) {
        const std::string low = to_lower_ascii(strip_lib_stem(ref.stem));
        return low == "ert" || low == "krnln" || low == "krnl" ||
               (!ref.guid.empty() &&
                (same_guid(ref.guid, edk::abi::kErtLibraryGuid) ||
                 same_guid(ref.guid, edk::abi::kCoreLibraryGuid)));
    };

    auto has_lib_stem = [&](std::string_view stem) -> bool {
        const std::string want = to_lower_ascii(strip_lib_stem(stem));
        if (want.empty()) return false;
        for (const auto& l : proj.program.libraries) {
            if (to_lower_ascii(strip_lib_stem(l.file)) == want) return true;
        }
        return false;
    };

    auto has_lib_guid = [&](std::string_view guid) -> bool {
        if (guid.empty()) return false;
        for (const auto& l : proj.program.libraries) {
            if (!l.guid.empty() && same_guid(l.guid, guid)) return true;
        }
        return false;
    };

    auto finalize_and_push_lib = [&](eobjparse::sections::LibraryDescriptor desc) {
        const size_t slot = proj.program.libraries.size();
        if (opts.enrich_library) {
            opts.enrich_library(slot, desc);
        }
        const std::string low = to_lower_ascii(strip_lib_stem(desc.file));
        if (desc.guid.empty()) {
            if (low == "algui") {
                desc.guid = edk::abi::kAlGuiLibraryGuid;
                if (desc.name.empty() || to_lower_ascii(desc.name) == "algui") {
                    desc.name = "AlGUI 全平台界面支持库";
                }
                if (desc.major == 0 && desc.minor == 0) desc.major = 1;
            } else if (low == "win32") {
                desc.guid = edk::abi::kWin32LibraryGuid;
                if (desc.name.empty() || to_lower_ascii(desc.name) == "win32") {
                    desc.name = "Win32 传统窗口支持库";
                }
                if (desc.major == 0 && desc.minor == 0) desc.major = 1;
            }
        }
        desc.wellFormed = true;
        desc.raw = eobjparse::sections::FormatLibraryDescriptor(desc);
        proj.program.libraries.push_back(std::move(desc));
    };

    auto sync_lib_reqs = [&]() {
        proj.program.libraryRequirements.assign(proj.program.libraries.size(), {});
        proj.program.libraryRequirementsValid = true;
        const auto req_blobs =
            eobjparse::sections::EncodeLibraryRequirements(proj.program.libraryRequirements);
        proj.program.libMinCmdCountsRaw = req_blobs.commandCounts;
        proj.program.libMinTypeCountsRaw = req_blobs.typeCounts;
        proj.program.libMinConstCountsRaw = req_blobs.constantCounts;
    };

    const EzLibraryRef* explicit_ert = nullptr;
    for (const auto& lib : out.manifest.libraries) {
        if (is_core_manifest_ref(lib)) {
            explicit_ert = &lib;
            break;
        }
    }
    {
        eobjparse::sections::LibraryDescriptor core_desc;
        core_desc.file = "ert";
        core_desc.guid = (explicit_ert && !explicit_ert->guid.empty() &&
                          !same_guid(explicit_ert->guid, edk::abi::kCoreLibraryGuid))
                             ? explicit_ert->guid
                             : std::string(edk::abi::kErtLibraryGuid);
        core_desc.major = 1;
        core_desc.minor = 0;
        core_desc.name = "系统核心支持库";
        core_desc.wellFormed = true;
        if (opts.enrich_library) {
            opts.enrich_library(0u, core_desc);
        }
        if (explicit_ert && !explicit_ert->min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(explicit_ert->min_version, lv) && (lv.major > 0 || lv.minor > 0)) {
                core_desc.major = lv.major;
                core_desc.minor = lv.minor;
            }
        }
        if (core_desc.guid.empty()) core_desc.guid = edk::abi::kErtLibraryGuid;
        core_desc.raw = eobjparse::sections::FormatLibraryDescriptor(core_desc);
        proj.program.libraries.push_back(std::move(core_desc));
    }

    for (const auto& lib : out.manifest.libraries) {
        if (is_core_manifest_ref(lib)) continue;
        const std::string clean_stem = strip_lib_stem(lib.stem);
        if (clean_stem.empty() && lib.guid.empty()) continue;
        if ((!clean_stem.empty() && has_lib_stem(clean_stem)) ||
            (!lib.guid.empty() && has_lib_guid(lib.guid))) {
            continue;
        }
        eobjparse::sections::LibraryDescriptor desc;
        desc.file = clean_stem;
        desc.guid = lib.guid;
        desc.name = clean_stem;
        if (!lib.min_version.empty()) {
            EzVersion lv{0, 0, 0, 0};
            if (parse_version_string(lib.min_version, lv)) {
                desc.major = lv.major;
                desc.minor = lv.minor;
            }
        }
        finalize_and_push_lib(std::move(desc));
    }
    sync_lib_reqs();

    if (!out.manifest.conditions.profiles.empty()) {
        proj.compileConditions.present = true;
        proj.compileConditions.activeIndex = -1;
        for (size_t i = 0; i < out.manifest.conditions.profiles.size(); ++i) {
            const auto& p = out.manifest.conditions.profiles[i];
            proj.compileConditions.labels.push_back(p.label);
            std::string joined;
            for (size_t j = 0; j < p.macros.size(); ++j) {
                if (j > 0) joined.push_back(',');
                joined += p.macros[j];
            }
            proj.compileConditions.macros.push_back(std::move(joined));
            if (!out.manifest.conditions.active.empty() && p.label == out.manifest.conditions.active) {
                proj.compileConditions.activeIndex = static_cast<int32_t>(i);
            }
        }
    }

    if (!out.manifest.modules.empty()) {
        proj.moduleRecords.present = true;
        for (const auto& mod : out.manifest.modules) {
            eobjparse::sections::ModuleRecord mr;
            if (!mod.alias.empty()) {
                mr.name = mod.alias;
            } else {
                const std::string stem = fs_path_to_utf8(utf8_to_fs_path(mod.path).stem());
                mr.name = stem.empty() ? mod.path : stem;
            }
            mr.path = mod.path;
            if (mod.re_export) {
                mr.version = 2u;
                mr.flags |= 1u;
                mr.hidden = true;
            }
            proj.moduleRecords.modules.push_back(std::move(mr));
        }
    }

    auto resolve_ext_type = [&](std::string_view type_name) -> uint32_t {
        if (!opts.resolve_external_type) return 0u;
        return opts.resolve_external_type(proj, type_name);
    };

    // Deterministic sequential ID allocator
    uint32_t next_seq = 1u;
    auto alloc_id = [&](uint32_t high_prefix) -> uint32_t {
        return (high_prefix & edk::ids::kHighByteMask) | (next_seq++ & edk::ids::kLow24Mask);
    };

    // ------------------------------------------------------------------------
    // Decode *.ui.ez (via eui_to_json) / *.ui.json -> auto-inject UI provider
    // libraries -> build Form records with final library slot IDs.
    // ------------------------------------------------------------------------
    std::unordered_map<std::string, size_t> form_index_by_name;
    std::unordered_map<std::string, size_t> form_index_by_stem_lower;
    std::unordered_map<std::string, size_t> form_index_by_asm;

    std::vector<size_t> ordered_ui(ui_inputs.size());
    for (size_t i = 0; i < ui_inputs.size(); ++i) ordered_ui[i] = i;
    std::sort(ordered_ui.begin(), ordered_ui.end(), [&](size_t a, size_t b) {
        // Prefer *.ui.ez before *.ui.json if both share the same stem
        const auto pa = normalize_posix_path(ui_inputs[a].rel_path);
        const auto pb = normalize_posix_path(ui_inputs[b].rel_path);
        return pa < pb;
    });

    struct DecodedUiForm {
        std::string rel;
        std::string stem;
        std::string fname;
        std::string asm_hint;
        std::string decoded_json;
        bool is_algui = false;
        bool is_page = false;
        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc{nullptr, yyjson_doc_free};
    };
    std::vector<DecodedUiForm> decoded_forms;
    std::unordered_set<std::string> seen_form_names;
    bool saw_algui_ui = false;
    bool saw_win32_ui = false;
    std::vector<std::string> ui_referenced_libs;
    std::unordered_set<std::string> ui_referenced_libs_seen;
    auto record_ui_lib = [&](std::string_view raw_stem) {
        const std::string stem = to_lower_ascii(strip_lib_stem(trim_sv(raw_stem)));
        if (stem.empty() || stem == "ert" || stem == "krnln" || stem == "win32" || stem == "algui") return;
        if (ui_referenced_libs_seen.insert(stem).second) {
            ui_referenced_libs.push_back(stem);
        }
    };
    auto collect_qualified_unit_libs = [&](auto&& self, yyjson_val* node, unsigned depth) -> void {
        if (!node || !yyjson_is_obj(node) || depth > 64u) return;
        const std::string t = get_json_str(node, "type");
        if (const size_t sep = t.find("::"); sep != std::string::npos && sep > 0u) {
            record_ui_lib(std::string_view(t).substr(0, sep));
        }
        if (yyjson_val* ch = yyjson_obj_get(node, "children"); ch && yyjson_is_arr(ch)) {
            size_t ci = 0, cm = 0;
            yyjson_val* item = nullptr;
            yyjson_arr_foreach(ch, ci, cm, item) {
                self(self, item, depth + 1u);
            }
        }
    };

    // Mobile native projects (`AndroidApp` / `HarmonyApp`) compile declarative `@后端: mobile`
    // `*.ui.ez` pages directly via `openeasy-mobilec` and do not emit desktop Win32/AlGUI forms.
    const bool is_mobile_native = eobjparse::sections::IsMobileNativeTarget(out.manifest.target);
    for (const size_t idx : ordered_ui) {
        if (is_mobile_native) break;
        const auto& ui = ui_inputs[idx];
        const std::string rel = normalize_posix_path(ui.rel_path);
        const std::string default_name = ui.stem.empty() ? ez_file_stem(rel) : ui.stem;

        UiConvertOptions conv_opts;
        conv_opts.pretty = false;
        conv_opts.default_backend =
            (out.manifest.target == eobjparse::sections::CompileTarget::UniversalApp) ? "algui" : "win32";
        const UiConvertResult conv =
            (ui.kind == EzFileKind::UiDsl) ? eui_to_json(ui.content, conv_opts)
                                           : canonicalize_ui_json(ui.content, conv_opts);
        if (!conv.ok) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{rel, conv.error_line ? conv.error_line : 1u, conv.error_col ? conv.error_col : 1u},
                "E2201",
                "UI 文件解析失败: " + conv.error,
                true,
            });
            continue;
        }

        std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)> jdoc(
            yyjson_read_opts(const_cast<char*>(conv.output.data()), conv.output.size(),
                             kJsoncReadFlags, nullptr, nullptr),
            yyjson_doc_free);
        if (!jdoc) {
            out.ok = false;
            out.diagnostics.push_back(EzDiagnostic{
                SourceLocation{rel, 1, 1}, "E2202", "UI JSON 内部解析失败", true});
            continue;
        }
        yyjson_val* jroot = yyjson_doc_get_root(jdoc.get());
        const std::string fname = get_json_str(jroot, "name", default_name);
        if (!seen_form_names.insert(fname).second) {
            continue;
        }
        const std::string backend = to_lower_ascii(get_json_str(jroot, "backend", conv_opts.default_backend));
        const std::string kind = to_lower_ascii(get_json_str(jroot, "kind"));
        const std::string asm_hint = get_json_str(jroot, "assembly");
        const bool is_algui = (backend == "algui" || kind == "algui_window" || kind == "algui_page");
        const bool is_page = (kind == "algui_page");

        if (is_algui) saw_algui_ui = true;
        else saw_win32_ui = true;

        if (yyjson_val* us = yyjson_obj_get(jroot, "using"); us && yyjson_is_arr(us)) {
            size_t ui_i = 0, ui_m = 0;
            yyjson_val* uval = nullptr;
            yyjson_arr_foreach(us, ui_i, ui_m, uval) {
                if (yyjson_is_str(uval)) {
                    record_ui_lib(std::string_view(yyjson_get_str(uval), yyjson_get_len(uval)));
                }
            }
        }
        collect_qualified_unit_libs(collect_qualified_unit_libs, yyjson_obj_get(jroot, "window"), 0u);

        DecodedUiForm df;
        df.rel = rel;
        df.stem = default_name;
        df.fname = fname;
        df.asm_hint = asm_hint;
        df.decoded_json = conv.output;
        df.is_algui = is_algui;
        df.is_page = is_page;
        df.jdoc = std::move(jdoc);
        decoded_forms.push_back(std::move(df));
    }

    if (opts.auto_inject_ui_providers) {
        bool injected = false;
        if (saw_algui_ui && !has_lib_stem("algui") && !has_lib_guid(edk::abi::kAlGuiLibraryGuid)) {
            eobjparse::sections::LibraryDescriptor dep;
            dep.file = "algui";
            dep.guid = edk::abi::kAlGuiLibraryGuid;
            dep.name = "AlGUI 全平台界面支持库";
            dep.major = 1;
            dep.minor = 0;
            finalize_and_push_lib(std::move(dep));
            injected = true;
        }
        if (saw_win32_ui && !has_lib_stem("win32") && !has_lib_guid(edk::abi::kWin32LibraryGuid)) {
            eobjparse::sections::LibraryDescriptor dep;
            dep.file = "win32";
            dep.guid = edk::abi::kWin32LibraryGuid;
            dep.name = "Win32 传统窗口支持库";
            dep.major = 1;
            dep.minor = 0;
            finalize_and_push_lib(std::move(dep));
            injected = true;
        }
        for (const std::string& lib_stem : ui_referenced_libs) {
            if (!has_lib_stem(lib_stem)) {
                eobjparse::sections::LibraryDescriptor dep;
                dep.file = lib_stem;
                dep.name = lib_stem;
                finalize_and_push_lib(std::move(dep));
                injected = true;
            }
        }
        if (injected) {
            sync_lib_reqs();
        }
    }

    for (auto& df : decoded_forms) {
        yyjson_val* jroot = yyjson_doc_get_root(df.jdoc.get());

        eobjparse::sections::Form form;
        form.id = alloc_id(edk::ids::kKindForm);
        form.name = df.fname;
        proj.resource.present = true;

        if (df.is_algui) {
            yyjson_val* win_obj = yyjson_obj_get(jroot, "window");
            const bool has_win_obj = (win_obj && yyjson_is_obj(win_obj));

            eobjparse::sections::FormUnit root_unit;
            root_unit.id = alloc_id(edk::ids::kKindUnit);
            root_unit.dataType = form.id;
            root_unit.name = df.fname;
            root_unit.left = 50;
            root_unit.top = 50;
            root_unit.width = has_win_obj ? get_json_i32(win_obj, "width", 400) : 400;
            root_unit.height = has_win_obj ? get_json_i32(win_obj, "height", 280) : 280;
            root_unit.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
            root_unit.tabIndex = -1;
            root_unit.cursorData.resize(4u);
            root_unit.complete = true;
            form.units.push_back(std::move(root_unit));

            // Canonical `<win>布局` JSON (`{"version": ..., "window": ...}`)
            std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)> ldoc(
                yyjson_mut_doc_new(nullptr), yyjson_mut_doc_free);
            std::string layout_json = df.decoded_json;
            if (ldoc) {
                yyjson_mut_val* lroot = yyjson_mut_obj(ldoc.get());
                yyjson_mut_doc_set_root(ldoc.get(), lroot);
                const int32_t ver = std::max<int32_t>(1, get_json_i32(jroot, "version", 1));
                yyjson_mut_obj_add_sint(ldoc.get(), lroot, "version", ver);
                if (has_win_obj) {
                    yyjson_mut_obj_add_val(ldoc.get(), lroot, "window", yyjson_val_mut_copy(ldoc.get(), win_obj));
                } else {
                    yyjson_mut_val* dw = yyjson_mut_obj(ldoc.get());
                    add_str_field(ldoc.get(), dw, "title", df.fname);
                    yyjson_mut_obj_add_sint(ldoc.get(), dw, "width", 400);
                    yyjson_mut_obj_add_sint(ldoc.get(), dw, "height", 280);
                    yyjson_mut_obj_add_val(ldoc.get(), dw, "children", yyjson_mut_arr(ldoc.get()));
                    yyjson_mut_obj_add_val(ldoc.get(), lroot, "window", dw);
                }
                layout_json = serialize_mut_doc(ldoc.get(), true);
            }

            eobjparse::sections::ResourceConstant layout_const;
            layout_const.id = alloc_id(edk::ids::kScopeVariable | edk::ids::kKindResource);
            layout_const.kind = edk::ids::ResourceKind::Constant;
            layout_const.type = eobjparse::sections::kConstantLongTextFlag;
            layout_const.hidden = false;
            layout_const.name = df.fname + "布局";
            layout_const.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            layout_const.decodedValue.text = std::move(layout_json);
            layout_const.rawValue = eobjparse::sections::EncodeConstantValue(
                layout_const.decodedValue, eobjparse::text::Charset::Utf8);
            layout_const.complete = true;
            const uint32_t layout_id = layout_const.id;
            proj.resource.constants.push_back(std::move(layout_const));

            // Style CSS constant (supports string, line array, and @file: sidecar)
            std::string css_text;
            if (yyjson_val* sc = yyjson_obj_get(jroot, "styleCss")) {
                if (yyjson_is_str(sc)) {
                    css_text.assign(yyjson_get_str(sc), yyjson_get_len(sc));
                } else if (yyjson_is_arr(sc)) {
                    size_t si = 0, smax = 0;
                    yyjson_val* sv = nullptr;
                    yyjson_arr_foreach(sc, si, smax, sv) {
                        if (yyjson_is_str(sv)) {
                            if (!css_text.empty()) css_text.push_back('\n');
                            css_text.append(yyjson_get_str(sv), yyjson_get_len(sv));
                        }
                    }
                }
            }
            if (css_text.starts_with("@file:")) {
                const std::string css_rel = normalize_posix_path(css_text.substr(6));
                if (!is_safe_project_rel_path(css_rel)) {
                    if (opts.strict_assets) out.ok = false;
                    out.diagnostics.push_back(EzDiagnostic{
                        SourceLocation{df.rel, 1, 1},
                        opts.strict_assets ? "E2204" : "W2002",
                        "不安全的样式文件路径: " + css_rel,
                        opts.strict_assets,
                    });
                } else {
                    std::string loaded_css;
                    std::string css_err;
                    if (read_text_file(root_dir / utf8_to_fs_path(css_rel), loaded_css, &css_err)) {
                        css_text = std::string(strip_bom(loaded_css));
                    } else {
                        if (opts.strict_assets) out.ok = false;
                        out.diagnostics.push_back(EzDiagnostic{
                            SourceLocation{df.rel, 1, 1},
                            opts.strict_assets ? "E2204" : "W2002",
                            css_err,
                            opts.strict_assets,
                        });
                    }
                }
            }
            eobjparse::sections::ResourceConstant style_const;
            style_const.id = alloc_id(edk::ids::kScopeVariable | edk::ids::kKindResource);
            style_const.kind = edk::ids::ResourceKind::Constant;
            style_const.type = eobjparse::sections::kConstantLongTextFlag;
            style_const.hidden = false;
            style_const.name = df.fname + "样式";
            style_const.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Text;
            style_const.decodedValue.text = std::move(css_text);
            style_const.rawValue = eobjparse::sections::EncodeConstantValue(
                style_const.decodedValue, eobjparse::text::Charset::Utf8);
            style_const.complete = true;
            const uint32_t style_id = style_const.id;
            proj.resource.constants.push_back(std::move(style_const));

            eobjparse::universal::set_resources(form, layout_id, style_id, df.is_page);

            if (has_win_obj) {
                std::unordered_set<std::string> seen_unit_names{df.fname};
                collect_algui_units_from_json(
                    yyjson_obj_get(win_obj, "children"), 0u, form.units,
                    seen_unit_names, alloc_id, resolve_ext_type);
            }
            for (size_t u_idx = 0; u_idx < form.units.size(); ++u_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
            }
        } else {
            // Win32 form
            uint32_t win32_root_dt = resolve_ext_type("win32::窗口");
            if (win32_root_dt == 0u) win32_root_dt = resolve_ext_type("窗口");
            if (win32_root_dt == 0u) {
                win32_root_dt = 0x00010001u;
                for (size_t li = 0; li < proj.program.libraries.size(); ++li) {
                    const auto& lib = proj.program.libraries[li];
                    if (to_lower_ascii(strip_lib_stem(lib.file)) == "win32" ||
                        same_guid(lib.guid, edk::abi::kWin32LibraryGuid)) {
                        win32_root_dt = (static_cast<uint32_t>(li + 1u) << 16u) | 1u;
                        break;
                    }
                }
            }
            const uint32_t win32_menu_dt =
                (win32_root_dt & 0xFFFF0000u) ? ((win32_root_dt & 0xFFFF0000u) | 3u) : edk::ids::kFormMenuDataType;
            if (yyjson_val* win_obj = yyjson_obj_get(jroot, "window"); win_obj && yyjson_is_obj(win_obj)) {
                populate_win32_unit_from_json(
                    win_obj, true, 0u, df.fname, win32_root_dt, proj.program.libraries.size(),
                    opts.lenient_unknown_types, root_dir, form.units,
                    alloc_id, resolve_ext_type, df.rel, opts.strict_win32_blobs, out.diagnostics, out.ok);
            } else {
                eobjparse::sections::FormUnit ru;
                ru.id = alloc_id(edk::ids::kKindUnit);
                ru.dataType = win32_root_dt;
                ru.name = df.fname;
                ru.left = 50;
                ru.top = 50;
                ru.width = 380;
                ru.height = 250;
                ru.flags = static_cast<uint32_t>(edk::form::UnitFlag::Visible);
                ru.tabIndex = -1;
                ru.cursorData.resize(4u);
                ru.complete = true;
                form.units.push_back(std::move(ru));
            }
            if (yyjson_val* menus_arr = yyjson_obj_get(jroot, "menus")) {
                flatten_win32_menus_from_json(menus_arr, 0, win32_menu_dt, form.menus, alloc_id);
            }
            for (size_t u_idx = 0; u_idx < form.units.size(); ++u_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
            }
            for (size_t m_idx = 0; m_idx < form.menus.size(); ++m_idx) {
                form.itemOrder.push_back(eobjparse::sections::FormItemRef{true, m_idx});
            }
        }

        const uint32_t fid = form.id;
        const size_t fidx = proj.resource.forms.size();
        form_index_by_name[df.fname] = fidx;
        form_index_by_stem_lower[to_lower_ascii(df.stem)] = fidx;
        if (!df.asm_hint.empty()) form_index_by_asm[df.asm_hint] = fidx;
        proj.resource.forms.push_back(std::move(form));
        out.decoded_ui_json_by_form_id[fid] = std::move(df.decoded_json);
        out.form_rel_paths[fid] = df.rel;

        const SourceLocation loc{df.rel, 1, 1};
        smap.add_symbol(fid, loc);
        smap.add_declaration("form:" + df.fname, loc);
    }

    // ------------------------------------------------------------------------
    // Pre-split lines & sort sources deterministically:
    //   0 = startup ordinary assembly (contains entry subprogram)
    //   1 = other ordinary assemblies
    //   2 = window assemblies
    //   3 = class assemblies
    //   4 = declaration tables (globals / datatypes / constants / externals)
    // Tie-broken lexicographically by normalized POSIX relative path.
    // ------------------------------------------------------------------------
    std::unordered_map<size_t, std::vector<LineInfo>> cached_lines;
    cached_lines.reserve(sources.size());

    const std::string entry_sub_hint =
        out.manifest.entry.subprogram.empty() ? std::string("_启动子程序") : out.manifest.entry.subprogram;

    std::vector<int> src_ranks(sources.size(), 4);
    std::vector<std::string> src_norm_paths(sources.size());
    for (size_t sidx = 0; sidx < sources.size(); ++sidx) {
        src_norm_paths[sidx] = normalize_posix_path(sources[sidx].rel_path);
        auto lines = split_source_lines(sources[sidx].content);
        const EzFileKind fkind = (sources[sidx].kind != EzFileKind::Unknown)
                                     ? sources[sidx].kind
                                     : classify_ez_file(src_norm_paths[sidx]);
        if (fkind == EzFileKind::Assembly || fkind == EzFileKind::WindowAssembly ||
            fkind == EzFileKind::Class) {
            bool explicit_cls = (fkind == EzFileKind::Class);
            bool is_win = (fkind == EzFileKind::WindowAssembly);
            bool has_entry_sub = false;
            for (const auto& ln : lines) {
                if (is_comment_line(ln.trimmed)) continue;
                if (starts_with_directive(ln.trimmed, ".类")) {
                    explicit_cls = true;
                } else if (starts_with_directive(ln.trimmed, ".程序集") &&
                           !starts_with_directive(ln.trimmed, ".程序集变量")) {
                    const auto f = split_decl_columns(
                        ln.trimmed.substr(std::string_view(".程序集").size()), 2);
                    if (!f.empty() && f[0].starts_with("窗口程序集_")) is_win = true;
                } else if (starts_with_directive(ln.trimmed, ".子程序")) {
                    const auto f = split_decl_columns(
                        ln.trimmed.substr(std::string_view(".子程序").size()), 2);
                    if (!f.empty() && f[0] == entry_sub_hint) has_entry_sub = true;
                }
            }
            if (explicit_cls) src_ranks[sidx] = 3;
            else if (is_win) src_ranks[sidx] = 2;
            else if (has_entry_sub) src_ranks[sidx] = 0;
            else src_ranks[sidx] = 1;
        }
        cached_lines[sidx] = std::move(lines);
    }

    std::vector<size_t> ordered_src(sources.size());
    for (size_t i = 0; i < sources.size(); ++i) ordered_src[i] = i;
    std::sort(ordered_src.begin(), ordered_src.end(), [&](size_t a, size_t b) {
        if (src_ranks[a] != src_ranks[b]) return src_ranks[a] < src_ranks[b];
        return src_norm_paths[a] < src_norm_paths[b];
    });

    std::unordered_map<std::string, uint32_t> user_type_ids;
    std::unordered_map<std::string, uint32_t> class_ids;

    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_asm;
    std::unordered_map<size_t, size_t> file_implicit_asm;
    std::unordered_map<size_t, std::vector<std::pair<size_t, uint32_t>>> file_assemblies; // sidx -> [(asm_idx, header_line)]
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_handler;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dt;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_global;
    std::unordered_map<size_t, std::unordered_map<uint32_t, size_t>> line_to_dll;
    std::vector<std::string> handler_pkg_names;

    auto pair_window_assembly_with_form = [&](eobjparse::sections::Assembly& a, const std::string& rel) {
        if (!a.IsWindow()) return;
        std::optional<size_t> matched_form;
        if (auto ait = form_index_by_asm.find(a.name); ait != form_index_by_asm.end()) {
            matched_form = ait->second;
        } else {
            const std::string form_stem = strip_window_assembly_prefix(a.name);
            if (auto fit = form_index_by_name.find(form_stem); fit != form_index_by_name.end()) {
                matched_form = fit->second;
            } else {
                const std::string file_stem_low = to_lower_ascii(ez_file_stem(rel));
                if (auto sit = form_index_by_stem_lower.find(file_stem_low); sit != form_index_by_stem_lower.end()) {
                    matched_form = sit->second;
                }
            }
        }
        if (matched_form) {
            proj.resource.forms[*matched_form].record.assemblyId = a.id;
            a.owner = proj.resource.forms[*matched_form].id;
        }
    };

    // ------------------------------------------------------------------------
    // PASS 1: Discover top-level declarations & allocate deterministic IDs
    // ------------------------------------------------------------------------
    for (const size_t sidx : ordered_src) {
        const auto& src = sources[sidx];
        const std::string& rel = src_norm_paths[sidx];
        const EzFileKind fkind = (src.kind != EzFileKind::Unknown) ? src.kind : classify_ez_file(rel);
        const auto& lines = cached_lines[sidx];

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

                uint32_t kind_prefix = edk::ids::kKindAssembly;
                if (explicit_class || fkind == EzFileKind::Class) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u;
                } else if (fkind == EzFileKind::WindowAssembly || name.starts_with("窗口程序集_")) {
                    kind_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Window) << 24u;
                }

                eobjparse::sections::Assembly a;
                a.id = alloc_id(kind_prefix);
                a.name = name;
                if (a.IsClass() && f.size() > 2 && f[2].find("公开") != std::string::npos) {
                    a.classFlags |= 1u;
                }
                if (f.size() > 3) a.remark = f[3];

                pair_window_assembly_with_form(a, rel);

                cur_asm_idx = proj.program.assemblies.size();
                line_to_asm[sidx][ln.line_no] = cur_asm_idx;
                file_assemblies[sidx].push_back({cur_asm_idx, ln.line_no});
                out.assembly_rel_paths[a.id] = rel;
                if (a.IsClass()) {
                    if (const auto dup_it = user_type_ids.find(a.name); dup_it != user_type_ids.end()) {
                        std::string msg = "重复定义类或与已有数据类型重名: \"" + a.name + "\"";
                        if (const auto prev = smap.find_symbol(dup_it->second); prev && prev->valid()) {
                            msg += "（首次定义于 " + prev->file + ":" + std::to_string(prev->line) + "）";
                        }
                        out.ok = false;
                        out.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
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
                const auto f = split_decl_columns(t.substr(std::string_view(".子程序").size()), 4);
                if (f.empty() || f[0].empty()) continue;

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
                    pair_window_assembly_with_form(a, rel);
                    cur_asm_idx = proj.program.assemblies.size();
                    file_implicit_asm[sidx] = cur_asm_idx;
                    file_assemblies[sidx].push_back({cur_asm_idx, 1u});
                    out.assembly_rel_paths[a.id] = rel;
                    if (a.IsClass()) {
                        user_type_ids[a.name] = a.id;
                        class_ids[a.name] = a.id;
                    }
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
                // .子程序 固定为 4 列（名称, 返回值, 公开, 备注），易包完全由 .属性 易包 控制
                std::string pkg_name;
                if (f.size() >= 4) {
                    h.remark = f[3];
                }

                const size_t hidx = proj.program.handlers.size();
                line_to_handler[sidx][ln.line_no] = hidx;
                proj.program.assemblies[cur_asm_idx].members.push_back(h.id);
                smap.set_handler(h.id, h.name, loc);
                smap.add_symbol(h.id, loc);
                smap.add_declaration("handler:" + proj.program.assemblies[cur_asm_idx].name + "." + h.name, loc);
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::Subroutine, h.id, h.assembly, 0u, loc});
                proj.program.handlers.push_back(std::move(h));
                handler_pkg_names.push_back(std::move(pkg_name));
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
                    out.ok = false;
                    out.diagnostics.push_back(EzDiagnostic{loc, "E2003", std::move(msg), true});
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
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::DataType, 0u, dt.id, 0u, loc});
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
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::GlobalVariable, 0u, 0u, static_cast<uint32_t>(gidx), loc});
                proj.program.globals.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".DLL命令")) {
                const std::string_view rest = t.substr(std::string_view(".DLL命令").size());
                const auto f6 = split_decl_columns(rest, 6);
                if (f6.empty() || f6[0].empty()) continue;
                eobjparse::sections::DllCommand cmd;
                cmd.id = alloc_id(edk::ids::kKindDllCommand);
                cmd.name = f6[0];
                if (f6.size() >= 3 && is_quoted_literal(f6[2])) {
                    // Classic 6-column inline syntax: .DLL命令 name, ret, "lib", "api", [公开], [remark]
                    cmd.library = unquote_simple(f6[2]);
                    if (f6.size() > 3) cmd.api = unquote_simple(f6[3]);
                    if (f6.size() > 4 && f6[4].find("公开") != std::string::npos) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                    if (f6.size() > 5) cmd.remark = f6[5];
                } else {
                    const auto f4 = split_decl_columns(rest, 4);
                    if (f4.size() > 2 && f4[2].find("公开") != std::string::npos) cmd.flags |= eobjparse::sections::kDllCommandPublicFlag;
                    if (f4.size() > 3) cmd.remark = f4[3];
                }
                const size_t didx = proj.program.dllCommands.size();
                line_to_dll[sidx][ln.line_no] = didx;
                smap.add_symbol(cmd.id, loc);
                smap.add_declaration("dll:" + cmd.name, loc);
                proj.program.dllCommands.push_back(std::move(cmd));
                continue;
            }

            if (starts_with_directive(t, ".常量") || starts_with_directive(t, ".图片资源") ||
                starts_with_directive(t, ".图片") || starts_with_directive(t, ".声音资源") ||
                starts_with_directive(t, ".声音") || starts_with_directive(t, ".资源")) {
                edk::ids::ResourceKind rkind = edk::ids::ResourceKind::Constant;
                uint32_t prefix = edk::ids::kScopeVariable | edk::ids::kKindResource;
                size_t kw_len = std::string_view(".常量").size();
                if (starts_with_directive(t, ".图片资源")) {
                    rkind = edk::ids::ResourceKind::Picture;
                    prefix = (2u << 28u) | edk::ids::kKindResource;
                    kw_len = std::string_view(".图片资源").size();
                } else if (starts_with_directive(t, ".图片")) {
                    rkind = edk::ids::ResourceKind::Picture;
                    prefix = (2u << 28u) | edk::ids::kKindResource;
                    kw_len = std::string_view(".图片").size();
                } else if (starts_with_directive(t, ".资源")) {
                    rkind = edk::ids::ResourceKind::Picture;
                    prefix = (2u << 28u) | edk::ids::kKindResource;
                    kw_len = std::string_view(".资源").size();
                } else if (starts_with_directive(t, ".声音资源")) {
                    rkind = edk::ids::ResourceKind::Sound;
                    prefix = (3u << 28u) | edk::ids::kKindResource;
                    kw_len = std::string_view(".声音资源").size();
                } else if (starts_with_directive(t, ".声音")) {
                    rkind = edk::ids::ResourceKind::Sound;
                    prefix = (3u << 28u) | edk::ids::kKindResource;
                    kw_len = std::string_view(".声音").size();
                }
                const auto f = split_decl_columns(t.substr(kw_len), 4);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ResourceConstant rc;
                rc.id = alloc_id(prefix);
                rc.kind = rkind;
                rc.name = f[0];
                rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Empty;
                rc.complete = true;
                const bool is_binary_res =
                    (rkind == edk::ids::ResourceKind::Picture || rkind == edk::ids::ResourceKind::Sound);
                if (f.size() > 1) {
                    rc.decodedValue = parse_constant_literal(f[1], rkind);
                    if (rc.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
                        rc.decodedValue.text.starts_with("@file:")) {
                        const std::string asset_rel = normalize_posix_path(rc.decodedValue.text.substr(6));
                        if (!is_safe_project_rel_path(asset_rel)) {
                            if (opts.strict_assets) out.ok = false;
                            out.diagnostics.push_back(EzDiagnostic{
                                loc,
                                opts.strict_assets ? "E2204" : "W2002",
                                "不安全的资源文件路径: " + asset_rel,
                                opts.strict_assets,
                            });
                        } else {
                            std::string aerr;
                            if (is_binary_res) {
                                if (read_binary_file(root_dir / utf8_to_fs_path(asset_rel),
                                                     rc.decodedValue.binary, &aerr)) {
                                    rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                                    rc.rawValue = eobjparse::sections::EncodeConstantValue(
                                        rc.decodedValue, eobjparse::text::Charset::Utf8);
                                } else {
                                    if (opts.strict_assets) out.ok = false;
                                    out.diagnostics.push_back(EzDiagnostic{
                                        loc, opts.strict_assets ? "E2204" : "W2002", aerr, opts.strict_assets});
                                }
                            } else {
                                std::string loaded_txt;
                                if (read_text_file(root_dir / utf8_to_fs_path(asset_rel), loaded_txt, &aerr)) {
                                    std::string_view sv = strip_bom(loaded_txt);
                                    if (!is_valid_utf8_text(sv)) {
                                        // 兼容旧版导入写出的 GBK 文本常量资产：按 GBK 转回 UTF-8 再使用
                                        rc.decodedValue.text = eobjparse::text::GbkToUtf8(sv);
                                    } else {
                                        rc.decodedValue.text = std::string(sv);
                                    }
                                    rc.type |= eobjparse::sections::kConstantLongTextFlag;
                                } else {
                                    if (opts.strict_assets) out.ok = false;
                                    out.diagnostics.push_back(EzDiagnostic{
                                        loc, opts.strict_assets ? "E2204" : "W2002", aerr, opts.strict_assets});
                                }
                            }
                        }
                    } else if (is_binary_res && opts.strict_assets) {
                        out.ok = false;
                        out.diagnostics.push_back(EzDiagnostic{
                            loc, "E2204", "资源 \"" + rc.name + "\" 必须使用 @file: 引用", true});
                    }
                } else if (is_binary_res && opts.strict_assets) {
                    out.ok = false;
                    out.diagnostics.push_back(EzDiagnostic{
                        loc, "E2204", "资源 \"" + rc.name + "\" 必须使用 @file: 引用", true});
                }
                if (is_binary_res) {
                    if (rc.decodedValue.kind != eobjparse::sections::ConstantValue::Kind::Binary) {
                        rc.decodedValue.kind = eobjparse::sections::ConstantValue::Kind::Binary;
                        rc.decodedValue.binary.clear();
                    }
                    if (rc.rawValue.empty()) {
                        rc.rawValue = eobjparse::sections::EncodeConstantValue(
                            rc.decodedValue, eobjparse::text::Charset::Utf8);
                    }
                } else {
                    rc.rawValue = eobjparse::sections::EncodeConstantValue(
                        rc.decodedValue, eobjparse::text::Charset::Utf8);
                }
                if (f.size() > 2 && f[2].find("公开") != std::string::npos) rc.type |= eobjparse::sections::kConstantPublicFlag;
                if (f.size() > 3) rc.remark = f[3];
                proj.resource.present = true;
                smap.add_symbol(rc.id, loc);
                smap.add_declaration("const:" + rc.name, loc);
                proj.resource.constants.push_back(std::move(rc));
                continue;
            }
        }
    }

    // ------------------------------------------------------------------------
    // PASS 1.5: Register hidden signature stubs for referenced .ec modules
    // so Pass 2 can resolve module public classes & data types (and easycl's
    // AnalyzeModuleMerge / MergeModules can bind & rewrite them cleanly).
    // ------------------------------------------------------------------------
    if (!proj.moduleRecords.modules.empty()) {
        auto resolve_ec_file = [&](std::string_view recorded) -> std::filesystem::path {
            if (opts.resolve_module_path) {
                const auto resolved = opts.resolve_module_path(root_dir, recorded);
                std::error_code rec_ec;
                if (!resolved.empty() && std::filesystem::is_regular_file(resolved, rec_ec) && !rec_ec) {
                    return resolved;
                }
            }
            if (recorded.empty()) return {};
            const bool installed = recorded.front() == '$';
            std::string bare(installed ? recorded.substr(1) : recorded);
            while (installed && !bare.empty() && (bare.front() == '/' || bare.front() == '\\')) {
                bare.erase(bare.begin());
            }
            if (bare.empty()) return {};
            const std::filesystem::path rec_path = utf8_to_fs_path(bare);
            const std::filesystem::path fname = rec_path.filename();
            std::vector<std::filesystem::path> cands;
            if (!installed && rec_path.is_absolute()) cands.push_back(rec_path);
            if (!fname.empty()) cands.push_back(root_dir / fname);
            if (!rec_path.is_absolute()) cands.push_back(root_dir / rec_path);
            if (!fname.empty() && root_dir.has_parent_path()) {
                cands.push_back(root_dir.parent_path() / fname);
            }
            for (const auto& cand : cands) {
                std::error_code rec_ec;
                if (!cand.empty() && std::filesystem::is_regular_file(cand, rec_ec) && !rec_ec) {
                    return cand;
                }
            }
            return {};
        };

        auto resolve_mod_password = [&](std::string_view recorded,
                                        const std::filesystem::path& resolved,
                                        std::string_view mod_name) -> std::string_view {
            auto norm_key = [](std::string_view s) {
                while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
                while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
                if (!s.empty() && s.front() == '$') {
                    s.remove_prefix(1);
                    while (!s.empty() && (s.front() == '/' || s.front() == '\\')) s.remove_prefix(1);
                }
                std::string out(s);
                for (char& ch : out) {
                    if (ch == '\\') ch = '/';
                    else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                }
                return out;
            };
            if (!opts.module_passwords.empty()) {
                const std::string k_rec = norm_key(recorded);
                const std::string k_res = norm_key(fs_path_to_utf8(resolved));
                const std::string k_fn = norm_key(fs_path_to_utf8(resolved.filename()));
                const std::string k_stem = norm_key(fs_path_to_utf8(resolved.stem()));
                const std::string k_name = norm_key(mod_name);
                for (const auto& [k, v] : opts.module_passwords) {
                    if (v.empty()) continue;
                    const std::string nk = norm_key(k);
                    if (nk.empty()) continue;
                    if ((!k_rec.empty() && nk == k_rec) ||
                        (!k_res.empty() && nk == k_res) ||
                        (!k_fn.empty() && nk == k_fn) ||
                        (!k_stem.empty() && nk == k_stem) ||
                        (!k_name.empty() && nk == k_name)) {
                        return v;
                    }
                }
            }
            return opts.module_password;
        };

        for (auto& mr : proj.moduleRecords.modules) {
            const auto ec_path = resolve_ec_file(mr.path);
            if (ec_path.empty()) continue;
            const std::string_view pw = resolve_mod_password(mr.path, ec_path, mr.name);
            auto loaded = eobjparse::archive::LoadArchiveFile(ec_path, pw);
            if (!loaded) continue;
            eobjparse::text::Charset mod_cs = eobjparse::text::Charset::Gbk;
            if (auto sys = eobjparse::sections::ReadSystemInfo(loaded->archive)) {
                mod_cs = sys->charset;
            }
            auto mod_prog = eobjparse::sections::ReadProgram(loaded->archive, mod_cs);
            if (!mod_prog) continue;
            if (auto saved = eobjparse::sections::ReadLostProgram(loaded->archive, mod_cs)) {
                for (auto& a : mod_prog->assemblies) {
                    if (!a.name.empty()) continue;
                    if (const auto* entry = saved->FindSavedName(a.id); entry && !entry->name.empty()) {
                        a.name = entry->name;
                    }
                }
            }

            const bool has_aux2 = loaded->archive.Find(eobjparse::archive::SectionKind::AuxInfo2) != nullptr;
            std::unordered_map<std::string, uint32_t> cls_counts;
            for (const auto& a : mod_prog->assemblies) {
                if (a.IsClass() && !a.name.empty() && (!has_aux2 || a.IsPublicClass())) ++cls_counts[a.name];
            }
            std::unordered_map<std::string, uint32_t> dt_counts;
            for (const auto& dt : mod_prog->dataTypes) {
                if ((dt.flags & 1u) != 0u && !dt.name.empty()) ++dt_counts[dt.name];
            }

            std::unordered_map<uint32_t, uint32_t> mod_type_remap;
            std::unordered_map<uint16_t, uint16_t> mod_lib_remap;
            for (size_t ms = 0; ms < mod_prog->libraries.size(); ++ms) {
                const auto& mlib = mod_prog->libraries[ms];
                for (size_t hs = 0; hs < proj.program.libraries.size(); ++hs) {
                    const auto& hlib = proj.program.libraries[hs];
                    if (eobjparse::library_identity::same(mlib.file, mlib.guid, hlib.file, hlib.guid)) {
                        mod_lib_remap[static_cast<uint16_t>(ms)] = static_cast<uint16_t>(hs);
                        break;
                    }
                }
            }

            const uint32_t cls_prefix = static_cast<uint32_t>(edk::ids::AssemblyKind::Class) << 24u;
            const uint32_t cls_start = next_seq;
            uint32_t cls_added = 0u;
            for (const auto& a : mod_prog->assemblies) {
                if (!a.IsClass() || a.name.empty()) continue;
                if (has_aux2 && !a.IsPublicClass()) continue;
                if (cls_counts[a.name] != 1u || user_type_ids.contains(a.name)) continue;
                eobjparse::sections::Assembly stub;
                stub.id = alloc_id(cls_prefix);
                stub.name = a.name;
                stub.classFlags = a.classFlags | 1u;
                user_type_ids[stub.name] = stub.id;
                class_ids[stub.name] = stub.id;
                mod_type_remap[a.id] = stub.id;
                proj.program.assemblies.push_back(std::move(stub));
                ++cls_added;
            }
            if (cls_added > 0u) {
                const eobjparse::sections::ModuleIdRange r{cls_prefix | (cls_start & edk::ids::kLow24Mask), cls_added};
                mr.ranges.push_back(r);
                mr.rawRanges.push_back(r);
            }

            const uint32_t dt_start = next_seq;
            uint32_t dt_added = 0u;
            std::vector<std::pair<size_t, size_t>> dt_stub_pairs;
            for (size_t dti = 0; dti < mod_prog->dataTypes.size(); ++dti) {
                const auto& dt = mod_prog->dataTypes[dti];
                if ((dt.flags & 1u) == 0u || dt.name.empty()) continue;
                if (dt_counts[dt.name] != 1u || user_type_ids.contains(dt.name)) continue;
                eobjparse::sections::DataType stub;
                stub.id = alloc_id(edk::ids::kKindDataType);
                stub.name = dt.name;
                stub.flags = dt.flags | 0x02u;
                user_type_ids[stub.name] = stub.id;
                mod_type_remap[dt.id] = stub.id;
                dt_stub_pairs.emplace_back(proj.program.dataTypes.size(), dti);
                proj.program.dataTypes.push_back(std::move(stub));
                ++dt_added;
            }
            if (dt_added > 0u) {
                const eobjparse::sections::ModuleIdRange r{edk::ids::kKindDataType | (dt_start & edk::ids::kLow24Mask), dt_added};
                mr.ranges.push_back(r);
                mr.rawRanges.push_back(r);
            }
            auto remap_mod_member_type = [&](uint32_t t) -> uint32_t {
                if (t == 0u || (t & 0x80000000u) != 0u) return t;
                if (const auto it = mod_type_remap.find(t); it != mod_type_remap.end()) {
                    return it->second;
                }
                const uint32_t hi = (t >> 16u);
                if (hi > 0u && hi < 0x100u) {
                    const uint16_t src_slot = static_cast<uint16_t>(hi - 1u);
                    if (const auto it = mod_lib_remap.find(src_slot); it != mod_lib_remap.end()) {
                        return (static_cast<uint32_t>(it->second + 1u) << 16u) | (t & 0xFFFFu);
                    }
                }
                return t;
            };
            for (const auto& [stub_idx, mod_dti] : dt_stub_pairs) {
                auto& stub = proj.program.dataTypes[stub_idx];
                const auto& src_dt = mod_prog->dataTypes[mod_dti];
                stub.memberList.reserve(src_dt.memberList.size());
                for (const auto& sm : src_dt.memberList) {
                    eobjparse::sections::Variable m = sm;
                    m.decoded = true;
                    m.id = alloc_id(edk::ids::kScopeMember | edk::ids::kKindVariable);
                    m.type = remap_mod_member_type(sm.type);
                    stub.memberList.push_back(std::move(m));
                }
            }
            mr.idSpan = static_cast<std::size_t>(cls_added) + static_cast<std::size_t>(dt_added);
            if (const auto stamp = eobjparse::sections::ReadFileStamp(ec_path)) {
                mr.fileSizeLow = stamp->fileSizeLow;
                mr.lastWriteTimeLow = stamp->lastWriteTimeLow;
                mr.lastWriteTimeHigh = stamp->lastWriteTimeHigh;
            }
        }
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
        if (const uint32_t ext = resolve_ext_type(type_name); ext != 0u) {
            return ext;
        }
        if (type_name.starts_with("类型_")) {
            char* endp = nullptr;
            const std::string hex(type_name.substr(std::string_view("类型_").size()));
            const unsigned long parsed = std::strtoul(hex.c_str(), &endp, 16);
            if (endp && *endp == '\0' && parsed != 0ul) {
                return static_cast<uint32_t>(parsed);
            }
        }
        if (opts.lenient_unknown_types) {
            out.diagnostics.push_back(EzDiagnostic{
                loc, "W2005",
                "未知数据类型: \"" + std::string(type_name) + "\"（可能来自缺失的支持库或模块）",
                false});
            return allow_empty ? 0u : edk::abi::Raw(edk::abi::SystemDataType::Int);
        }
        out.ok = false;
        out.diagnostics.push_back(EzDiagnostic{
            loc, "E2001", "未知数据类型: \"" + std::string(type_name) + "\"", true});
        return 0u;
    };

    // ------------------------------------------------------------------------
    // PASS 2: Resolve types, members, params, locals, DLLs, attributes, statements
    // ------------------------------------------------------------------------
    for (const size_t sidx : ordered_src) {
        const std::string& rel = src_norm_paths[sidx];
        const auto& lines = cached_lines[sidx];

        size_t cur_asm_idx = std::string::npos;
        if (auto imp = file_implicit_asm.find(sidx); imp != file_implicit_asm.end()) {
            cur_asm_idx = imp->second;
        }
        size_t cur_handler_idx = std::string::npos;
        size_t cur_dt_idx = std::string::npos;
        size_t cur_dll_idx = std::string::npos;
        bool cur_handler_body_started = false;
        HandlerStreamBuilder cur_stream;

        uint32_t last_attr_target = 0;
        uint32_t last_attr_owner = 0;
        eobjparse::sections::AttrTargetKind last_attr_kind = eobjparse::sections::AttrTargetKind::Unknown;

        auto flush_handler = [&]() {
            if (cur_handler_idx != std::string::npos) {
                if (!opts.skip_statement_bodies) {
                    cur_stream.finalize(proj.program.handlers[cur_handler_idx], rel, out.diagnostics, out.ok);
                }
                cur_stream = HandlerStreamBuilder{};
                cur_handler_idx = std::string::npos;
                cur_handler_body_started = false;
            }
        };

        for (const auto& ln : lines) {
            if (is_comment_line(ln.trimmed)) continue;
            const std::string_view t = ln.trimmed;
            const SourceLocation loc{rel, ln.line_no, ln.first_col};

            if (starts_with_directive(t, ".版本") || starts_with_directive(t, ".支持库")) continue;

            if (starts_with_directive(t, ".属性") &&
                (cur_handler_idx == std::string::npos || !cur_handler_body_started)) {
                if (last_attr_target == 0) continue;
                const auto f = split_decl_columns(t.substr(std::string_view(".属性").size()), 2);
                if (f.empty() || f[0].empty()) continue;
                eobjparse::sections::ExtendedAttribute attr;
                attr.targetId = last_attr_target;
                attr.ownerId = last_attr_owner;
                attr.targetKind = last_attr_kind;
                attr.name = eobjparse::sections::NormalizeAttributeName(f[0]);
                if (eobjparse::sections::IsEnableCondition(attr.name)) {
                    attr.name = "启用条件";
                }
                if (f.size() > 1) attr.value = f[1];
                if (last_attr_kind == eobjparse::sections::AttrTargetKind::Handler &&
                    cur_handler_idx < handler_pkg_names.size() && attr.name == "易包") {
                    const std::string pkg_val = unquote_simple(attr.value);
                    if (!pkg_val.empty()) {
                        handler_pkg_names[cur_handler_idx] = pkg_val;
                    }
                }
                proj.extendedAttributes.present = true;
                proj.extendedAttributes.Add(std::move(attr));
                continue;
            }

            if ((starts_with_directive(t, ".程序集") && !starts_with_directive(t, ".程序集变量")) ||
                starts_with_directive(t, ".类")) {
                flush_handler();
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
                            out.ok = false;
                            out.diagnostics.push_back(EzDiagnostic{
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
                const uint32_t item_idx = static_cast<uint32_t>(a.variableList.size());
                last_attr_target = v.id;
                last_attr_owner = a.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::AssemblyVar;
                smap.add_symbol(v.id, loc);
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::AssemblyVariable, 0u, a.id, item_idx, loc});
                a.variableList.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".子程序")) {
                flush_handler();
                cur_dt_idx = std::string::npos;
                cur_dll_idx = std::string::npos;
                auto it = line_to_handler[sidx].find(ln.line_no);
                if (it != line_to_handler[sidx].end()) {
                    cur_handler_idx = it->second;
                    cur_handler_body_started = false;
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
                    if (f[2].find("参考") != std::string::npos || f[2].find("传址") != std::string::npos) {
                        v.flags |= 0x02u;
                    }
                    if (f[2].find("可空") != std::string::npos) v.flags |= 0x04u;
                    if (f[2].find("数组") != std::string::npos) v.flags |= 0x08u;
                }
                if (f.size() > 3 && !f[3].empty()) {
                    v.remark = f[3];
                    v.hadRemarkField = true;
                }
                const uint32_t item_idx = static_cast<uint32_t>(h.argumentVariables.size());
                last_attr_target = v.id;
                last_attr_owner = h.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Param;
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::Parameter, h.id, h.assembly, item_idx, loc});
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
                const uint32_t item_idx = static_cast<uint32_t>(h.localVariables.size());
                last_attr_target = v.id;
                last_attr_owner = h.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Local;
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::LocalVariable, h.id, h.assembly, item_idx, loc});
                h.localVariables.push_back(std::move(v));
                continue;
            }

            if (starts_with_directive(t, ".数据类型")) {
                flush_handler();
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
                    out.ok = false;
                    out.diagnostics.push_back(EzDiagnostic{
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
                const uint32_t item_idx = static_cast<uint32_t>(dt.memberList.size());
                last_attr_target = m.id;
                last_attr_owner = dt.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::Member;
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::DataTypeMember, 0u, dt.id, item_idx, loc});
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
                flush_handler();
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
                const std::string val = unquote_simple(t.substr(std::string_view(".DLL库").size()));
                if (!val.empty()) proj.program.dllCommands[cur_dll_idx].library = val;
                continue;
            }

            if (starts_with_directive(t, ".DLL入口") && cur_dll_idx != std::string::npos) {
                const std::string val = unquote_simple(t.substr(std::string_view(".DLL入口").size()));
                if (!val.empty()) proj.program.dllCommands[cur_dll_idx].api = val;
                continue;
            }

            if ((starts_with_directive(t, ".DLL参数") ||
                 (starts_with_directive(t, ".参数") && cur_handler_idx == std::string::npos)) &&
                cur_dll_idx != std::string::npos) {
                const bool is_dll_param_kw = starts_with_directive(t, ".DLL参数");
                const size_t kw_len = is_dll_param_kw ? std::string_view(".DLL参数").size()
                                                      : std::string_view(".参数").size();
                const auto f = split_decl_columns(t.substr(kw_len), is_dll_param_kw ? 5u : 4u);
                if (f.empty() || f[0].empty()) continue;
                auto& cmd = proj.program.dllCommands[cur_dll_idx];
                eobjparse::sections::Variable p;
                p.decoded = true;
                p.id = alloc_id(edk::ids::kScopeDllParam | edk::ids::kKindVariable);
                p.name = f[0];
                p.type = resolve_type(f.size() > 1 ? f[1] : "", loc, false);
                if (f.size() > 2 &&
                    (f[2].find("传址") != std::string::npos || f[2].find("参考") != std::string::npos)) {
                    p.flags |= 0x02u;
                }
                if ((f.size() > 2 && f[2].find("数组") != std::string::npos) ||
                    (is_dll_param_kw && f.size() > 3 && f[3].find("数组") != std::string::npos)) {
                    p.flags |= 0x08u;
                }
                const size_t remark_col = is_dll_param_kw ? 4u : 3u;
                if (f.size() > remark_col && !f[remark_col].empty()) {
                    p.remark = f[remark_col];
                    p.hadRemarkField = true;
                }
                const uint32_t item_idx = static_cast<uint32_t>(cmd.parameterList.size());
                last_attr_target = p.id;
                last_attr_owner = cmd.id;
                last_attr_kind = eobjparse::sections::AttrTargetKind::DllParam;
                out.decl_locations.push_back(EzDeclLocation{
                    EzDeclLocation::Kind::DllParameter, 0u, cmd.id, item_idx, loc});
                cmd.parameterList.push_back(std::move(p));
                continue;
            }

            if (starts_with_directive(t, ".常量") || starts_with_directive(t, ".图片资源") ||
                starts_with_directive(t, ".图片") || starts_with_directive(t, ".声音资源") ||
                starts_with_directive(t, ".声音") || starts_with_directive(t, ".资源")) {
                last_attr_target = 0;
                continue;
            }

            // Executable statement line inside a .子程序: encode pending row + record SourceMap!
            if (cur_handler_idx != std::string::npos) {
                cur_handler_body_started = true;
                if (!opts.skip_statement_bodies) {
                    const uint32_t hid = proj.program.handlers[cur_handler_idx].id;
                    cur_stream.emit_statement(hid, t, loc, smap, out.diagnostics, out.ok);
                }
            }
        }

        flush_handler();
    }

    // Release string_view references into `sources[sidx].content` before moving out raw sources.
    cached_lines.clear();

    // Populate raw per-assembly UTF-8 sources aligned 1:1 with `proj.program.assemblies`
    // (`.ec` module stub assemblies remain empty strings).
    out.assembly_sources.assign(proj.program.assemblies.size(), std::string{});
    for (const auto& [sidx, asm_entries] : file_assemblies) {
        if (asm_entries.empty()) continue;
        if (asm_entries.size() == 1u) {
            const size_t aidx = asm_entries.front().first;
            if (aidx < out.assembly_sources.size()) {
                out.assembly_sources[aidx] = std::move(sources[sidx].content);
            }
        } else {
            const std::string_view full = strip_bom(sources[sidx].content);
            std::vector<size_t> line_starts;
            line_starts.push_back(0u);
            for (size_t pos = 0; pos < full.size(); ++pos) {
                if (full[pos] == '\n') line_starts.push_back(pos + 1u);
            }
            for (size_t k = 0; k < asm_entries.size(); ++k) {
                const size_t aidx = asm_entries[k].first;
                if (aidx >= out.assembly_sources.size()) continue;
                const uint32_t start_ln = asm_entries[k].second;
                const size_t start_off =
                    (start_ln >= 1u && static_cast<size_t>(start_ln - 1u) < line_starts.size())
                        ? line_starts[start_ln - 1u]
                        : 0u;
                size_t end_off = full.size();
                if (k + 1u < asm_entries.size()) {
                    const uint32_t next_ln = asm_entries[k + 1u].second;
                    if (next_ln >= 1u && static_cast<size_t>(next_ln - 1u) < line_starts.size()) {
                        end_off = line_starts[next_ln - 1u];
                    }
                }
                if (end_off >= start_off) {
                    const std::string_view slice = full.substr(start_off, end_off - start_off);
                    if (trim_sv(slice).starts_with(".版本")) {
                        out.assembly_sources[aidx] = std::string(slice);
                    } else {
                        out.assembly_sources[aidx] = ".版本 2\n\n" + std::string(slice);
                    }
                }
            }
        }
    }

    // Populate PackageInfo (0x0D) if any handler declared a package name.
    {
        bool any_pkg = false;
        for (const auto& pn : handler_pkg_names) {
            if (!pn.empty()) {
                any_pkg = true;
                break;
            }
        }
        if (any_pkg) {
            proj.packageInfo.present = true;
            proj.packageInfo.packageNames = std::move(handler_pkg_names);
            proj.packageInfo.packageNames.resize(proj.program.handlers.size());
        }
    }

    // ------------------------------------------------------------------------
    // Finalize allocatedId, counts, raw variable blocks, & entry mainMethod
    // ------------------------------------------------------------------------
    uint32_t max_low24 = 0u;
    auto bump_id = [&](uint32_t id) noexcept {
        const uint32_t low = edk::ids::Low24(id);
        if (low > max_low24) max_low24 = low;
    };
    for (const auto& a : proj.program.assemblies) {
        bump_id(a.id);
        for (const auto& v : a.variableList) bump_id(v.id);
    }
    for (const auto& h : proj.program.handlers) {
        bump_id(h.id);
        for (const auto& v : h.argumentVariables) bump_id(v.id);
        for (const auto& v : h.localVariables) bump_id(v.id);
    }
    for (const auto& g : proj.program.globals) bump_id(g.id);
    for (const auto& dt : proj.program.dataTypes) {
        bump_id(dt.id);
        for (const auto& m : dt.memberList) bump_id(m.id);
    }
    for (const auto& cmd : proj.program.dllCommands) {
        bump_id(cmd.id);
        for (const auto& p : cmd.parameterList) bump_id(p.id);
    }
    for (const auto& f : proj.resource.forms) {
        bump_id(f.id);
        for (const auto& u : f.units) bump_id(u.id);
        for (const auto& m : f.menus) bump_id(m.id);
    }
    for (const auto& c : proj.resource.constants) bump_id(c.id);

    const auto cs = proj.systemInfo.charset;
    proj.program.allocatedId = std::max<uint32_t>(next_seq, max_low24 + 1u);
    proj.program.storedGlobalVariableCount = static_cast<uint32_t>(proj.program.globals.size());
    proj.program.globalVariablesRaw = eobjparse::sections::EncodeVariables(proj.program.globals, cs, false);
    for (auto& a : proj.program.assemblies) {
        a.variableCount = static_cast<uint32_t>(a.variableList.size());
        a.variablesRaw = eobjparse::sections::EncodeVariables(a.variableList, cs, false);
    }
    for (auto& h : proj.program.handlers) {
        h.argumentCount = static_cast<uint32_t>(h.argumentVariables.size());
        h.argumentsRaw = eobjparse::sections::EncodeVariables(h.argumentVariables, cs, false);
        h.localCount = static_cast<uint32_t>(h.localVariables.size());
        h.localsRaw = eobjparse::sections::EncodeVariables(h.localVariables, cs, false);
    }
    for (auto& dt : proj.program.dataTypes) {
        dt.memberCount = static_cast<uint32_t>(dt.memberList.size());
        dt.membersRaw = eobjparse::sections::EncodeVariables(dt.memberList, cs, false);
    }
    for (auto& cmd : proj.program.dllCommands) {
        cmd.parameterCount = static_cast<uint32_t>(cmd.parameterList.size());
        cmd.parametersRaw = eobjparse::sections::EncodeVariables(cmd.parameterList, cs, false);
    }

    auto find_entry_handler = [&](std::string_view name) -> uint32_t {
        if (name.empty()) return 0u;
        for (const auto& h : proj.program.handlers) {
            if (h.name == name) {
                const auto* owner_asm = proj.program.FindAssembly(h.assembly);
                if (!owner_asm || !owner_asm->IsClass()) return h.id;
            }
        }
        return 0u;
    };
    proj.program.mainMethod = find_entry_handler(out.manifest.entry.subprogram);
    if (proj.program.mainMethod == 0u) {
        proj.program.mainMethod = find_entry_handler("_启动子程序");
    }

    if (proj.resource.present && (!proj.resource.forms.empty() || !proj.resource.constants.empty())) {
        for (auto& f : proj.resource.forms) {
            for (auto& u : f.units) {
                if (u.cursorData.empty()) u.cursorData.resize(4u);
            }
            if (f.itemOrder.empty()) {
                for (size_t u_idx = 0; u_idx < f.units.size(); ++u_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{false, u_idx});
                }
                for (size_t m_idx = 0; m_idx < f.menus.size(); ++m_idx) {
                    f.itemOrder.push_back(eobjparse::sections::FormItemRef{true, m_idx});
                }
            }
        }
        eobjparse::sections::WriteResourceOptions ropt;
        ropt.rebuildConstantValues = false;
        const auto res_bytes = eobjparse::sections::WriteProgramResource(
            proj.resource, eobjparse::text::Charset::Utf8, ropt);
        if (auto reparsed = eobjparse::sections::ReadProgramResource(
                res_bytes, eobjparse::text::Charset::Utf8)) {
            proj.resource = std::move(*reparsed);
        }
    }

    return out.ok;
}

} // namespace easy_lang
