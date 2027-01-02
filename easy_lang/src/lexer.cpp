#include "easy_lang/lexer.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace easy_lang {

namespace {

bool is_ascii_digit(unsigned char c) noexcept {
    return c >= '0' && c <= '9';
}

bool is_hex_digit(unsigned char c) noexcept {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool is_bin_digit(unsigned char c) noexcept {
    return c == '0' || c == '1';
}

int hex_value(unsigned char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

void append_utf8_codepoint(std::string& out, uint32_t cp) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

std::string_view trim_spaces(std::string_view sv) noexcept {
    while (!sv.empty()) {
        if (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r') {
            sv.remove_prefix(1);
        } else if (sv.starts_with("\xE3\x80\x80")) { // U+3000 full-width space
            sv.remove_prefix(3);
        } else {
            break;
        }
    }
    while (!sv.empty()) {
        if (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r') {
            sv.remove_suffix(1);
        } else if (sv.size() >= 3 && sv.ends_with("\xE3\x80\x80")) {
            sv.remove_suffix(3);
        } else {
            break;
        }
    }
    return sv;
}

bool is_non_ident_utf8_symbol(std::string_view tail) noexcept {
    static constexpr std::string_view kSymbols[] = {
        "（", "）", "［", "］", "｛", "｝", "【", "】",
        "，", "：", "；", "。", "．", "、",
        "＝", "≠", "＜", "＞", "≤", "≥", "≈", "？", "！",
        "＋", "－", "×", "＊", "÷", "／", "＼", "％",
        "“", "”", "‘", "’", "　",
    };
    for (std::string_view sym : kSymbols) {
        if (tail.starts_with(sym)) return true;
    }
    return false;
}

bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        const auto la = (ca >= 'A' && ca <= 'Z') ? static_cast<unsigned char>(ca - 'A' + 'a') : ca;
        const auto lb = (cb >= 'A' && cb <= 'Z') ? static_cast<unsigned char>(cb - 'A' + 'a') : cb;
        if (la != lb) return false;
    }
    return true;
}

bool is_leap_year(int year) noexcept {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

int days_in_month(int year, int month) noexcept {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) return 0;
    if (month == 2 && is_leap_year(year)) return 29;
    return kDays[month - 1];
}

bool parse_int_digits(std::string_view s, size_t& pos, int max_digits, int& out) noexcept {
    if (pos >= s.size() || !is_ascii_digit(static_cast<unsigned char>(s[pos]))) return false;
    int val = 0;
    int count = 0;
    while (pos < s.size() && is_ascii_digit(static_cast<unsigned char>(s[pos]))) {
        if (++count > max_digits) return false;
        val = val * 10 + (s[pos] - '0');
        ++pos;
    }
    out = val;
    return true;
}

void skip_spaces_sv(std::string_view s, size_t& pos) noexcept {
    while (pos < s.size()) {
        if (s[pos] == ' ' || s[pos] == '\t') {
            ++pos;
        } else if (s.substr(pos).starts_with("　")) {
            pos += 3;
        } else {
            break;
        }
    }
}

bool is_postfix_bracket_prev(TokenKind kind) noexcept {
    switch (kind) {
        case TokenKind::Ident:
        case TokenKind::RParen:
        case TokenKind::RBracket:
        case TokenKind::RBrace:
        case TokenKind::String:
        case TokenKind::Number:
        case TokenKind::DateTime:
        case TokenKind::ConstRef:
        case TokenKind::SubAddr:
        case TokenKind::BoolTrue:
        case TokenKind::BoolFalse:
            return true;
        default:
            return false;
    }
}

} // namespace

size_t utf8_char_length(unsigned char lead_byte) noexcept {
    if ((lead_byte & 0x80u) == 0u) return 1;
    if ((lead_byte & 0xE0u) == 0xC0u) return 2;
    if ((lead_byte & 0xF0u) == 0xE0u) return 3;
    if ((lead_byte & 0xF8u) == 0xF0u) return 4;
    return 1;
}

