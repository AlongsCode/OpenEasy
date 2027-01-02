#include "ui_dsl_internal.hpp"
#include "easy_lang/lexer.hpp"

#include <charconv>
#include <cstdlib>
#include <limits>

namespace easy_lang::ui_dsl_detail {

// *.ui.ez Lexical Scanning & Value Parsing

bool EuiParser::fail(std::string msg, std::string& err, uint32_t& err_line, uint32_t& err_col) const {
    err = std::move(msg);
    err_line = line_;
    err_col = col();
    return false;
}

void EuiParser::advance(size_t n) noexcept {
    for (size_t k = 0; k < n && pos_ < src_.size(); ++k) {
        if (src_[pos_] == '\n') {
            ++pos_;
            ++line_;
            line_start_ = pos_;
        } else {
            ++pos_;
        }
    }
}

void EuiParser::skip_horiz_ws() noexcept {
    while (!eof()) {
        if (peek() == ' ' || peek() == '\t') {
            ++pos_;
        } else if (starts_with("　")) {
            pos_ += 3;
        } else {
            break;
        }
    }
}

void EuiParser::skip_ws_and_comments() noexcept {
    while (!eof()) {
        if (peek() == ' ' || peek() == '\t' || peek() == '\r' || peek() == '\n') {
            advance();
        } else if (starts_with("　")) {
            pos_ += 3;
        } else if (starts_with("//")) {
            pos_ += 2;
            while (!eof() && peek() != '\n') ++pos_;
        } else if (starts_with("/*")) {
            pos_ += 2;
            while (!eof() && !starts_with("*/")) advance();
            if (starts_with("*/")) pos_ += 2;
        } else {
            break;
        }
    }
}

void EuiParser::consume_colon() noexcept {
    if (peek() == ':') ++pos_;
    else if (starts_with("：")) pos_ += 3;
}

void EuiParser::consume_comma() noexcept {
    if (peek() == ',') ++pos_;
    else if (starts_with("，")) pos_ += 3;
}

bool EuiParser::is_colon_next() const noexcept {
    if (eof()) return false;
    if (peek() == ':') return !(pos_ + 1 < src_.size() && src_[pos_ + 1] == ':');
    if (starts_with("：")) return !starts_with("：：");
    return false;
}

std::string EuiParser::read_ident() {
    const size_t start = pos_;
    if (eof() || !is_ident_start_utf8(src_, pos_)) return {};
    while (!eof() && is_ident_continue_utf8(src_, pos_)) {
        const size_t len = utf8_char_length(static_cast<unsigned char>(src_[pos_]));
        pos_ += (pos_ + len <= src_.size()) ? len : (src_.size() - pos_);
    }
    return std::string(src_.substr(start, pos_ - start));
}

// Reads identifier possibly containing '-' (for CSS keys like background-color)
// or '::' (for qualified widget types like iext::超级列表框) or leading '@'.
std::string EuiParser::read_key_token() {
    const size_t start = pos_;
    if (!eof() && peek() == '@') ++pos_;
    if (eof() || !is_ident_start_utf8(src_, pos_)) {
        pos_ = start;
        return {};
    }
    while (!eof()) {
        if (is_ident_continue_utf8(src_, pos_)) {
            const size_t len = utf8_char_length(static_cast<unsigned char>(src_[pos_]));
            pos_ += (pos_ + len <= src_.size()) ? len : (src_.size() - pos_);
        } else if (peek() == '-' && pos_ + 1 < src_.size() && is_ident_continue_utf8(src_, pos_ + 1)) {
            ++pos_;
        } else if (starts_with("::") && pos_ + 2 < src_.size() && is_ident_start_utf8(src_, pos_ + 2)) {
            pos_ += 2;
        } else {
            break;
        }
    }
    return std::string(src_.substr(start, pos_ - start));
}

bool EuiParser::parse_string_literal(std::string& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    out.clear();
    if (peek() == '"') {
        ++pos_;
        while (!eof()) {
            const char ch = peek();
            if (ch == '"') {
                ++pos_;
                return true;
            }
            if (ch == '\n' || ch == '\r') {
                return fail("字符串字面量未闭合", err, err_line, err_col);
            }
            if (ch == '\\') {
                ++pos_;
                if (eof()) return fail("字符串转义不完整", err, err_line, err_col);
                const char esc = peek();
                ++pos_;
                switch (esc) {
                    case '"':  out.push_back('"');  break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/');  break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) {
                            return fail("\\u 转义需要 4 位十六进制数字", err, err_line, err_col);
                        }
                        uint32_t cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            const char hc = src_[pos_ + k];
                            int hv = -1;
                            if (hc >= '0' && hc <= '9') hv = hc - '0';
                            else if (hc >= 'a' && hc <= 'f') hv = 10 + (hc - 'a');
                            else if (hc >= 'A' && hc <= 'F') hv = 10 + (hc - 'A');
                            if (hv < 0) return fail("无效的 \\u 十六进制转义", err, err_line, err_col);
                            cp = (cp << 4u) | static_cast<uint32_t>(hv);
                        }
                        pos_ += 4;
                        if (cp <= 0x7Fu) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp <= 0x7FFu) {
                            out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        } else {
                            out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
                            out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
                        }
                        break;
                    }
                    default:
                        out.push_back('\\');
                        out.push_back(esc);
                        break;
                }
                continue;
            }
            out.push_back(ch);
            ++pos_;
        }
        return fail("字符串字面量缺少闭合双引号", err, err_line, err_col);
    }
    if (starts_with("“")) {
        pos_ += 3;
        int depth = 1;
        while (!eof() && depth > 0) {
            if (starts_with("“")) {
                ++depth;
                out += "“";
                pos_ += 3;
            } else if (starts_with("”")) {
                --depth;
                if (depth > 0) out += "”";
                pos_ += 3;
            } else {
                out.push_back(peek());
                advance();
            }
        }
        if (depth != 0) return fail("中文字符串字面量缺少闭合引号 ”", err, err_line, err_col);
        return true;
    }
    return fail("期望字符串字面量", err, err_line, err_col);
}

