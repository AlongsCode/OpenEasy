#include "stmt_lexer_internal.hpp"

namespace easy_lang {

using namespace stmt_detail;

// ----------------------------------------------------------------------------
// Native UTF-8 Statement Lexer
// ----------------------------------------------------------------------------

StatementLexResult lex_statement_tokens(std::string_view line_utf8,
                                        const StatementLexOptions& opts) {
    StatementLexResult res;
    if (line_utf8.find('\0') != std::string_view::npos) {
        res.error_code = 14;
        res.error_message = "语句包含非法空字节";
        res.error_column = line_utf8.find('\0') + 1u;
        return res;
    }

    auto fail = [&](int code, std::string msg, size_t offset) -> StatementLexResult {
        res.ok = false;
        res.error_code = code;
        res.error_message = std::move(msg);
        res.error_column = offset + 1u;
        return res;
    };

    const size_t n = line_utf8.size();
    size_t i = 0u;
    bool had_space = false;

    auto emit = [&](StatementTokenKind kind, std::string text, size_t start, size_t len) {
        res.tokens.push_back(StatementToken{kind, std::move(text), start, len, had_space});
        had_space = false;
    };

    auto last_kind = [&]() noexcept -> StatementTokenKind {
        return res.tokens.empty() ? StatementTokenKind::End : res.tokens.back().kind;
    };

    auto peek_qualified_next = [&](size_t pos, size_t& out_next_ident) noexcept -> bool {
        size_t op_len = 0u;
        if (!peek_scope_op(line_utf8, pos, op_len)) return false;
        size_t next = pos + op_len;
        while (next < n) {
            const char ch = line_utf8[next];
            if (ch == ' ' || ch == '\t') {
                ++next;
            } else if (line_utf8.substr(next).starts_with("\xE3\x80\x80")) { // U+3000
                next += 3u;
            } else {
                break;
            }
        }
        if (next < n && is_ident_start_at(line_utf8, next, opts.legacy_compat)) {
            out_next_ident = next;
            return true;
        }
        return false;
    };

    while (i < n) {
        const std::string_view rest = line_utf8.substr(i);
        const auto c = static_cast<unsigned char>(line_utf8[i]);

        // Horizontal whitespace (including fullwidth U+3000 and legacy control chars < 32).
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' ||
            (opts.legacy_compat && c < 32u)) {
            had_space = true;
            ++i;
            continue;
        }
        if (rest.starts_with("\xE3\x80\x80")) { // 　
            had_space = true;
            i += 3u;
            continue;
        }

        // Line-end comments: ', ‘, ’, and optionally //
        if (c == '\'' ||
            rest.starts_with("\xE2\x80\x98") || // ‘
            rest.starts_with("\xE2\x80\x99") || // ’
            (opts.allow_slash_comments && rest.starts_with("//"))) {
            if (c == '\'') i += 1u;
            else if (opts.allow_slash_comments && rest.starts_with("//")) i += 2u;
            else i += 3u;
            std::string_view cmt = line_utf8.substr(i);
            if (opts.trim_comment_trailing) {
                cmt = trim_ascii_ws(cmt);
            } else {
                while (!cmt.empty() && cmt.front() == ' ') cmt.remove_prefix(1u);
                while (!cmt.empty() && cmt.back() == '\r') cmt.remove_suffix(1u);
            }
            res.comment = std::string(cmt);
            break;
        }

        const size_t start = i;

        // Verbatim ASCII string literal: "..."
        if (c == '"') {
            ++i;
            std::string val;
            bool closed = false;
            while (i < n) {
                if (line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "文本字面量缺少闭合双引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Fullwidth ASCII quote literal: ＂...＂ (U+FF02)
        if (rest.starts_with("\xEF\xBC\x82")) {
            i += 3u;
            std::string val;
            bool closed = false;
            while (i < n) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xEF\xBC\x82")) {
                    i += 3u;
                    closed = true;
                    break;
                }
                if (opts.legacy_compat && line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "文本字面量缺少闭合双引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Nested Chinese string literal: “...”
        if (rest.starts_with("\xE2\x80\x9C")) { // “
            i += 3u;
            int depth = 1;
            std::string val;
            while (i < n && depth > 0) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xE2\x80\x9C")) { // “
                    ++depth;
                    val += "\xE2\x80\x9C";
                    i += 3u;
                } else if (r.starts_with("\xE2\x80\x9D")) { // ”
                    --depth;
                    if (depth > 0) val += "\xE2\x80\x9D";
                    i += 3u;
                } else {
                    val.push_back(line_utf8[i++]);
                }
            }
            if (depth != 0) return fail(5, "中文文本字面量缺少闭合右引号”", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // Legacy compatibility: stray ” outside a string toggles quote in classic e.exe
        if (rest.starts_with("\xE2\x80\x9D")) { // ”
            if (!opts.legacy_compat) {
                return fail(5, "意外的中文右引号 ”", start);
            }
            i += 3u;
            std::string val;
            bool closed = false;
            while (i < n) {
                const std::string_view r = line_utf8.substr(i);
                if (r.starts_with("\xE2\x80\x9D") || r.starts_with("\xE2\x80\x9C")) {
                    i += 3u;
                    closed = true;
                    break;
                }
                if (line_utf8[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line_utf8[i++]);
            }
            if (!closed) return fail(5, "中文文本字面量缺少闭合引号", start);
            emit(StatementTokenKind::Text, std::move(val), start, i - start);
            continue;
        }

        // '[' / '［': prefix OLE DateTime literal vs JSON array vs postfix subscript
        if (c == '[' || rest.starts_with("\xEF\xBC\xBB")) {
            const size_t open_len = (c == '[') ? 1u : 3u;
            if (!prev_ends_operand(last_kind())) {
                size_t close = i + open_len;
                size_t close_len = 0u;
                bool nested_struct = false;
                while (close < n) {
                    const char cc = line_utf8[close];
                    if (cc == ']') {
                        close_len = 1u;
                        break;
                    }
                    if (cc == '[' || cc == '{' || cc == '"') {
                        nested_struct = true;
                        break;
                    }
                    const std::string_view cr = line_utf8.substr(close);
                    if (cr.starts_with("\xEF\xBC\xBD")) { // ］
                        close_len = 3u;
                        break;
                    }
                    if (cr.starts_with("\xEF\xBC\xBB") || cr.starts_with("\xEF\xBD\x9B") ||
                        cr.starts_with("\xE2\x80\x9C") || cr.starts_with("\xEF\xBC\x82")) {
                        nested_struct = true;
                        break;
                    }
                    ++close;
                }
                if (!nested_struct && close_len > 0u) {
                    const std::string_view inner =
                        trim_line_sv(line_utf8.substr(i + open_len, close - (i + open_len)));
                    double serial = 0.0;
                    if (parse_statement_ole_datetime(inner, serial)) {
                        i = close + close_len;
                        emit(StatementTokenKind::DateTime, std::string(inner), start, i - start);
                        continue;
                    }
                    if (!opts.allow_json_literals ||
                        looks_like_malformed_date(inner) ||
                        looks_like_malformed_numeric_date(inner)) {
                        return fail(26, "无效的日期时间常量: [" + std::string(inner) + "]", start);
                    }
                } else if (!opts.allow_json_literals) {
                    return fail(12, "日期时间常量缺少闭合右方括号 ']'", start);
                }
            }
            i += open_len;
            emit(StatementTokenKind::LBracket, "[", start, open_len);
            continue;
        }

        // '#' / '＃': #常量 / #枚举.成员 / #库::枚举.成员
        if (c == '#' || rest.starts_with("\xEF\xBC\x83")) {
            i += (c == '#') ? 1u : 3u;
            std::string cname;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_at(line_utf8, i, opts.legacy_compat)) break;
                    while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        decode_utf8(line_utf8, i, cp, clen);
                        cname.append(line_utf8.substr(i, clen));
                        i += clen;
                    }
                    need_segment = false;
                } else if (line_utf8[i] == '.') {
                    cname.push_back('.');
                    ++i;
                    need_segment = true;
                } else if (line_utf8.substr(i).starts_with("\xEF\xBC\x8E") || // ．
                           (opts.legacy_compat && line_utf8.substr(i).starts_with("\xE3\x80\x82"))) { // 。
                    cname.push_back('.');
                    i += 3u;
                    need_segment = true;
                } else if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    cname += "::";
                    i = next_ident;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (cname.empty() || need_segment) {
                return fail(14, "常量符号 '#' 后缺少有效名称", start);
            }
            emit(StatementTokenKind::ConstRef, std::move(cname), start, i - start);
            continue;
        }

        // '&&' / '＆＆' vs '&子程序' / '＆子程序'
        if (c == '&' || rest.starts_with("\xEF\xBC\x86")) {
            const size_t first_len = (c == '&') ? 1u : 3u;
            const std::string_view after_first = line_utf8.substr(i + first_len);
            if (after_first.starts_with("&")) {
                i += first_len + 1u;
                emit(StatementTokenKind::And, "&&", start, i - start);
                continue;
            }
            if (after_first.starts_with("\xEF\xBC\x86")) {
                i += first_len + 3u;
                emit(StatementTokenKind::And, "&&", start, i - start);
                continue;
            }
            i += first_len;
            std::string sub_name;
            bool need_segment = true;
            while (i < n) {
                if (need_segment) {
                    if (!is_ident_start_at(line_utf8, i, opts.legacy_compat)) break;
                    while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        decode_utf8(line_utf8, i, cp, clen);
                        sub_name.append(line_utf8.substr(i, clen));
                        i += clen;
                    }
                    need_segment = false;
                } else if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    sub_name += "::";
                    i = next_ident;
                    need_segment = true;
                } else {
                    break;
                }
            }
            if (sub_name.empty() || need_segment) {
                return fail(14, "子程序地址符 '&' 后缺少子程序名", start);
            }
            emit(StatementTokenKind::SubAddr, std::move(sub_name), start, i - start);
            continue;
        }

        // '??' / '？？' -> EmptyArgument (0x16)
        if (rest.starts_with("??")) {
            i += 2u;
            emit(StatementTokenKind::EmptyArg, "??", start, 2u);
            continue;
        }
        if (rest.starts_with("\xEF\xBC\x9F\xEF\xBC\x9F")) { // ？？
            i += 6u;
            emit(StatementTokenKind::EmptyArg, "??", start, 6u);
            continue;
        }
        if (rest.starts_with("?\xEF\xBC\x9F") || rest.starts_with("\xEF\xBC\x9F?")) {
            i += 4u;
            emit(StatementTokenKind::EmptyArg, "??", start, 4u);
            continue;
        }

        // Numeric literals: decimal, float, scientific (e/E and legacy d/D), 0x hex, 0b binary,
        // underscore separators, fullwidth digits ０-９, and leading-dot float `.5` in operand pos.
        auto peek_dec_digit = [&](size_t pos, char& out_ascii, size_t& out_len) noexcept -> bool {
            if (pos >= n) return false;
            const auto ch = static_cast<unsigned char>(line_utf8[pos]);
            if (is_ascii_digit(ch)) {
                out_ascii = static_cast<char>(ch);
                out_len = 1u;
                return true;
            }
            if (ch >= 0x80u) {
                uint32_t cp = 0u;
                size_t clen = 0u;
                if (decode_utf8(line_utf8, pos, cp, clen) && is_fullwidth_digit_cp(cp)) {
                    out_ascii = static_cast<char>('0' + (cp - 0xFF10u));
                    out_len = clen;
                    return true;
                }
            }
            return false;
        };

        auto peek_dot = [&](size_t pos, size_t& out_len) noexcept -> bool {
            if (pos >= n) return false;
            if (line_utf8[pos] == '.') {
                out_len = 1u;
                return true;
            }
            if (opts.legacy_compat && line_utf8.substr(pos).starts_with("\xEF\xBC\x8E")) { // ．
                out_len = 3u;
                return true;
            }
            return false;
        };

        char first_digit = 0;
        size_t first_digit_len = 0u;
        size_t leading_dot_len = 0u;
        const bool starts_with_digit = peek_dec_digit(i, first_digit, first_digit_len);
        bool starts_with_leading_dot = false;
        if (!starts_with_digit && opts.legacy_compat && !prev_ends_operand(last_kind()) &&
            peek_dot(i, leading_dot_len)) {
            char after_dot_digit = 0;
            size_t after_dot_len = 0u;
            starts_with_leading_dot = peek_dec_digit(i + leading_dot_len, after_dot_digit, after_dot_len);
        }

        if (starts_with_digit || starts_with_leading_dot) {
            std::string literal;
            auto scan_ascii_digits = [&](bool (*pred)(unsigned char), bool require_one,
                                         const char* empty_err) -> bool {
                size_t digits = 0u;
                while (i < n) {
                    const auto ch = static_cast<unsigned char>(line_utf8[i]);
                    if (pred(ch)) {
                        literal.push_back(static_cast<char>(ch));
                        ++digits;
                        ++i;
                    } else if (ch == '_') {
                        if (digits == 0u || i + 1u >= n ||
                            !pred(static_cast<unsigned char>(line_utf8[i + 1u]))) {
                            res = fail(14, "数字分隔符 _ 必须位于两个数字之间", i);
                            return false;
                        }
                        ++i;
                    } else {
                        break;
                    }
                }
                if (require_one && digits == 0u) {
                    res = fail(14, empty_err, start);
                    return false;
                }
                return true;
            };

            auto scan_dec_digits = [&](bool require_one) -> bool {
                size_t digits = 0u;
                while (i < n) {
                    char dch = 0;
                    size_t dlen = 0u;
                    if (peek_dec_digit(i, dch, dlen)) {
                        literal.push_back(dch);
                        ++digits;
                        i += dlen;
                    } else if (line_utf8[i] == '_') {
                        char next_dch = 0;
                        size_t next_dlen = 0u;
                        if (digits == 0u || !peek_dec_digit(i + 1u, next_dch, next_dlen)) {
                            res = fail(14, "数字分隔符 _ 必须位于两个数字之间", i);
                            return false;
                        }
                        ++i;
                    } else {
                        break;
                    }
                }
                if (require_one && digits == 0u) {
                    res = fail(14, "无效的数值字面量", start);
                    return false;
                }
                return true;
            };

            if (starts_with_digit && first_digit == '0' && first_digit_len == 1u &&
                i + 1u < n && (line_utf8[i + 1u] == 'x' || line_utf8[i + 1u] == 'X')) {
                literal = "0x";
                i += 2u;
                if (!scan_ascii_digits(is_ascii_hex, true, "十六进制字面量缺少有效数字")) return res;
            } else if (starts_with_digit && first_digit == '0' && first_digit_len == 1u &&
                       i + 1u < n && (line_utf8[i + 1u] == 'b' || line_utf8[i + 1u] == 'B')) {
                literal = "0b";
                i += 2u;
                if (!scan_ascii_digits(is_ascii_bin, true, "二进制字面量缺少有效数字")) return res;
                if (i < n && is_ascii_digit(static_cast<unsigned char>(line_utf8[i]))) {
                    return fail(14, "二进制字面量包含非 0/1 数字", i);
                }
            } else {
                // Helper for optional scientific exponent: e/E (and d/D in legacy_compat), including fullwidth
                auto peek_exp = [&](size_t pos, size_t& out_len) noexcept -> bool {
                    if (pos >= n) return false;
                    const char ch = line_utf8[pos];
                    if (ch == 'e' || ch == 'E' || (opts.legacy_compat && (ch == 'd' || ch == 'D'))) {
                        out_len = 1u;
                        return true;
                    }
                    if (opts.legacy_compat && static_cast<unsigned char>(ch) >= 0x80u) {
                        uint32_t cp = 0u;
                        size_t clen = 0u;
                        if (decode_utf8(line_utf8, pos, cp, clen) &&
                            (cp == 0xFF25u || cp == 0xFF45u || cp == 0xFF24u || cp == 0xFF44u)) {
                            out_len = clen;
                            return true;
                        }
                    }
                    return false;
                };

                if (starts_with_leading_dot) {
                    literal = "0.";
                    i += leading_dot_len;
                    if (!scan_dec_digits(true)) return res;
                } else {
                    if (!scan_dec_digits(true)) return res;
                    size_t dot_len = 0u;
                    if (peek_dot(i, dot_len)) {
                        char frac_d = 0;
                        size_t frac_len = 0u;
                        size_t exp_after_dot = 0u;
                        if (peek_dec_digit(i + dot_len, frac_d, frac_len)) {
                            literal.push_back('.');
                            i += dot_len;
                            if (!scan_dec_digits(true)) return res;
                        } else if (opts.legacy_compat &&
                                   (peek_exp(i + dot_len, exp_after_dot) ||
                                    !is_ident_start_at(line_utf8, i + dot_len, opts.legacy_compat))) {
                            literal.push_back('.');
                            i += dot_len;
                        }
                    }
                }
                size_t exp_len = 0u;
                if (peek_exp(i, exp_len)) {
                    size_t j = i + exp_len;
                    char sign_ch = 0;
                    if (j < n) {
                        if (line_utf8[j] == '+' || line_utf8[j] == '-') {
                            sign_ch = line_utf8[j];
                            ++j;
                        } else if (opts.legacy_compat && line_utf8.substr(j).starts_with("\xEF\xBC\x8B")) {
                            sign_ch = '+';
                            j += 3u;
                        } else if (opts.legacy_compat && line_utf8.substr(j).starts_with("\xEF\xBC\x8D")) {
                            sign_ch = '-';
                            j += 3u;
                        }
                    }
                    char exp_d = 0;
                    size_t exp_dlen = 0u;
                    if (peek_dec_digit(j, exp_d, exp_dlen)) {
                        literal.push_back('e');
                        if (sign_ch != 0) literal.push_back(sign_ch);
                        i = j;
                        if (!scan_dec_digits(true)) return res;
                    } else if (j < n && line_utf8[j] == '_') {
                        return fail(14, "数字分隔符 _ 必须位于两个数字之间", j);
                    }
                }
            }
            emit(StatementTokenKind::Number, std::move(literal), start, i - start);
            continue;
        }

        // Operators and delimiters (multi-byte / multi-char before single-char)
        auto match_op = [&](std::string_view lit, StatementTokenKind kind, const char* norm) -> bool {
            if (!rest.starts_with(lit)) return false;
            i += lit.size();
            // Legacy compat: fold binary `+ -` -> `-` and binary `- -` -> `+`
            if (opts.legacy_compat && kind == StatementTokenKind::Minus &&
                res.tokens.size() >= 2u &&
                (res.tokens.back().kind == StatementTokenKind::Plus ||
                 res.tokens.back().kind == StatementTokenKind::Minus) &&
                prev_ends_operand(res.tokens[res.tokens.size() - 2u].kind)) {
                auto& prev = res.tokens.back();
                if (prev.kind == StatementTokenKind::Plus) {
                    prev.kind = StatementTokenKind::Minus;
                    prev.text = "-";
                } else {
                    prev.kind = StatementTokenKind::Plus;
                    prev.text = "+";
                }
                had_space = false;
                return true;
            }
            emit(kind, norm, start, lit.size());
            return true;
        };

        // Multi-char fullwidth / mixed combinations first
        if (match_op("\xEF\xBC\x8B\xEF\xBC\x9D", StatementTokenKind::PlusAssign, "+=")) continue;   // ＋＝
        if (match_op("+\xEF\xBC\x9D", StatementTokenKind::PlusAssign, "+=")) continue;              // +＝
        if (match_op("\xEF\xBC\x8B=", StatementTokenKind::PlusAssign, "+=")) continue;              // ＋=
        if (match_op("\xEF\xBC\x8D\xEF\xBC\x9D", StatementTokenKind::MinusAssign, "-=")) continue;  // －＝
        if (match_op("-\xEF\xBC\x9D", StatementTokenKind::MinusAssign, "-=")) continue;             // -＝
        if (match_op("\xEF\xBC\x8D=", StatementTokenKind::MinusAssign, "-=")) continue;             // －=
        if (match_op("\xC3\x97\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;        // ×＝
        if (match_op("\xC3\x97=", StatementTokenKind::MulAssign, "*=")) continue;                   // ×=
        if (match_op("\xEF\xBC\x8A\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;    // ＊＝
        if (match_op("*\xEF\xBC\x9D", StatementTokenKind::MulAssign, "*=")) continue;               // *＝
        if (match_op("\xEF\xBC\x8A=", StatementTokenKind::MulAssign, "*=")) continue;               // ＊=
        if (match_op("\xC3\xB7\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;        // ÷＝
        if (match_op("\xC3\xB7=", StatementTokenKind::DivAssign, "/=")) continue;                   // ÷=
        if (match_op("\xEF\xBC\x8F\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;    // ／＝
        if (match_op("/\xEF\xBC\x9D", StatementTokenKind::DivAssign, "/=")) continue;               // /＝
        if (match_op("\xEF\xBC\x8F=", StatementTokenKind::DivAssign, "/=")) continue;               // ／=
        if (match_op("\xEF\xBC\xBC\xEF\xBC\x9D", StatementTokenKind::IDivAssign, "\\=")) continue;  // ＼＝
        if (match_op("\\\xEF\xBC\x9D", StatementTokenKind::IDivAssign, "\\=")) continue;            // \＝
        if (match_op("\xEF\xBC\xBC=", StatementTokenKind::IDivAssign, "\\=")) continue;             // ＼=
        if (match_op("\xEF\xBC\x85\xEF\xBC\x9D", StatementTokenKind::ModAssign, "%=")) continue;    // ％＝
        if (match_op("%\xEF\xBC\x9D", StatementTokenKind::ModAssign, "%=")) continue;               // %＝
        if (match_op("\xEF\xBC\x85=", StatementTokenKind::ModAssign, "%=")) continue;               // ％=
        if (match_op("\xEF\xBC\x8B\xEF\xBC\x8B", StatementTokenKind::PlusPlus, "++")) continue;     // ＋＋
        if (match_op("+\xEF\xBC\x8B", StatementTokenKind::PlusPlus, "++")) continue;                // +＋
        if (match_op("\xEF\xBC\x8B+", StatementTokenKind::PlusPlus, "++")) continue;                // ＋+
        if (match_op("\xEF\xBC\x8D\xEF\xBC\x8D", StatementTokenKind::MinusMinus, "--")) continue;   // －－
        if (match_op("-\xEF\xBC\x8D", StatementTokenKind::MinusMinus, "--")) continue;              // -－
        if (match_op("\xEF\xBC\x8D-", StatementTokenKind::MinusMinus, "--")) continue;              // －-
        if (match_op("\xEF\xBC\x9D\xEF\xBC\x9D", StatementTokenKind::EqualEqual, "==")) continue; // ＝＝
        if (match_op("=\xEF\xBC\x9D", StatementTokenKind::EqualEqual, "==")) continue;             // =＝
        if (match_op("\xEF\xBC\x9D=", StatementTokenKind::EqualEqual, "==")) continue;             // ＝=
        if (match_op("\xEF\xBC\x9F\xEF\xBC\x9D", StatementTokenKind::Like, "?=")) continue;        // ？＝
        if (match_op("\xEF\xBC\x9F=", StatementTokenKind::Like, "?=")) continue;                   // ？=
        if (match_op("?\xEF\xBC\x9D", StatementTokenKind::Like, "?=")) continue;                   // ?＝
        if (match_op("\xEF\xBC\x81\xEF\xBC\x9D", StatementTokenKind::Neq, "<>")) continue;         // ！＝
        if (match_op("\xEF\xBC\x81=", StatementTokenKind::Neq, "<>")) continue;                    // ！=
        if (match_op("!\xEF\xBC\x9D", StatementTokenKind::Neq, "<>")) continue;                    // !＝
        if (match_op("\xEF\xBC\x9C\xEF\xBC\x9D", StatementTokenKind::Le, "<=")) continue;          // ＜＝
        if (match_op("\xEF\xBC\x9C=", StatementTokenKind::Le, "<=")) continue;                     // ＜=
        if (match_op("<\xEF\xBC\x9D", StatementTokenKind::Le, "<=")) continue;                     // <＝
        if (match_op("\xEF\xBC\x9E\xEF\xBC\x9D", StatementTokenKind::Ge, ">=")) continue;          // ＞＝
        if (match_op("\xEF\xBC\x9E=", StatementTokenKind::Ge, ">=")) continue;                     // ＞=
        if (match_op(">\xEF\xBC\x9D", StatementTokenKind::Ge, ">=")) continue;                     // >＝
        if (match_op("\xEF\xBC\x9C\xEF\xBC\x9E", StatementTokenKind::Neq, "<>")) continue;         // ＜＞
        if (match_op("\xEF\xBC\x9C>", StatementTokenKind::Neq, "<>")) continue;                    // ＜>
        if (match_op("<\xEF\xBC\x9E", StatementTokenKind::Neq, "<>")) continue;                    // <＞
        if (match_op("\xEF\xBD\x9C\xEF\xBD\x9C", StatementTokenKind::Or, "||")) continue;          // ｜｜
        if (match_op("|\xEF\xBD\x9C", StatementTokenKind::Or, "||")) continue;                     // |｜
        if (match_op("\xEF\xBD\x9C|", StatementTokenKind::Or, "||")) continue;                     // ｜|

        // Single fullwidth operators & punctuation
        if (match_op("\xEF\xBC\x88", StatementTokenKind::LParen, "(")) continue;     // （
        if (match_op("\xEF\xBC\x89", StatementTokenKind::RParen, ")")) continue;     // ）
        if (match_op("\xEF\xBC\xBD", StatementTokenKind::RBracket, "]")) continue;   // ］
        if (match_op("\xEF\xBD\x9B", StatementTokenKind::LBrace, "{")) continue;     // ｛
        if (match_op("\xEF\xBD\x9D", StatementTokenKind::RBrace, "}")) continue;     // ｝
        if (match_op("\xEF\xBC\x8C", StatementTokenKind::Comma, ",")) continue;      // ，
        if (match_op("\xEF\xBC\x9A", StatementTokenKind::Colon, ":")) continue;      // ：
        if (match_op("\xEF\xBC\x8E", StatementTokenKind::Dot, ".")) continue;        // ．
        if (opts.legacy_compat && match_op("\xE3\x80\x82", StatementTokenKind::Dot, ".")) continue; // 。
        if (match_op("\xEF\xBC\x9D", StatementTokenKind::AssignOrEq, "=")) continue; // ＝
        if (match_op("\xE2\x89\xA0", StatementTokenKind::Neq, "<>")) continue;       // ≠
        if (match_op("\xE2\x89\xA4", StatementTokenKind::Le, "<=")) continue;        // ≤
        if (match_op("\xE2\x89\xA5", StatementTokenKind::Ge, ">=")) continue;        // ≥
        if (match_op("\xE2\x89\x88", StatementTokenKind::Like, "?=")) continue;      // ≈
        if (match_op("\xEF\xBC\x9C", StatementTokenKind::Lt, "<")) continue;         // ＜
        if (match_op("\xEF\xBC\x9E", StatementTokenKind::Gt, ">")) continue;         // ＞
        if (match_op("\xEF\xBC\x8B", StatementTokenKind::Plus, "+")) continue;       // ＋
        if (match_op("\xEF\xBC\x8D", StatementTokenKind::Minus, "-")) continue;      // －
        if (match_op("\xC3\x97", StatementTokenKind::Mul, "*") ||                    // × (2B)
            match_op("\xEF\xBC\x8A", StatementTokenKind::Mul, "*")) continue;        // ＊ (3B)
        if (opts.legacy_compat &&
            (match_op("\xE2\x98\x86", StatementTokenKind::Mul, "*") ||               // ☆
             match_op("\xE2\x98\x85", StatementTokenKind::Mul, "*"))) continue;      // ★
        if (match_op("\xC3\xB7", StatementTokenKind::Div, "/") ||                    // ÷ (2B)
            match_op("\xEF\xBC\x8F", StatementTokenKind::Div, "/")) continue;        // ／ (3B)
        if (match_op("\xEF\xBC\xBC", StatementTokenKind::IDiv, "\\")) continue;      // ＼
        if (match_op("\xEF\xBC\x85", StatementTokenKind::Mod, "%")) continue;        // ％
        if (opts.allow_prefix_not && match_op("\xEF\xBC\x81", StatementTokenKind::Not, "!")) continue; // ！

        // Multi-char ASCII operators
        if (match_op("+=", StatementTokenKind::PlusAssign, "+=")) continue;
        if (match_op("-=", StatementTokenKind::MinusAssign, "-=")) continue;
        if (match_op("*=", StatementTokenKind::MulAssign, "*=")) continue;
        if (match_op("/=", StatementTokenKind::DivAssign, "/=")) continue;
        if (match_op("\\=", StatementTokenKind::IDivAssign, "\\=")) continue;
        if (match_op("%=", StatementTokenKind::ModAssign, "%=")) continue;
        if (match_op("++", StatementTokenKind::PlusPlus, "++")) continue;
        if (match_op("--", StatementTokenKind::MinusMinus, "--")) continue;
        if (match_op("==", StatementTokenKind::EqualEqual, "==")) continue;
        if (match_op("<>", StatementTokenKind::Neq, "<>")) continue;
        if (match_op("!=", StatementTokenKind::Neq, "<>")) continue;
        if (match_op("<=", StatementTokenKind::Le, "<=")) continue;
        if (match_op(">=", StatementTokenKind::Ge, ">=")) continue;
        if (match_op("?=", StatementTokenKind::Like, "?=")) continue;
        if (match_op("||", StatementTokenKind::Or, "||")) continue;

        // Single-char ASCII operators & punctuation
        bool matched_single = true;
        StatementTokenKind single_kind = StatementTokenKind::End;
        const char* single_text = "";
        switch (c) {
            case '(':  single_kind = StatementTokenKind::LParen;     single_text = "(";  break;
            case ')':  single_kind = StatementTokenKind::RParen;     single_text = ")";  break;
            case ']':  single_kind = StatementTokenKind::RBracket;   single_text = "]";  break;
            case '{':  single_kind = StatementTokenKind::LBrace;     single_text = "{";  break;
            case '}':  single_kind = StatementTokenKind::RBrace;     single_text = "}";  break;
            case ',':  single_kind = StatementTokenKind::Comma;      single_text = ",";  break;
            case ':':  single_kind = StatementTokenKind::Colon;      single_text = ":";  break;
            case '.':  single_kind = StatementTokenKind::Dot;        single_text = ".";  break;
            case '=':  single_kind = StatementTokenKind::AssignOrEq; single_text = "=";  break;
            case '<':  single_kind = StatementTokenKind::Lt;         single_text = "<";  break;
            case '>':  single_kind = StatementTokenKind::Gt;         single_text = ">";  break;
            case '+':  single_kind = StatementTokenKind::Plus;       single_text = "+";  break;
            case '-':  single_kind = StatementTokenKind::Minus;      single_text = "-";  break;
            case '*':  single_kind = StatementTokenKind::Mul;        single_text = "*";  break;
            case '/':  single_kind = StatementTokenKind::Div;        single_text = "/";  break;
            case '\\': single_kind = StatementTokenKind::IDiv;       single_text = "\\"; break;
            case '%':  single_kind = StatementTokenKind::Mod;        single_text = "%";  break;
            case '!':
                if (opts.allow_prefix_not) {
                    single_kind = StatementTokenKind::Not;
                    single_text = "!";
                } else {
                    matched_single = false;
                }
                break;
            default:
                matched_single = false;
                break;
        }
        if (matched_single) {
            if (match_op(std::string_view(&line_utf8[i], 1u), single_kind, single_text)) continue;
        }

        // Identifiers, qualified names (`a::b`, `a::b::c`), and keywords
        if (is_ident_start_at(line_utf8, i, opts.legacy_compat)) {
            const bool leading_ws = had_space;
            const StatementTokenKind prev_tk = last_kind();
            std::string word;
            bool has_qual = false;
            for (;;) {
                while (i < n && is_ident_continue_at(line_utf8, i, opts.legacy_compat)) {
                    uint32_t cp = 0u;
                    size_t clen = 0u;
                    decode_utf8(line_utf8, i, cp, clen);
                    word.append(line_utf8.substr(i, clen));
                    i += clen;
                }
                if (size_t next_ident = 0u; peek_qualified_next(i, next_ident)) {
                    word += "::";
                    i = next_ident;
                    has_qual = true;
                    continue;
                }
                break;
            }

            // Legacy e.exe single-char member/property selector suffix: @, #, ! (not != / !＝)
            if (opts.legacy_compat && i < n) {
                const char suf = line_utf8[i];
                if (suf == '@' || suf == '#') {
                    word.push_back(suf);
                    ++i;
                } else if (suf == '!' &&
                           !(i + 1u < n && (line_utf8[i + 1u] == '=' ||
                                            line_utf8.substr(i + 1u).starts_with("\xEF\xBC\x9D")))) {
                    word.push_back(suf);
                    ++i;
                }
            }

            const bool trailing_ws = (i < n && is_space_at(line_utf8, i, opts.legacy_compat));
            if (prev_tk != StatementTokenKind::Dot && !has_qual) {
                if (word == "\xE7\x9C\x9F" || (opts.legacy_compat && ascii_iequals(word, "true"))) {
                    emit(StatementTokenKind::BoolTrue, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE5\x81\x87" || (opts.legacy_compat && ascii_iequals(word, "false"))) {
                    emit(StatementTokenKind::BoolFalse, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE4\xB8\x94") { // 且
                    emit(StatementTokenKind::And, std::move(word), start, i - start);
                    continue;
                }
                if (word == "\xE6\x88\x96") { // 或
                    emit(StatementTokenKind::Or, std::move(word), start, i - start);
                    continue;
                }
                if (opts.allow_prefix_not && word == "\xE9\x9D\x9E") { // 非
                    emit(StatementTokenKind::Not, std::move(word), start, i - start);
                    continue;
                }
                if (opts.legacy_compat && prev_ends_operand(prev_tk) && leading_ws && trailing_ws) {
                    if (ascii_iequals(word, "and") || ascii_iequals(word, "qie") || ascii_iequals(word, "que")) {
                        emit(StatementTokenKind::And, std::move(word), start, i - start);
                        continue;
                    }
                    if (ascii_iequals(word, "or") || ascii_iequals(word, "huo")) {
                        emit(StatementTokenKind::Or, std::move(word), start, i - start);
                        continue;
                    }
                    if (ascii_iequals(word, "mod")) {
                        emit(StatementTokenKind::Mod, std::move(word), start, i - start);
                        continue;
                    }
                }
            }

            emit(StatementTokenKind::Ident, std::move(word), start, i - start);
            continue;
        }

        uint32_t bad_cp = 0u;
        size_t bad_len = 0u;
        decode_utf8(line_utf8, i, bad_cp, bad_len);
        const std::string bad(line_utf8.substr(i, bad_len > 0u ? bad_len : 1u));
        return fail(14, "无法识别的字符: '" + bad + "'", start);
    }

    res.tokens.push_back(StatementToken{StatementTokenKind::End, {}, n, 0u, had_space});
    res.ok = true;
    return res;
}

} // namespace easy_lang