bool is_ident_start_utf8(std::string_view s, size_t offset) noexcept {
    if (offset >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[offset]);
    if (c >= 0x80u) {
        return !is_non_ident_utf8_symbol(s.substr(offset));
    }
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ident_continue_utf8(std::string_view s, size_t offset) noexcept {
    if (offset >= s.size()) return false;
    const auto c = static_cast<unsigned char>(s[offset]);
    if (is_ascii_digit(c)) return true;
    return is_ident_start_utf8(s, offset);
}

bool parse_ole_datetime(std::string_view inner, double& out_serial) noexcept {
    // Strictly accept Chinese ([YYYY年M月D日 [H时[M分[S秒]]]] / [YYYY年M月D日 H:M[:S]])
    // and ISO/slash ([YYYY-M-D [H:M[:S]]] / [YYYY/M/D [H:M[:S]]]) forms.
    // Explicitly rejects comma-separated lists like [1, 2, 3].
    inner = trim_spaces(inner);
    if (inner.empty()) return false;

    size_t pos = 0;
    int year = 0, month = 0, day = 0;
    int hour = 0, minute = 0, second = 0;

    if (!parse_int_digits(inner, pos, 4, year)) return false;

    bool chinese_date = false;
    char date_sep = 0;
    if (inner.substr(pos).starts_with("年")) {
        chinese_date = true;
        pos += std::string_view("年").size();
    } else if (pos < inner.size() && (inner[pos] == '-' || inner[pos] == '/')) {
        date_sep = inner[pos++];
    } else {
        return false;
    }

    if (!parse_int_digits(inner, pos, 2, month)) return false;
    if (chinese_date) {
        if (!inner.substr(pos).starts_with("月")) return false;
        pos += std::string_view("月").size();
    } else {
        if (pos >= inner.size() || inner[pos] != date_sep) return false;
        ++pos;
    }

    if (!parse_int_digits(inner, pos, 2, day)) return false;
    if (chinese_date) {
        if (!inner.substr(pos).starts_with("日")) return false;
        pos += std::string_view("日").size();
    }

    skip_spaces_sv(inner, pos);
    if (!chinese_date && pos < inner.size() && (inner[pos] == 'T' || inner[pos] == 't')) {
        ++pos;
    }

    if (pos < inner.size()) {
        if (!parse_int_digits(inner, pos, 2, hour)) return false;
        if (inner.substr(pos).starts_with("时")) {
            pos += std::string_view("时").size();
            if (pos < inner.size()) {
                if (!parse_int_digits(inner, pos, 2, minute)) return false;
                if (!inner.substr(pos).starts_with("分")) return false;
                pos += std::string_view("分").size();
                if (pos < inner.size()) {
                    if (!parse_int_digits(inner, pos, 2, second)) return false;
                    if (!inner.substr(pos).starts_with("秒")) return false;
                    pos += std::string_view("秒").size();
                }
            }
        } else if (pos < inner.size() && inner[pos] == ':') {
            ++pos;
            if (!parse_int_digits(inner, pos, 2, minute)) return false;
            if (pos < inner.size() && inner[pos] == ':') {
                ++pos;
                if (!parse_int_digits(inner, pos, 2, second)) return false;
            }
        } else {
            return false;
        }
    }

    skip_spaces_sv(inner, pos);
    if (pos != inner.size()) return false;

    if (year < 1 || year > 9999) return false;
    const int max_day = days_in_month(year, month);
    if (max_day == 0 || day < 1 || day > max_day) return false;
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return false;

    // Howard Hinnant civil-from-days formula, OLE Automation epoch 1899-12-30 = 0.0.
    const int64_t y = year - (month <= 2 ? 1 : 0);
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int64_t yoe = y - era * 400;
    const int64_t doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const int64_t days_since_unix = era * 146097 + doe - 719468;
    const int64_t ole_days = days_since_unix + 25569;
    const double frac = (hour * 3600.0 + minute * 60.0 + second) / 86400.0;
    out_serial = (ole_days >= 0) ? (static_cast<double>(ole_days) + frac)
                                 : (static_cast<double>(ole_days) - frac);
    return true;
}

std::string_view token_kind_name(TokenKind kind) noexcept {
    switch (kind) {
        case TokenKind::EndOfFile:    return "EndOfFile";
        case TokenKind::Newline:      return "Newline";
        case TokenKind::Comment:      return "Comment";
        case TokenKind::Ident:        return "Ident";
        case TokenKind::Number:       return "Number";
        case TokenKind::String:       return "String";
        case TokenKind::DateTime:     return "DateTime";
        case TokenKind::ConstRef:     return "ConstRef";
        case TokenKind::SubAddr:      return "SubAddr";
        case TokenKind::BoolTrue:     return "BoolTrue";
        case TokenKind::BoolFalse:    return "BoolFalse";
        case TokenKind::LParen:       return "LParen";
        case TokenKind::RParen:       return "RParen";
        case TokenKind::LBracket:     return "LBracket";
        case TokenKind::RBracket:     return "RBracket";
        case TokenKind::LBrace:       return "LBrace";
        case TokenKind::RBrace:       return "RBrace";
        case TokenKind::Comma:        return "Comma";
        case TokenKind::Colon:        return "Colon";
        case TokenKind::ColonColon:   return "ColonColon";
        case TokenKind::Dot:          return "Dot";
        case TokenKind::Semicolon:    return "Semicolon";
        case TokenKind::At:           return "At";
        case TokenKind::Equal:        return "Equal";
        case TokenKind::EqualEqual:   return "EqualEqual";
        case TokenKind::NotEqual:     return "NotEqual";
        case TokenKind::Less:         return "Less";
        case TokenKind::Greater:      return "Greater";
        case TokenKind::LessEqual:    return "LessEqual";
        case TokenKind::GreaterEqual: return "GreaterEqual";
        case TokenKind::Like:         return "Like";
        case TokenKind::Plus:         return "Plus";
        case TokenKind::Minus:        return "Minus";
        case TokenKind::Mul:          return "Mul";
        case TokenKind::Div:          return "Div";
        case TokenKind::IDiv:         return "IDiv";
        case TokenKind::Mod:          return "Mod";
        case TokenKind::And:          return "And";
        case TokenKind::Or:           return "Or";
        case TokenKind::Not:          return "Not";
    }
    return "Unknown";
}

namespace {

struct LexerState {
    std::string_view source;
    const LexOptions& opts;
    LexResult result;
    size_t i = 0;
    uint32_t line = 1;
    uint32_t line_start = 0;
    TokenKind prev_significant = TokenKind::EndOfFile;

    uint32_t current_col(size_t pos) const noexcept {
        return static_cast<uint32_t>(pos - line_start) + 1u;
    }

    void push_error(size_t start, size_t len, uint32_t ln, uint32_t col, std::string msg) {
        result.ok = false;
        result.diagnostics.push_back(LexDiagnostic{
            static_cast<uint32_t>(start),
            static_cast<uint32_t>(len),
            ln,
            col,
            std::move(msg),
        });
    }

    void emit(TokenKind kind, std::string text, size_t start, size_t len,
              uint32_t ln, uint32_t col,
              NumberBase base = NumberBase::Decimal, bool is_float = false) {
        Token tok;
        tok.kind = kind;
        tok.text = std::move(text);
        tok.offset = static_cast<uint32_t>(start);
        tok.length = static_cast<uint32_t>(len);
        tok.line = ln;
        tok.col = col;
        tok.number_base = base;
        tok.is_float = is_float;
        result.tokens.push_back(std::move(tok));
    }
};

// Line comments: ', //, ‘, ’
bool lex_comment(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    const std::string_view rest = st.source.substr(st.i);
    const auto c = static_cast<unsigned char>(st.source[st.i]);
    if (c != '\'' && !rest.starts_with("//") && !rest.starts_with("‘") && !rest.starts_with("’")) {
        return false;
    }

    size_t prefix_len = 1;
    if (rest.starts_with("//")) prefix_len = 2;
    else if (rest.starts_with("‘") || rest.starts_with("’")) prefix_len = 3;

    st.i += prefix_len;
    const size_t n = st.source.size();
    const size_t body_start = st.i;
    while (st.i < n && st.source[st.i] != '\n' && st.source[st.i] != '\r') {
        ++st.i;
    }
    if (st.opts.keep_comments) {
        const std::string_view body = trim_spaces(st.source.substr(body_start, st.i - body_start));
        st.emit(TokenKind::Comment, std::string(body), start, st.i - start, tok_line, tok_col);
    }
    return true;
}

// ASCII "..." and nested Chinese “...” string literals
bool lex_string(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    const size_t n = st.source.size();
    const auto c = static_cast<unsigned char>(st.source[st.i]);

    // ASCII string literal: "..."
    if (c == '"') {
        ++st.i;
        std::string val;
        bool closed = false;
        while (st.i < n) {
            const char ch = st.source[st.i];
            if (ch == '\n' || ch == '\r') {
                break;
            }
            if (ch == '"') {
                ++st.i;
                closed = true;
                break;
            }
            if (st.opts.ascii_string_escapes && ch == '\\' && st.i + 1 < n) {
                const char next = st.source[st.i + 1];
                if (next == '"') { val.push_back('"'); st.i += 2; continue; }
                if (next == '\\') { val.push_back('\\'); st.i += 2; continue; }
                if (next == 'n') { val.push_back('\n'); st.i += 2; continue; }
                if (next == 'r') { val.push_back('\r'); st.i += 2; continue; }
                if (next == 't') { val.push_back('\t'); st.i += 2; continue; }
                if (next == '0') { val.push_back('\0'); st.i += 2; continue; }
                if (next == 'u' && st.i + 5 < n) {
                    const int h0 = hex_value(static_cast<unsigned char>(st.source[st.i + 2]));
                    const int h1 = hex_value(static_cast<unsigned char>(st.source[st.i + 3]));
                    const int h2 = hex_value(static_cast<unsigned char>(st.source[st.i + 4]));
                    const int h3 = hex_value(static_cast<unsigned char>(st.source[st.i + 5]));
                    if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                        const uint32_t cp = (static_cast<uint32_t>(h0) << 12u) |
                                            (static_cast<uint32_t>(h1) << 8u) |
                                            (static_cast<uint32_t>(h2) << 4u) |
                                            static_cast<uint32_t>(h3);
                        append_utf8_codepoint(val, cp);
                        st.i += 6;
                        continue;
                    }
                }
                // Preserve unrecognized backslash sequences verbatim (e.g. Windows paths).
                val.push_back(ch);
                ++st.i;
                continue;
            }
            val.push_back(ch);
            ++st.i;
        }
        if (!closed) {
            st.push_error(start, st.i - start, tok_line, tok_col, "文本字面量缺少闭合双引号 \"");
        }
        st.emit(TokenKind::String, std::move(val), start, st.i - start, tok_line, tok_col);
        st.prev_significant = TokenKind::String;
        return true;
    }

    // Nested Chinese string literal: “...”
    if (st.source.substr(st.i).starts_with("“")) {
        st.i += 3;
        int depth = 1;
        std::string val;
        while (st.i < n && depth > 0) {
            if (st.source[st.i] == '\r' || st.source[st.i] == '\n') {
                if (st.source[st.i] == '\r' && st.i + 1 < n && st.source[st.i + 1] == '\n') {
                    val.push_back('\r');
                    val.push_back('\n');
                    st.i += 2;
                } else {
                    val.push_back(st.source[st.i++]);
                }
                ++st.line;
                st.line_start = static_cast<uint32_t>(st.i);
                continue;
            }
            const std::string_view r = st.source.substr(st.i);
            if (r.starts_with("“")) {
                ++depth;
                val += "“";
                st.i += 3;
            } else if (r.starts_with("”")) {
                --depth;
                if (depth > 0) val += "”";
                st.i += 3;
            } else {
                val.push_back(st.source[st.i++]);
            }
        }
        if (depth != 0) {
            st.push_error(start, st.i - start, tok_line, tok_col, "中文文本字面量缺少闭合右引号 ”");
        }
        st.emit(TokenKind::String, std::move(val), start, st.i - start, tok_line, tok_col);
        st.prev_significant = TokenKind::String;
        return true;
    }

    return false;
}

// '[': Prefix OLE DateTime literal vs JSON array / postfix subscript.
bool lex_date_literal(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    if (static_cast<unsigned char>(st.source[st.i]) != '[') {
        return false;
    }
    const size_t n = st.source.size();
    if (!is_postfix_bracket_prev(st.prev_significant)) {
        size_t close = st.i + 1;
        while (close < n && st.source[close] != ']' && st.source[close] != '\n' && st.source[close] != '\r') {
            ++close;
        }
        if (close < n && st.source[close] == ']') {
            const std::string_view inner = trim_spaces(st.source.substr(st.i + 1, close - st.i - 1));
            double serial = 0.0;
            if (parse_ole_datetime(inner, serial)) {
                st.i = close + 1;
                st.emit(TokenKind::DateTime, std::string(inner), start, st.i - start, tok_line, tok_col);
                st.prev_significant = TokenKind::DateTime;
                return true;
            }
        }
    }
    ++st.i;
    st.emit(TokenKind::LBracket, "[", start, 1, tok_line, tok_col);
    st.prev_significant = TokenKind::LBracket;
    return true;
}

// #常量 / #枚举.成员 / #库::枚举.成员
bool lex_const_ref(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    if (static_cast<unsigned char>(st.source[st.i]) != '#') {
        return false;
    }
    const size_t n = st.source.size();
    ++st.i;
    std::string name;
    bool need_segment = true;
    while (st.i < n) {
        if (need_segment) {
            if (!is_ident_start_utf8(st.source, st.i)) break;
            while (st.i < n && is_ident_continue_utf8(st.source, st.i)) {
                const size_t len = utf8_char_length(static_cast<unsigned char>(st.source[st.i]));
                const size_t step = (st.i + len <= n) ? len : (n - st.i);
                name.append(st.source.substr(st.i, step));
                st.i += step;
            }
            need_segment = false;
        } else if (st.source[st.i] == '.') {
            name.push_back('.');
            ++st.i;
            need_segment = true;
        } else if (st.source.substr(st.i).starts_with("．")) {
            name.push_back('.');
            st.i += 3;
            need_segment = true;
        } else if (st.source.substr(st.i).starts_with("::") && st.i + 2 < n &&
                   is_ident_start_utf8(st.source, st.i + 2)) {
            name += "::";
            st.i += 2;
            need_segment = true;
        } else {
            break;
        }
    }
    if (name.empty() || need_segment) {
        st.push_error(start, st.i - start, tok_line, tok_col, "常量符号 '#' 后的名称不完整");
    }
    st.emit(TokenKind::ConstRef, std::move(name), start, st.i - start, tok_line, tok_col);
    st.prev_significant = TokenKind::ConstRef;
    return true;
}

// '&&' vs '&子程序'
bool lex_sub_addr(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    if (static_cast<unsigned char>(st.source[st.i]) != '&') {
        return false;
    }
    const size_t n = st.source.size();
    if (st.i + 1 < n && st.source[st.i + 1] == '&') {
        st.i += 2;
        st.emit(TokenKind::And, "&&", start, 2, tok_line, tok_col);
        st.prev_significant = TokenKind::And;
        return true;
    }
    ++st.i;
    std::string target;
    bool need_segment = true;
    while (st.i < n) {
        if (need_segment) {
            if (!is_ident_start_utf8(st.source, st.i)) break;
            while (st.i < n && is_ident_continue_utf8(st.source, st.i)) {
                const size_t len = utf8_char_length(static_cast<unsigned char>(st.source[st.i]));
                const size_t step = (st.i + len <= n) ? len : (n - st.i);
                target.append(st.source.substr(st.i, step));
                st.i += step;
            }
            need_segment = false;
        } else if (st.source.substr(st.i).starts_with("::") && st.i + 2 < n &&
                   is_ident_start_utf8(st.source, st.i + 2)) {
            target += "::";
            st.i += 2;
            need_segment = true;
        } else {
            break;
        }
    }
    if (target.empty() || need_segment) {
        st.push_error(start, st.i - start, tok_line, tok_col, "子程序地址符 '&' 后缺少有效的子程序名");
    }
    st.emit(TokenKind::SubAddr, std::move(target), start, st.i - start, tok_line, tok_col);
    st.prev_significant = TokenKind::SubAddr;
    return true;
}

// Numeric literals: decimal, float with exponent, 1_000, 0xFF_FF, 0b1010_0101
bool lex_number(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    const auto c = static_cast<unsigned char>(st.source[st.i]);
    if (!is_ascii_digit(c)) {
        return false;
    }

    const size_t n = st.source.size();
    NumberBase base = NumberBase::Decimal;
    bool is_float = false;
    bool bad_number = false;

    auto scan_digits = [&](auto pred, bool require_one, const char* empty_err) -> bool {
        size_t digits = 0;
        while (st.i < n) {
            const auto ch = static_cast<unsigned char>(st.source[st.i]);
            if (pred(ch)) {
                ++digits;
                ++st.i;
            } else if (ch == '_') {
                if (digits == 0 || st.i + 1 >= n || !pred(static_cast<unsigned char>(st.source[st.i + 1]))) {
                    st.push_error(start, (st.i - start) + 1, tok_line, tok_col, "数字分隔符 '_' 必须位于两个有效数字之间");
                    bad_number = true;
                    ++st.i;
                    return false;
                }
                ++st.i;
            } else {
                break;
            }
        }
        if (require_one && digits == 0) {
            st.push_error(start, st.i - start, tok_line, tok_col, empty_err);
            bad_number = true;
            return false;
        }
        return true;
    };

    if (c == '0' && st.i + 1 < n && (st.source[st.i + 1] == 'x' || st.source[st.i + 1] == 'X')) {
        base = NumberBase::Hex;
        st.i += 2;
        scan_digits(is_hex_digit, true, "十六进制字面量缺少有效数字");
    } else if (c == '0' && st.i + 1 < n && (st.source[st.i + 1] == 'b' || st.source[st.i + 1] == 'B')) {
        base = NumberBase::Binary;
        st.i += 2;
        if (scan_digits(is_bin_digit, true, "二进制字面量缺少有效数字 (0/1)")) {
            if (st.i < n && is_ascii_digit(static_cast<unsigned char>(st.source[st.i]))) {
                while (st.i < n && (is_ascii_digit(static_cast<unsigned char>(st.source[st.i])) || st.source[st.i] == '_')) {
                    ++st.i;
                }
                st.push_error(start, st.i - start, tok_line, tok_col, "二进制字面量包含非 0/1 数字");
                bad_number = true;
            }
        }
    } else {
        scan_digits(is_ascii_digit, true, "数字字面量无效");
        if (!bad_number && st.i < n && st.source[st.i] == '.' && st.i + 1 < n &&
            is_ascii_digit(static_cast<unsigned char>(st.source[st.i + 1]))) {
            is_float = true;
            ++st.i;
            scan_digits(is_ascii_digit, true, "小数部分缺少数字");
        }
        if (!bad_number && st.i < n && (st.source[st.i] == 'e' || st.source[st.i] == 'E')) {
            size_t j = st.i + 1;
            if (j < n && (st.source[j] == '+' || st.source[j] == '-')) ++j;
            if (j < n && is_ascii_digit(static_cast<unsigned char>(st.source[j]))) {
                is_float = true;
                st.i = j;
                scan_digits(is_ascii_digit, true, "科学计数法指数部分缺少数字");
            } else if (j < n && st.source[j] == '_') {
                st.i = j + 1;
                st.push_error(start, st.i - start, tok_line, tok_col, "科学计数法指数前不允许使用下划线 '_'");
                bad_number = true;
            }
        }
    }

    std::string normalized(st.source.substr(start, st.i - start));
    std::erase(normalized, '_');
    st.emit(TokenKind::Number, std::move(normalized), start, st.i - start, tok_line, tok_col, base, is_float);
    st.prev_significant = TokenKind::Number;
    return true;
}

// Multi-byte, multi-character, and single-char operators & delimiters
bool lex_operator(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    struct OpMapping {
        std::string_view lit;
        TokenKind kind;
        const char* canonical;
    };
    static constexpr OpMapping kOpMappings[] = {
        // Multi-char full-width / mixed combinations first
        {"：：", TokenKind::ColonColon, "::"},
        {"？＝", TokenKind::Like, "?="},
        {"？=", TokenKind::Like, "?="},
        {"?＝", TokenKind::Like, "?="},
        {"！＝", TokenKind::NotEqual, "<>"},
        {"！=", TokenKind::NotEqual, "<>"},
        {"!＝", TokenKind::NotEqual, "<>"},
        {"＜＝", TokenKind::LessEqual, "<="},
        {"＞＝", TokenKind::GreaterEqual, ">="},
        {"＜＞", TokenKind::NotEqual, "<>"},

        // Single full-width operators & punctuation (note × and ÷ are 2-byte UTF-8)
        {"（", TokenKind::LParen, "("},
        {"）", TokenKind::RParen, ")"},
        {"［", TokenKind::LBracket, "["},
        {"］", TokenKind::RBracket, "]"},
        {"｛", TokenKind::LBrace, "{"},
        {"｝", TokenKind::RBrace, "}"},
        {"，", TokenKind::Comma, ","},
        {"：", TokenKind::Colon, ":"},
        {"．", TokenKind::Dot, "."},
        {"；", TokenKind::Semicolon, ";"},
        {"＝", TokenKind::Equal, "="},
        {"≠", TokenKind::NotEqual, "<>"},
        {"≤", TokenKind::LessEqual, "<="},
        {"≥", TokenKind::GreaterEqual, ">="},
        {"≈", TokenKind::Like, "?="},
        {"＜", TokenKind::Less, "<"},
        {"＞", TokenKind::Greater, ">"},
        {"＋", TokenKind::Plus, "+"},
        {"－", TokenKind::Minus, "-"},
        {"×", TokenKind::Mul, "*"},
        {"＊", TokenKind::Mul, "*"},
        {"÷", TokenKind::Div, "/"},
        {"／", TokenKind::Div, "/"},
        {"＼", TokenKind::IDiv, "\\"},
        {"％", TokenKind::Mod, "%"},
        {"！", TokenKind::Not, "!"},

        // Multi-char ASCII operators
        {"::", TokenKind::ColonColon, "::"},
        {"==", TokenKind::EqualEqual, "=="},
        {"<>", TokenKind::NotEqual, "<>"},
        {"!=", TokenKind::NotEqual, "<>"},
        {"<=", TokenKind::LessEqual, "<="},
        {">=", TokenKind::GreaterEqual, ">="},
        {"?=", TokenKind::Like, "?="},
        {"||", TokenKind::Or, "||"},
    };

    const std::string_view rest = st.source.substr(st.i);
    for (const auto& op : kOpMappings) {
        if (rest.starts_with(op.lit)) {
            st.i += op.lit.size();
            st.emit(op.kind, op.canonical, start, op.lit.size(), tok_line, tok_col);
            st.prev_significant = op.kind;
            return true;
        }
    }

    // Single-char ASCII operators & delimiters
    const auto c = static_cast<unsigned char>(st.source[st.i]);
    TokenKind single_kind = TokenKind::EndOfFile;
    const char* single_text = "";
    switch (c) {
        case '(':  single_kind = TokenKind::LParen;    single_text = "(";  break;
        case ')':  single_kind = TokenKind::RParen;    single_text = ")";  break;
        case ']':  single_kind = TokenKind::RBracket;  single_text = "]";  break;
        case '{':  single_kind = TokenKind::LBrace;    single_text = "{";  break;
        case '}':  single_kind = TokenKind::RBrace;    single_text = "}";  break;
        case ',':  single_kind = TokenKind::Comma;     single_text = ",";  break;
        case ':':  single_kind = TokenKind::Colon;     single_text = ":";  break;
        case '.':  single_kind = TokenKind::Dot;       single_text = ".";  break;
        case ';':  single_kind = TokenKind::Semicolon; single_text = ";";  break;
        case '@':  single_kind = TokenKind::At;        single_text = "@";  break;
        case '=':  single_kind = TokenKind::Equal;     single_text = "=";  break;
        case '<':  single_kind = TokenKind::Less;      single_text = "<";  break;
        case '>':  single_kind = TokenKind::Greater;   single_text = ">";  break;
        case '+':  single_kind = TokenKind::Plus;      single_text = "+";  break;
        case '-':  single_kind = TokenKind::Minus;     single_text = "-";  break;
        case '*':  single_kind = TokenKind::Mul;       single_text = "*";  break;
        case '/':  single_kind = TokenKind::Div;       single_text = "/";  break;
        case '\\': single_kind = TokenKind::IDiv;      single_text = "\\"; break;
        case '%':  single_kind = TokenKind::Mod;       single_text = "%";  break;
        case '!':  single_kind = TokenKind::Not;       single_text = "!";  break;
        default:   return false;
    }

    ++st.i;
    st.emit(single_kind, single_text, start, 1, tok_line, tok_col);
    st.prev_significant = single_kind;
    return true;
}

// Identifiers & Chinese/logic keywords (真, 假, 且, 或, 非)
bool lex_ident_or_keyword(LexerState& st, size_t start, uint32_t tok_line, uint32_t tok_col) {
    if (!is_ident_start_utf8(st.source, st.i)) {
        return false;
    }

    const size_t n = st.source.size();
    while (st.i < n && is_ident_continue_utf8(st.source, st.i)) {
        const size_t len = utf8_char_length(static_cast<unsigned char>(st.source[st.i]));
        st.i += (st.i + len <= n) ? len : (n - st.i);
    }

    const std::string_view word = st.source.substr(start, st.i - start);
    TokenKind kind = TokenKind::Ident;
    std::string text;
    if (word == "真") {
        kind = TokenKind::BoolTrue;
        text = "真";
    } else if (word == "假") {
        kind = TokenKind::BoolFalse;
        text = "假";
    } else if (word == "且") {
        kind = TokenKind::And;
        text = "&&";
    } else if (word == "或") {
        kind = TokenKind::Or;
        text = "||";
    } else if (word == "非") {
        kind = TokenKind::Not;
        text = "!";
    } else if (st.opts.allow_english_logic_keywords && ascii_iequals(word, "and")) {
        kind = TokenKind::And;
        text = "&&";
    } else if (st.opts.allow_english_logic_keywords && ascii_iequals(word, "or")) {
        kind = TokenKind::Or;
        text = "||";
    } else if (st.opts.allow_english_logic_keywords && ascii_iequals(word, "not")) {
        kind = TokenKind::Not;
        text = "!";
    } else if (st.opts.allow_english_logic_keywords && ascii_iequals(word, "mod")) {
        kind = TokenKind::Mod;
        text = "%";
    } else {
        text = std::string(word);
    }

    st.emit(kind, std::move(text), start, st.i - start, tok_line, tok_col);
    st.prev_significant = kind;
    return true;
}

} // namespace