bool EuiParser::parse_raw_css_block(std::vector<std::string>& out_lines,
                                    std::string& err, uint32_t& err_line, uint32_t& err_col) {
    if (eof() || peek() != '{') return fail("期望 '{' 开启 @样式 块", err, err_line, err_col);
    advance(); // '{'
    const size_t body_start = pos_;
    int depth = 1;
    while (!eof() && depth > 0) {
        if (peek() == '"') {
            std::string dummy;
            if (!parse_string_literal(dummy, err, err_line, err_col)) return false;
            continue;
        }
        if (peek() == '{') ++depth;
        else if (peek() == '}') {
            --depth;
            if (depth == 0) break;
        }
        advance();
    }
    if (depth != 0) return fail("@样式 块缺少闭合 '}'", err, err_line, err_col);
    const std::string_view raw = src_.substr(body_start, pos_ - body_start);
    advance(); // '}'

    size_t i = 0;
    while (i < raw.size()) {
        size_t nl = raw.find('\n', i);
        if (nl == std::string_view::npos) nl = raw.size();
        std::string_view ln = raw.substr(i, nl - i);
        while (!ln.empty() && (ln.front() == ' ' || ln.front() == '\t' || ln.front() == '\r')) ln.remove_prefix(1);
        while (!ln.empty() && (ln.back() == ' ' || ln.back() == '\t' || ln.back() == '\r')) ln.remove_suffix(1);
        if (!ln.empty()) out_lines.emplace_back(ln);
        i = (nl < raw.size()) ? (nl + 1) : raw.size();
    }
    return true;
}

