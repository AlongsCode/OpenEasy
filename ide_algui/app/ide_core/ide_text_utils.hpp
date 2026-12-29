#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

inline std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

inline bool ascii_iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

inline std::string_view trim_ascii_sv(std::string_view sv) noexcept {
    while (!sv.empty() &&
           (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() &&
           (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

inline std::string trim_ascii_str(std::string_view sv) {
    return std::string(trim_ascii_sv(sv));
}

inline std::string_view trim_easy_ws_sv(std::string_view sv) noexcept {
    auto trim_front = [&]() -> bool {
        if (sv.empty()) return false;
        const unsigned char c = static_cast<unsigned char>(sv.front());
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            sv.remove_prefix(1);
            return true;
        }
        if (sv.size() >= 3 && sv[0] == '\xE3' && sv[1] == '\x80' && sv[2] == '\x80') {
            sv.remove_prefix(3);
            return true;
        }
        return false;
    };
    auto trim_back = [&]() -> bool {
        if (sv.empty()) return false;
        const unsigned char c = static_cast<unsigned char>(sv.back());
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            sv.remove_suffix(1);
            return true;
        }
        if (sv.size() >= 3 &&
            sv[sv.size() - 3] == '\xE3' && sv[sv.size() - 2] == '\x80' &&
            sv[sv.size() - 1] == '\x80') {
            sv.remove_suffix(3);
            return true;
        }
        return false;
    };
    while (trim_front()) {}
    while (trim_back()) {}
    return sv;
}

inline std::string trim_easy_ws_str(std::string_view sv) {
    return std::string(trim_easy_ws_sv(sv));
}

inline size_t utf8_char_len(unsigned char lead) noexcept {
    if (lead < 0x80u) return 1;
    if ((lead & 0xE0u) == 0xC0u) return 2;
    if ((lead & 0xF0u) == 0xE0u) return 3;
    if ((lead & 0xF8u) == 0xF0u) return 4;
    return 1;
}

inline size_t utf8_next_cp(std::string_view text, size_t pos) noexcept {
    if (pos >= text.size()) return text.size();
    const size_t step = utf8_char_len(static_cast<unsigned char>(text[pos]));
    return (pos + step <= text.size()) ? (pos + step) : text.size();
}

inline size_t utf8_prev_cp(std::string_view text, size_t pos) noexcept {
    if (pos == 0) return 0;
    if (pos > text.size()) pos = text.size();
    --pos;
    while (pos > 0 && (static_cast<unsigned char>(text[pos]) & 0xC0u) == 0x80u) {
        --pos;
    }
    return pos;
}

struct QuoteScannerState {
    bool in_ascii = false;
    int  cn_depth = 0;

    bool in_string() const noexcept { return in_ascii || cn_depth > 0; }

    // 消耗当前位置上的 ASCII `"` 或成对中文引号 `“`/`”`，返回消耗的字节数（0 表示非引号）。
    size_t try_consume(std::string_view text, size_t pos) noexcept {
        if (pos >= text.size()) return 0;
        if (text[pos] == '"' && cn_depth == 0) {
            in_ascii = !in_ascii;
            return 1;
        }
        if (!in_ascii && pos + 3 <= text.size()) {
            const std::string_view sub = text.substr(pos, 3);
            if (sub == "\xE2\x80\x9C") { // “
                ++cn_depth;
                return 3;
            }
            if (cn_depth > 0 && sub == "\xE2\x80\x9D") { // ”
                --cn_depth;
                return 3;
            }
        }
        return 0;
    }
};

inline bool starts_with_directive(std::string_view text, std::string_view kw) noexcept {
    if (!text.starts_with(kw)) return false;
    text.remove_prefix(kw.size());
    return text.empty() || text.front() == ' ' || text.front() == '\t' ||
           text.front() == '(' || text.starts_with("\xEF\xBC\x88");
}

inline bool starts_with_decl_prefix(std::string_view line, std::string_view kw) noexcept {
    if (!line.starts_with(kw)) return false;
    if (line.size() == kw.size()) return true;
    const char c = line[kw.size()];
    return c == ' ' || c == '\t' || c == ',';
}

inline bool starts_with_decl_kw(std::string_view line,
                                std::string_view kw,
                                std::string_view& out_rest) noexcept {
    if (!line.starts_with(kw)) return false;
    std::string_view r = line.substr(kw.size());
    if (!r.empty() && r.front() != ' ' && r.front() != '\t') return false;
    out_rest = trim_easy_ws_sv(r);
    return true;
}

inline std::vector<std::string> split_decl_fields(std::string_view text,
                                                  size_t max_fields = 0,
                                                  bool quote_aware = false) {
    std::vector<std::string> out;
    while (max_fields == 0 || out.size() + 1 < max_fields) {
        size_t comma = std::string_view::npos;
        if (!quote_aware) {
            comma = text.find(',');
        } else {
            QuoteScannerState qs;
            for (size_t i = 0; i < text.size(); ++i) {
                const size_t consumed = qs.try_consume(text, i);
                if (consumed > 0) {
                    i += consumed - 1;
                } else if (!qs.in_string() && text[i] == ',') {
                    comma = i;
                    break;
                }
            }
        }
        if (comma == std::string_view::npos) break;
        out.push_back(trim_ascii_str(text.substr(0, comma)));
        text.remove_prefix(comma + 1);
    }
    out.push_back(trim_ascii_str(text));
    return out;
}

inline std::string unquote_easy_literal(std::string_view v) {
    v = trim_ascii_sv(v);
    if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
        return std::string(v.substr(1, v.size() - 2));
    }
    if (v.size() >= 6 &&
        v.starts_with("\xE2\x80\x9C") && v.ends_with("\xE2\x80\x9D")) {
        return std::string(v.substr(3, v.size() - 6));
    }
    return std::string(v);
}

inline std::vector<std::string> split_lines_crlf(std::string_view text, bool strip_bom = true) {
    if (strip_bom && text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEFu &&
        static_cast<unsigned char>(text[1]) == 0xBBu &&
        static_cast<unsigned char>(text[2]) == 0xBFu) {
        text.remove_prefix(3);
    }
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find('\n', pos);
        const size_t end = (nl == std::string_view::npos) ? text.size() : nl;
        std::string_view line = text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        out.emplace_back(line);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return out;
}

// 规范化从原版 e.exe / 易语言文本复制的声明块（如 6 字段 `.DLL命令` + `.参数` 转为 `.DLL库`/`.DLL入口`/`.DLL参数`）。
inline std::vector<std::string> normalize_easy_clipboard_lines(std::string_view text,
                                                               bool strip_doc_headers = true) {
    const std::vector<std::string> raw = split_lines_crlf(text, true);
    std::vector<std::string> out;
    out.reserve(raw.size() + 8);
    size_t i = 0;
    while (i < raw.size()) {
        const std::string_view t = trim_ascii_sv(raw[i]);
        if (strip_doc_headers &&
            (starts_with_decl_prefix(t, ".版本") || starts_with_decl_prefix(t, ".支持库"))) {
            ++i;
            continue;
        }
        if (starts_with_decl_prefix(t, ".DLL命令")) {
            bool already_native = false;
            bool has_legacy_param = false;
            for (size_t k = i + 1; k < raw.size(); ++k) {
                const std::string_view tk = trim_ascii_sv(raw[k]);
                if (tk.empty() || starts_with_decl_prefix(tk, ".属性")) continue;
                if (starts_with_decl_prefix(tk, ".DLL库") ||
                    starts_with_decl_prefix(tk, ".DLL入口") ||
                    starts_with_decl_prefix(tk, ".DLL参数")) {
                    already_native = true;
                } else if (starts_with_decl_prefix(tk, ".参数")) {
                    has_legacy_param = true;
                }
                break;
            }
            if (!already_native) {
                const std::vector<std::string> f =
                    split_decl_fields(t.substr(std::string_view(".DLL命令").size()), 6, true);
                const std::string name = f.size() > 0 ? f[0] : std::string{};
                const std::string ret  = f.size() > 1 ? f[1] : std::string{};
                const bool f2_quoted = f.size() > 2 && !f[2].empty() &&
                    (f[2].front() == '"' || std::string_view(f[2]).starts_with("\xE2\x80\x9C"));
                const bool compact_4 = !has_legacy_param && f.size() <= 4 && f.size() >= 3 &&
                    !f2_quoted && f[2] == "公开";
                std::string lib, api, pub, remark;
                if (compact_4) {
                    pub = "公开";
                    if (f.size() > 3) remark = f[3];
                } else {
                    if (f.size() > 2) lib = unquote_easy_literal(f[2]);
                    if (f.size() > 3) api = unquote_easy_literal(f[3]);
                    if (f.size() > 4 && f[4].find("公开") != std::string::npos) pub = "公开";
                    if (f.size() > 5) remark = f[5];
                }
                std::string hdr = ".DLL命令 " + name + ", " + ret + ", " + pub;
                if (!remark.empty()) hdr += ", " + remark;
                out.push_back(std::move(hdr));
                ++i;
                while (i < raw.size() && starts_with_decl_prefix(trim_ascii_sv(raw[i]), ".属性")) {
                    out.push_back(raw[i++]);
                }
                out.push_back(".DLL库 " + lib);
                out.push_back(".DLL入口 " + api);
                while (i < raw.size()) {
                    const std::string_view tk = trim_ascii_sv(raw[i]);
                    if (starts_with_decl_prefix(tk, ".参数")) {
                        const std::vector<std::string> pf =
                            split_decl_fields(tk.substr(std::string_view(".参数").size()), 4, true);
                        const std::string pname   = pf.size() > 0 ? pf[0] : std::string{};
                        const std::string ptype   = pf.size() > 1 ? pf[1] : std::string{};
                        const std::string pflags  = pf.size() > 2 ? pf[2] : std::string{};
                        const std::string premark = pf.size() > 3 ? pf[3] : std::string{};
                        const bool byref = pflags.find("传址") != std::string::npos ||
                                           pflags.find("参考") != std::string::npos;
                        const bool is_arr = pflags.find("数组") != std::string::npos;
                        std::string dp = ".DLL参数 " + pname + ", " + ptype + ", " +
                                         (byref ? "传址" : "") + ", " + (is_arr ? "数组" : "");
                        if (!premark.empty()) dp += ", " + premark;
                        out.push_back(std::move(dp));
                        ++i;
                        while (i < raw.size() && starts_with_decl_prefix(trim_ascii_sv(raw[i]), ".属性")) {
                            out.push_back(raw[i++]);
                        }
                        continue;
                    }
                    break;
                }
                continue;
            }
        }
        out.push_back(raw[i++]);
    }
    return out;
}

inline std::string normalize_text_to_lf(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\r') {
            if (i + 1 < s.size() && s[i + 1] == '\n') ++i;
            out.push_back('\n');
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

// 自动识别导入文本文件的字符编码并转换为 LF 规范化 UTF-8：
// 支持 UTF-8 / UTF-8 BOM / UTF-16 LE & BE（含与不含 BOM）/ UTF-32 LE & BE BOM /
// GBK / GB18030 / Big5 / Shift-JIS。out_encoding 可选输出识别到的编码名。
std::string decode_imported_text_file(std::string_view raw, std::string* out_encoding = nullptr);
/// 导入文本框用：拥有 raw 时走零拷贝快速路径（UTF-8/UTF-8 BOM 原地规范化），大文件更快更省内存。
std::string decode_imported_text_file_owned(std::string raw, std::string* out_encoding = nullptr);

} // namespace easycore_ide::core