LexResult lex_source(std::string_view source, const LexOptions& opts) {
    LexerState st{source, opts, {}, 0, 1, 0, TokenKind::EndOfFile};
    const size_t n = source.size();

    // Skip UTF-8 BOM if present at byte 0.
    if (n >= 3 &&
        static_cast<unsigned char>(source[0]) == 0xEFu &&
        static_cast<unsigned char>(source[1]) == 0xBBu &&
        static_cast<unsigned char>(source[2]) == 0xBFu) {
        st.i = 3;
        st.line_start = 3;
    }

    while (st.i < n) {
        const auto c = static_cast<unsigned char>(source[st.i]);

        // Horizontal whitespace (including full-width U+3000 space).
        if (c == ' ' || c == '\t') {
            ++st.i;
            continue;
        }
        if (source.substr(st.i).starts_with("\xE3\x80\x80")) {
            st.i += 3;
            continue;
        }

        // Line endings (\r\n, \n, \r).
        if (c == '\r' || c == '\n') {
            const size_t start = st.i;
            const uint32_t ln = st.line;
            const uint32_t col = st.current_col(start);
            if (c == '\r' && st.i + 1 < n && source[st.i + 1] == '\n') {
                st.i += 2;
            } else {
                ++st.i;
            }
            if (opts.keep_newlines) {
                st.emit(TokenKind::Newline, "\n", start, st.i - start, ln, col);
            }
            st.prev_significant = TokenKind::Newline;
            ++st.line;
            st.line_start = static_cast<uint32_t>(st.i);
            continue;
        }

        const size_t start = st.i;
        const uint32_t tok_line = st.line;
        const uint32_t tok_col = st.current_col(start);

        if (lex_comment(st, start, tok_line, tok_col)) continue;
        if (lex_string(st, start, tok_line, tok_col)) continue;
        if (lex_date_literal(st, start, tok_line, tok_col)) continue;
        if (lex_const_ref(st, start, tok_line, tok_col)) continue;
        if (lex_sub_addr(st, start, tok_line, tok_col)) continue;
        if (lex_number(st, start, tok_line, tok_col)) continue;
        if (lex_operator(st, start, tok_line, tok_col)) continue;
        if (lex_ident_or_keyword(st, start, tok_line, tok_col)) continue;

        // Unrecognized character
        const size_t char_len = utf8_char_length(c);
        const size_t step = (st.i + char_len <= n) ? char_len : (n - st.i);
        const std::string bad(source.substr(st.i, step));
        st.i += step;
        st.push_error(start, step, tok_line, tok_col, "无法识别的字符: '" + bad + "'");
    }

    st.emit(TokenKind::EndOfFile, {}, n, 0, st.line, st.current_col(n));
    return std::move(st.result);
}

} // namespace easy_lang