bool EuiParser::parse_at_ref_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    advance(); // '@'
    const std::string kw = read_ident();
    if (kw != "资源" && kw != "文件") {
        return fail("未知的值引用指令: @" + kw + "（仅支持 @资源(...) 与 @文件(...)）", err, err_line, err_col);
    }
    skip_ws_and_comments();
    if (eof() || (peek() != '(' && !starts_with("（"))) {
        return fail("@" + kw + " 后缺少 '('", err, err_line, err_col);
    }
    if (peek() == '(') ++pos_;
    else pos_ += 3;
    skip_ws_and_comments();
    std::string path;
    if (!parse_string_literal(path, err, err_line, err_col)) return false;
    skip_ws_and_comments();
    if (eof() || (peek() != ')' && !starts_with("）"))) {
        return fail("@" + kw + " 缺少闭合 ')'", err, err_line, err_col);
    }
    if (peek() == ')') ++pos_;
    else pos_ += 3;

    if (opts_.validate_paths && !is_safe_project_rel_path(path)) {
        return fail("@" + kw + " 包含不安全的相对路径: \"" + path + "\"", err, err_line, err_col);
    }
    const std::string prefix = (kw == "资源") ? "@asset:" : "@file:";
    out = JsonValue::make_string(prefix + path);
    return true;
}

bool EuiParser::parse_number_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    bool neg = false;
    if (peek() == '-') { neg = true; ++pos_; }
    else if (starts_with("－")) { neg = true; pos_ += 3; }
    else if (peek() == '+') { ++pos_; }
    else if (starts_with("＋")) { pos_ += 3; }

    if (eof() || !(peek() >= '0' && peek() <= '9')) {
        return fail("无效的数字字面量", err, err_line, err_col);
    }

    // Hex integer literal
    if (peek() == '0' && pos_ + 1 < src_.size() && (src_[pos_ + 1] == 'x' || src_[pos_ + 1] == 'X')) {
        pos_ += 2;
        std::string hex;
        while (!eof()) {
            const char ch = peek();
            if ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')) {
                hex.push_back(ch);
                ++pos_;
            } else if (ch == '_') {
                ++pos_;
            } else {
                break;
            }
        }
        if (hex.empty()) return fail("无效的十六进制数字", err, err_line, err_col);
        uint64_t uv = 0;
        const auto res = std::from_chars(hex.data(), hex.data() + hex.size(), uv, 16);
        if (res.ec != std::errc{}) return fail("十六进制数字溢出", err, err_line, err_col);
        if (neg) {
            out = JsonValue::make_int(-static_cast<int64_t>(uv));
        } else if (uv <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
            out = JsonValue::make_int(static_cast<int64_t>(uv));
        } else {
            out = JsonValue::make_uint(uv);
        }
        return true;
    }

    std::string digits;
    if (neg) digits.push_back('-');
    bool is_float = false;
    while (!eof()) {
        const char ch = peek();
        if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; }
        else if (ch == '_') { ++pos_; }
        else break;
    }
    if (!eof() && peek() == '.' && pos_ + 1 < src_.size() &&
        src_[pos_ + 1] >= '0' && src_[pos_ + 1] <= '9') {
        is_float = true;
        digits.push_back('.');
        ++pos_;
        while (!eof()) {
            const char ch = peek();
            if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; }
            else if (ch == '_') { ++pos_; }
            else break;
        }
    }
    if (!eof() && (peek() == 'e' || peek() == 'E')) {
        is_float = true;
        digits.push_back('e');
        ++pos_;
        if (!eof() && (peek() == '+' || peek() == '-')) {
            digits.push_back(peek());
            ++pos_;
        }
        size_t exp_digits = 0;
        while (!eof()) {
            const char ch = peek();
            if (ch >= '0' && ch <= '9') { digits.push_back(ch); ++pos_; ++exp_digits; }
            else if (ch == '_') { ++pos_; }
            else break;
        }
        if (exp_digits == 0) return fail("无效的科学计数法指数", err, err_line, err_col);
    }

    if (is_float) {
        char* endp = nullptr;
        const double d = std::strtod(digits.c_str(), &endp);
        if (!endp || *endp != '\0') return fail("无效的浮点数字面量", err, err_line, err_col);
        out = JsonValue::make_double(d);
        return true;
    }
    if (!neg) {
        uint64_t uv = 0;
        const auto res = std::from_chars(digits.data(), digits.data() + digits.size(), uv, 10);
        if (res.ec == std::errc{} && res.ptr == digits.data() + digits.size()) {
            if (uv <= static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) {
                out = JsonValue::make_int(static_cast<int64_t>(uv));
            } else {
                out = JsonValue::make_uint(uv);
            }
            return true;
        }
    } else {
        int64_t iv = 0;
        const auto res = std::from_chars(digits.data(), digits.data() + digits.size(), iv, 10);
        if (res.ec == std::errc{} && res.ptr == digits.data() + digits.size()) {
            out = JsonValue::make_int(iv);
            return true;
        }
    }
    char* endp = nullptr;
    const double d = std::strtod(digits.c_str(), &endp);
    if (!endp || *endp != '\0') return fail("数字字面量解析失败", err, err_line, err_col);
    out = JsonValue::make_double(d);
    return true;
}

