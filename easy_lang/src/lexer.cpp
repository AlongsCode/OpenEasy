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

LexResult lex_source(std::string_view source, const LexOptions& opts) {
    LexResult result;
    const size_t n = source.size();
    size_t i = 0;
    uint32_t line = 1;
    uint32_t line_start = 0;

    // Skip UTF-8 BOM if present at byte 0.
    if (n >= 3 &&
        static_cast<unsigned char>(source[0]) == 0xEFu &&
        static_cast<unsigned char>(source[1]) == 0xBBu &&
        static_cast<unsigned char>(source[2]) == 0xBFu) {
        i = 3;
        line_start = 3;
    }

    auto current_col = [&](size_t pos) noexcept -> uint32_t {
        return static_cast<uint32_t>(pos - line_start) + 1u;
    };

    auto push_error = [&](size_t start, size_t len, uint32_t ln, uint32_t col, std::string msg) {
        result.ok = false;
        result.diagnostics.push_back(LexDiagnostic{
            static_cast<uint32_t>(start),
            static_cast<uint32_t>(len),
            ln,
            col,
            std::move(msg),
        });
    };

    auto emit = [&](TokenKind kind, std::string text, size_t start, size_t len, uint32_t ln, uint32_t col,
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
    };

    TokenKind prev_significant = TokenKind::EndOfFile;

    while (i < n) {
        const std::string_view rest = source.substr(i);
        const auto c = static_cast<unsigned char>(source[i]);

        // Horizontal whitespace (including full-width U+3000 space).
        if (c == ' ' || c == '\t') {
            ++i;
            continue;
        }
        if (rest.starts_with("\xE3\x80\x80")) {
            i += 3;
            continue;
        }

        // Line endings (\r\n, \n, \r).
        if (c == '\r' || c == '\n') {
            const size_t start = i;
            const uint32_t ln = line;
            const uint32_t col = current_col(start);
            if (c == '\r' && i + 1 < n && source[i + 1] == '\n') {
                i += 2;
            } else {
                ++i;
            }
            if (opts.keep_newlines) {
                emit(TokenKind::Newline, "\n", start, i - start, ln, col);
            }
            prev_significant = TokenKind::Newline;
            ++line;
            line_start = static_cast<uint32_t>(i);
            continue;
        }

        const size_t start = i;
        const uint32_t tok_line = line;
        const uint32_t tok_col = current_col(start);

        // Line comments: ', //, ‘, ’
        if (c == '\'' || rest.starts_with("//") || rest.starts_with("‘") || rest.starts_with("’")) {
            size_t prefix_len = 1;
            if (rest.starts_with("//")) prefix_len = 2;
            else if (rest.starts_with("‘") || rest.starts_with("’")) prefix_len = 3;
            i += prefix_len;
            const size_t body_start = i;
            while (i < n && source[i] != '\n' && source[i] != '\r') {
                ++i;
            }
            if (opts.keep_comments) {
                const std::string_view body = trim_spaces(source.substr(body_start, i - body_start));
                emit(TokenKind::Comment, std::string(body), start, i - start, tok_line, tok_col);
            }
            continue;
        }

        // ASCII string literal: "..."
        if (c == '"') {
            ++i;
            std::string val;
            bool closed = false;
            while (i < n) {
                const char ch = source[i];
                if (ch == '\n' || ch == '\r') {
                    break;
                }
                if (ch == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                if (opts.ascii_string_escapes && ch == '\\' && i + 1 < n) {
                    const char next = source[i + 1];
                    if (next == '"') { val.push_back('"'); i += 2; continue; }
                    if (next == '\\') { val.push_back('\\'); i += 2; continue; }
                    if (next == 'n') { val.push_back('\n'); i += 2; continue; }
                    if (next == 'r') { val.push_back('\r'); i += 2; continue; }
                    if (next == 't') { val.push_back('\t'); i += 2; continue; }
                    if (next == '0') { val.push_back('\0'); i += 2; continue; }
                    if (next == 'u' && i + 5 < n) {
                        const int h0 = hex_value(static_cast<unsigned char>(source[i + 2]));
                        const int h1 = hex_value(static_cast<unsigned char>(source[i + 3]));
                        const int h2 = hex_value(static_cast<unsigned char>(source[i + 4]));
                        const int h3 = hex_value(static_cast<unsigned char>(source[i + 5]));
                        if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                            const uint32_t cp = (static_cast<uint32_t>(h0) << 12u) |
                                                (static_cast<uint32_t>(h1) << 8u) |
                                                (static_cast<uint32_t>(h2) << 4u) |
                                                static_cast<uint32_t>(h3);
                            append_utf8_codepoint(val, cp);
                            i += 6;
                            continue;
                        }
                    }
                    // Preserve unrecognized backslash sequences verbatim (e.g. Windows paths).
                    val.push_back(ch);
                    ++i;
                    continue;
                }
                val.push_back(ch);
                ++i;
            }
            if (!closed) {
                push_error(start, i - start, tok_line, tok_col, "文本字面量缺少闭合双引号 \"");
            }
            emit(TokenKind::String, std::move(val), start, i - start, tok_line, tok_col);
            prev_significant = TokenKind::String;
            continue;
        }

        // Nested Chinese string literal: “...”
        if (rest.starts_with("“")) {
            i += 3;
            int depth = 1;
            std::string val;
            while (i < n && depth > 0) {
                if (source[i] == '\r' || source[i] == '\n') {
                    if (source[i] == '\r' && i + 1 < n && source[i + 1] == '\n') {
                        val.push_back('\r');
                        val.push_back('\n');
                        i += 2;
                    } else {
                        val.push_back(source[i++]);
                    }
                    ++line;
                    line_start = static_cast<uint32_t>(i);
                    continue;
                }
                const std::string_view r = source.substr(i);
                if (r.starts_with("“")) {
                    ++depth;
                    val += "“";
                    i += 3;
                } else if (r.starts_with("”")) {
                    --depth;
                    if (depth > 0) val += "”";
                    i += 3;
                } else {
                    val.push_back(source[i++]);
                }
            }
            if (depth != 0) {
                push_error(start, i - start, tok_line, tok_col, "中文文本字面量缺少闭合右引号 ”");
            }
            emit(TokenKind::String, std::move(val), start, i - start, tok_line, tok_col);
            prev_significant = TokenKind::String;
            continue;
        }

        // '[': Prefix OLE DateTime literal vs JSON array / postfix subscript.
        if (c == '[') {
            if (!is_postfix_bracket_prev(prev_significant)) {
                size_t close = i + 1;
                while (close < n && source[close] != ']' && source[close] != '\n' && source[close] != '\r') {
                    ++close;
                }
                if (close < n && source[close] == ']') {
                    const std::string_view inner = trim_spaces(source.substr(i + 1, close - i - 1));
                    double serial = 0.0;
                    if (parse_ole_datetime(inner, serial)) {
                        i = close + 1;
                        emit(TokenKind::DateTime, std::string(inner), start, i - start, tok_line, tok_col);
                        prev_significant = TokenKind::DateTime;
                        continue;
                    }
                }
            }
            ++i;
            emit(TokenKind::LBracket, "[", start, 1, tok_line, tok_col);
            prev_significant = TokenKind::LBracket;
            continue;
        }

        // #常量 / #枚举.成员 / #库::枚举.成员
        if (c == '#') {
            ++i;
            std::string name;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_utf8(source, i)) break;
                    while (i < n && is_ident_continue_utf8(source, i)) {
                        const size_t len = utf8_char_length(static_cast<unsigned char>(source[i]));
                        const size_t step = (i + len <= n) ? len : (n - i);
                        name.append(source.substr(i, step));
                        i += step;
                    }
                    need_segment = false;
                } else if (source[i] == '.') {
                    name.push_back('.');
                    ++i;
                    need_segment = true;
                } else if (source.substr(i).starts_with("．")) {
                    name.push_back('.');
                    i += 3;
                    need_segment = true;
                } else if (source.substr(i).starts_with("::") && i + 2 < n && is_ident_start_utf8(source, i + 2)) {
                    name += "::";
                    i += 2;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (name.empty() || need_segment) {
                push_error(start, i - start, tok_line, tok_col, "常量符号 '#' 后的名称不完整");
            }
            emit(TokenKind::ConstRef, std::move(name), start, i - start, tok_line, tok_col);
            prev_significant = TokenKind::ConstRef;
            continue;
        }

        // '&&' vs '&子程序'
        if (c == '&') {
            if (i + 1 < n && source[i + 1] == '&') {
                i += 2;
                emit(TokenKind::And, "&&", start, 2, tok_line, tok_col);
                prev_significant = TokenKind::And;
                continue;
            }
            ++i;
            std::string target;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_utf8(source, i)) break;
                    while (i < n && is_ident_continue_utf8(source, i)) {
                        const size_t len = utf8_char_length(static_cast<unsigned char>(source[i]));
                        const size_t step = (i + len <= n) ? len : (n - i);
                        target.append(source.substr(i, step));
                        i += step;
                    }
                    need_segment = false;
                } else if (source.substr(i).starts_with("::") && i + 2 < n && is_ident_start_utf8(source, i + 2)) {
                    target += "::";
                    i += 2;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (target.empty() || need_segment) {
                push_error(start, i - start, tok_line, tok_col, "子程序地址符 '&' 后缺少有效的子程序名");
            }
            emit(TokenKind::SubAddr, std::move(target), start, i - start, tok_line, tok_col);
            prev_significant = TokenKind::SubAddr;
            continue;
        }

        // Numeric literals: decimal, float with exponent, 1_000, 0xFF_FF, 0b1010_0101
        if (is_ascii_digit(c)) {
            NumberBase base = NumberBase::Decimal;
            bool is_float = false;
            bool bad_number = false;

            auto scan_digits = [&](auto pred, bool require_one, const char* empty_err) -> bool {
                const size_t begin = i;
                size_t digits = 0;
                while (i < n) {
                    const auto ch = static_cast<unsigned char>(source[i]);
                    if (pred(ch)) {
                        ++digits;
                        ++i;
                    } else if (ch == '_') {
                        if (digits == 0 || i + 1 >= n || !pred(static_cast<unsigned char>(source[i + 1]))) {
                            push_error(start, (i - start) + 1, tok_line, tok_col, "数字分隔符 '_' 必须位于两个有效数字之间");
                            bad_number = true;
                            ++i;
                            return false;
                        }
                        ++i;
                    } else {
                        break;
                    }
                }
                if (require_one && digits == 0) {
                    push_error(start, i - start, tok_line, tok_col, empty_err);
                    bad_number = true;
                    return false;
                }
                (void)begin;
                return true;
            };

            if (c == '0' && i + 1 < n && (source[i + 1] == 'x' || source[i + 1] == 'X')) {
                base = NumberBase::Hex;
                i += 2;
                scan_digits(is_hex_digit, true, "十六进制字面量缺少有效数字");
            } else if (c == '0' && i + 1 < n && (source[i + 1] == 'b' || source[i + 1] == 'B')) {
                base = NumberBase::Binary;
                i += 2;
                if (scan_digits(is_bin_digit, true, "二进制字面量缺少有效数字 (0/1)")) {
                    if (i < n && is_ascii_digit(static_cast<unsigned char>(source[i]))) {
                        while (i < n && (is_ascii_digit(static_cast<unsigned char>(source[i])) || source[i] == '_')) {
                            ++i;
                        }
                        push_error(start, i - start, tok_line, tok_col, "二进制字面量包含非 0/1 数字");
                        bad_number = true;
                    }
                }
            } else {
                scan_digits(is_ascii_digit, true, "数字字面量无效");
                if (!bad_number && i < n && source[i] == '.' && i + 1 < n &&
                    is_ascii_digit(static_cast<unsigned char>(source[i + 1]))) {
                    is_float = true;
                    ++i;
                    scan_digits(is_ascii_digit, true, "小数部分缺少数字");
                }
                if (!bad_number && i < n && (source[i] == 'e' || source[i] == 'E')) {
                    size_t j = i + 1;
                    if (j < n && (source[j] == '+' || source[j] == '-')) ++j;
                    if (j < n && is_ascii_digit(static_cast<unsigned char>(source[j]))) {
                        is_float = true;
                        i = j;
                        scan_digits(is_ascii_digit, true, "科学计数法指数部分缺少数字");
                    } else if (j < n && source[j] == '_') {
                        i = j + 1;
                        push_error(start, i - start, tok_line, tok_col, "科学计数法指数前不允许使用下划线 '_'");
                        bad_number = true;
                    }
                }
            }

            std::string normalized(source.substr(start, i - start));
            std::erase(normalized, '_');
            emit(TokenKind::Number, std::move(normalized), start, i - start, tok_line, tok_col, base, is_float);
            prev_significant = TokenKind::Number;
            continue;
        }

        // Multi-byte & multi-character operators / delimiters
        auto match_op = [&](std::string_view lit, TokenKind kind, const char* canonical) -> bool {
            if (!rest.starts_with(lit)) return false;
            i += lit.size();
            emit(kind, canonical, start, lit.size(), tok_line, tok_col);
            prev_significant = kind;
            return true;
        };

        // Multi-char full-width / mixed combinations first
        if (match_op("：：", TokenKind::ColonColon, "::")) continue;
        if (match_op("？＝", TokenKind::Like, "?=")) continue;
        if (match_op("？=", TokenKind::Like, "?=")) continue;
        if (match_op("?＝", TokenKind::Like, "?=")) continue;
        if (match_op("！＝", TokenKind::NotEqual, "<>")) continue;
        if (match_op("！=", TokenKind::NotEqual, "<>")) continue;
        if (match_op("!＝", TokenKind::NotEqual, "<>")) continue;
        if (match_op("＜＝", TokenKind::LessEqual, "<=")) continue;
        if (match_op("＞＝", TokenKind::GreaterEqual, ">=")) continue;
        if (match_op("＜＞", TokenKind::NotEqual, "<>")) continue;

        // Single full-width operators & punctuation (note × and ÷ are 2-byte UTF-8)
        if (match_op("（", TokenKind::LParen, "(")) continue;
        if (match_op("）", TokenKind::RParen, ")")) continue;
        if (match_op("［", TokenKind::LBracket, "[")) continue;
        if (match_op("］", TokenKind::RBracket, "]")) continue;
        if (match_op("｛", TokenKind::LBrace, "{")) continue;
        if (match_op("｝", TokenKind::RBrace, "}")) continue;
        if (match_op("，", TokenKind::Comma, ",")) continue;
        if (match_op("：", TokenKind::Colon, ":")) continue;
        if (match_op("．", TokenKind::Dot, ".")) continue;
        if (match_op("；", TokenKind::Semicolon, ";")) continue;
        if (match_op("＝", TokenKind::Equal, "=")) continue;
        if (match_op("≠", TokenKind::NotEqual, "<>")) continue;
        if (match_op("≤", TokenKind::LessEqual, "<=")) continue;
        if (match_op("≥", TokenKind::GreaterEqual, ">=")) continue;
        if (match_op("≈", TokenKind::Like, "?=")) continue;
        if (match_op("＜", TokenKind::Less, "<")) continue;
        if (match_op("＞", TokenKind::Greater, ">")) continue;
        if (match_op("＋", TokenKind::Plus, "+")) continue;
        if (match_op("－", TokenKind::Minus, "-")) continue;
        if (match_op("×", TokenKind::Mul, "*")) continue;
        if (match_op("＊", TokenKind::Mul, "*")) continue;
        if (match_op("÷", TokenKind::Div, "/")) continue;
        if (match_op("／", TokenKind::Div, "/")) continue;
        if (match_op("＼", TokenKind::IDiv, "\\")) continue;
        if (match_op("％", TokenKind::Mod, "%")) continue;
        if (match_op("！", TokenKind::Not, "!")) continue;

        // Multi-char ASCII operators
        if (match_op("::", TokenKind::ColonColon, "::")) continue;
        if (match_op("==", TokenKind::EqualEqual, "==")) continue;
        if (match_op("<>", TokenKind::NotEqual, "<>")) continue;
        if (match_op("!=", TokenKind::NotEqual, "<>")) continue;
        if (match_op("<=", TokenKind::LessEqual, "<=")) continue;
        if (match_op(">=", TokenKind::GreaterEqual, ">=")) continue;
        if (match_op("?=", TokenKind::Like, "?=")) continue;
        if (match_op("||", TokenKind::Or, "||")) continue;

        // Single-char ASCII operators & delimiters
        bool matched_single = true;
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
            default:   matched_single = false; break;
        }
        if (matched_single) {
            ++i;
            emit(single_kind, single_text, start, 1, tok_line, tok_col);
            prev_significant = single_kind;
            continue;
        }

        // Identifiers & Chinese/logic keywords (真, 假, 且, 或, 非)
        if (is_ident_start_utf8(source, i)) {
            while (i < n && is_ident_continue_utf8(source, i)) {
                const size_t len = utf8_char_length(static_cast<unsigned char>(source[i]));
                i += (i + len <= n) ? len : (n - i);
            }
            const std::string_view word = source.substr(start, i - start);
            if (word == "真") {
                emit(TokenKind::BoolTrue, "真", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::BoolTrue;
            } else if (word == "假") {
                emit(TokenKind::BoolFalse, "假", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::BoolFalse;
            } else if (word == "且") {
                emit(TokenKind::And, "&&", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::And;
            } else if (word == "或") {
                emit(TokenKind::Or, "||", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Or;
            } else if (word == "非") {
                emit(TokenKind::Not, "!", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Not;
            } else if (opts.allow_english_logic_keywords && ascii_iequals(word, "and")) {
                emit(TokenKind::And, "&&", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::And;
            } else if (opts.allow_english_logic_keywords && ascii_iequals(word, "or")) {
                emit(TokenKind::Or, "||", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Or;
            } else if (opts.allow_english_logic_keywords && ascii_iequals(word, "not")) {
                emit(TokenKind::Not, "!", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Not;
            } else if (opts.allow_english_logic_keywords && ascii_iequals(word, "mod")) {
                emit(TokenKind::Mod, "%", start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Mod;
            } else {
                emit(TokenKind::Ident, std::string(word), start, i - start, tok_line, tok_col);
                prev_significant = TokenKind::Ident;
            }
            continue;
        }

        // Unrecognized character
        const size_t char_len = utf8_char_length(c);
        const size_t step = (i + char_len <= n) ? char_len : (n - i);
        const std::string bad(source.substr(i, step));
        i += step;
        push_error(start, step, tok_line, tok_col, "无法识别的字符: '" + bad + "'");
    }

    emit(TokenKind::EndOfFile, {}, n, 0, line, current_col(n));
    return result;
}

} // namespace easy_lang