bool EuiParser::parse_array_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    advance(); // '['
    out = JsonValue::make_array();
    skip_ws_and_comments();
    while (!eof() && peek() != ']') {
        JsonValue elem;
        if (!parse_value(elem, err, err_line, err_col)) return false;
        out.arr_val.push_back(std::move(elem));
        skip_ws_and_comments();
        if (!eof() && (peek() == ',' || starts_with("，"))) {
            consume_comma();
            skip_ws_and_comments();
            continue;
        }
        break;
    }
    if (eof() || peek() != ']') return fail("数组缺少闭合 ']'", err, err_line, err_col);
    advance(); // ']'
    return true;
}

bool EuiParser::parse_raw_object_block(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    if (eof() || peek() != '{') return fail("期望 '{' 开启对象", err, err_line, err_col);
    advance(); // '{'
    out = JsonValue::make_object();
    skip_ws_and_comments();
    while (!eof() && peek() != '}') {
        std::string key;
        if (peek() == '"' || starts_with("“")) {
            if (!parse_string_literal(key, err, err_line, err_col)) return false;
        } else {
            key = read_key_token();
        }
        if (key.empty()) return fail("对象属性缺少键名", err, err_line, err_col);
        skip_ws_and_comments();
        if (!is_colon_next()) return fail("对象属性键 \"" + key + "\" 后缺少 ':'", err, err_line, err_col);
        consume_colon();
        skip_ws_and_comments();
        JsonValue val;
        if (!parse_value(val, err, err_line, err_col)) return false;
        out.set(std::move(key), std::move(val));
        skip_ws_and_comments();
        while (!eof() && (peek() == ',' || starts_with("，") || peek() == ';' || starts_with("；"))) {
            if (peek() == ',' || peek() == ';') ++pos_;
            else pos_ += 3;
            skip_ws_and_comments();
        }
    }
    if (eof() || peek() != '}') return fail("对象缺少闭合 '}'", err, err_line, err_col);
    advance(); // '}'
    return true;
}

bool EuiParser::parse_value(JsonValue& out, std::string& err, uint32_t& err_line, uint32_t& err_col) {
    skip_ws_and_comments();
    if (eof()) return fail("期望属性值，但到达文件末尾", err, err_line, err_col);

    if (peek() == '@') {
        return parse_at_ref_value(out, err, err_line, err_col);
    }
    if (peek() == '"' || starts_with("“")) {
        std::string s;
        if (!parse_string_literal(s, err, err_line, err_col)) return false;
        if (!validate_ref_string_if_needed(s, opts_.validate_paths, err)) {
            err_line = line_;
            err_col = col();
            return false;
        }
        out = JsonValue::make_string(std::move(s));
        return true;
    }
    if (peek() == '[') {
        return parse_array_value(out, err, err_line, err_col);
    }
    if (peek() == '{') {
        return parse_raw_object_block(out, err, err_line, err_col);
    }
    if ((peek() >= '0' && peek() <= '9') || peek() == '-' || peek() == '+' ||
        starts_with("－") || starts_with("＋")) {
        return parse_number_value(out, err, err_line, err_col);
    }

    const std::string word = read_ident();
    if (word == "真" || word == "true") {
        out = JsonValue::make_bool(true);
        return true;
    }
    if (word == "假" || word == "false") {
        out = JsonValue::make_bool(false);
        return true;
    }
    if (word == "空" || word == "null") {
        out = JsonValue::make_null();
        return true;
    }
    if (!word.empty()) {
        out = JsonValue::make_string(word);
        return true;
    }
    return fail("期望属性值", err, err_line, err_col);
}

} // namespace easy_lang::ui_dsl_detail
