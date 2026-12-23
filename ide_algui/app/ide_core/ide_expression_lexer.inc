// Expression tokens and UTF-8 lexer. Included within the compiler’s private namespace.
enum class LexKind {
    End,
    Ident,
    Number,
    Text,
    DateTime,
    ConstRef,   // #名称 或 #类型.成员
    SubAddr,    // &子程序名
    BoolTrue,
    BoolFalse,
    LParen,
    RParen,
    LBracket,
    RBracket,
    LBrace,
    RBrace,
    Comma,
    Colon,      // : / ：
    Dot,
    AssignOrEq, // ＝ / = / ==
    Neq,        // ≠ / <> / !=
    Lt,         // ＜ / <
    Gt,         // ＞ / >
    Le,         // ≤ / <=
    Ge,         // ≥ / >=
    Like,       // ≈ / ?= (文本前缀)
    Plus,       // ＋ / +
    Minus,      // － / -
    Mul,        // × / *
    Div,        // ÷ / /
    IDiv,       // backslash
    Mod,        // %
    And,        // 且 / &&
    Or,         // 或 / ||
};

struct LexToken {
    LexKind     kind = LexKind::End;
    std::string text;
};

bool is_ident_start(std::string_view s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 0x80u) {
        // 排除常见中文全角标点与运算符
        const std::string_view tail = s.substr(i);
        if (tail.starts_with("（") || tail.starts_with("）") || tail.starts_with("，") ||
            tail.starts_with("＝") || tail.starts_with("≠") || tail.starts_with("＜") ||
            tail.starts_with("＞") || tail.starts_with("≤") || tail.starts_with("≥") || tail.starts_with("≈") ||
            tail.starts_with("＋") || tail.starts_with("－") || tail.starts_with("×") ||
            tail.starts_with("÷") || tail.starts_with("［") || tail.starts_with("］") ||
            tail.starts_with("｛") || tail.starts_with("｝") || tail.starts_with("“") ||
            tail.starts_with("”") || tail.starts_with("‘") || tail.starts_with("’") ||
            tail.starts_with("　") || tail.starts_with("。")) {
            return false;
        }
        return true;
    }
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ident_continue(std::string_view s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= '0' && c <= '9') return true;
    return is_ident_start(s, i);
}

size_t utf8_char_len(unsigned char c) noexcept {
    if ((c & 0x80u) == 0u) return 1;
    if ((c & 0xE0u) == 0xC0u) return 2;
    if ((c & 0xF0u) == 0xE0u) return 3;
    if ((c & 0xF8u) == 0xF0u) return 4;
    return 1;
}

bool lex_statement(std::string_view line,
                   std::vector<LexToken>& out_tokens,
                   std::string& out_comment,
                   std::string& out_error) {
    out_tokens.clear();
    out_comment.clear();
    out_error.clear();

    size_t i = 0;
    const size_t n = line.size();
    while (i < n) {
        const std::string_view rest = line.substr(i);
        const unsigned char c = static_cast<unsigned char>(line[i]);

        // 空白（含全角空格）
        if (c == ' ' || c == '\t' || c == '\r') { ++i; continue; }
        if (rest.starts_with("　")) { i += 3; continue; }

        // 注释（行尾备注）
        if (c == '\'' || rest.starts_with("//") || rest.starts_with("‘") || rest.starts_with("’")) {
            if (c == '\'') i += 1;
            else if (rest.starts_with("//")) i += 2;
            else i += 3;
            out_comment = trim_str(line.substr(i));
            break;
        }

        // 字符串："..." 或 “...”
        if (c == '"') {
            ++i;
            std::string val;
            bool closed = false;
            while (i < n) {
                if (line[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                }
                val.push_back(line[i++]);
            }
            if (!closed) { out_error = "文本字面量缺少闭合双引号"; return false; }
            out_tokens.push_back({LexKind::Text, std::move(val)});
            continue;
        }
        if (rest.starts_with("“")) {
            i += 3;
            int depth = 1;
            std::string val;
            while (i < n && depth > 0) {
                const std::string_view r = line.substr(i);
                if (r.starts_with("“")) { ++depth; val += "“"; i += 3; }
                else if (r.starts_with("”")) {
                    --depth;
                    if (depth > 0) val += "”";
                    i += 3;
                } else {
                    val.push_back(line[i++]);
                }
            }
            if (depth != 0) { out_error = "中文文本字面量缺少闭合右引号”"; return false; }
            out_tokens.push_back({LexKind::Text, std::move(val)});
            continue;
        }

        // 日期时间字面量 [2026年12月6日...]（仅当紧跟数字且非紧贴右括号/标识符后的数组下标）
        if (c == '[') {
            const bool could_be_index = !out_tokens.empty() &&
                (out_tokens.back().kind == LexKind::Ident ||
                 out_tokens.back().kind == LexKind::RParen ||
                 out_tokens.back().kind == LexKind::RBracket);
            if (!could_be_index) {
                const size_t close = line.find(']', i + 1);
                if (close != std::string_view::npos) {
                    const std::string_view inner = trim_sv(line.substr(i + 1, close - i - 1));
                    double dummy = 0.0;
                    if (parse_ole_datetime(inner, dummy)) {
                        out_tokens.push_back({LexKind::DateTime, std::string(inner)});
                        i = close + 1;
                        continue;
                    }
                }
            }
            out_tokens.push_back({LexKind::LBracket, "["});
            ++i;
            continue;
        }

        // #常量 或 #枚举类型.成员
        if (c == '#') {
            ++i;
            const size_t start = i;
            while (i < n && (is_ident_continue(line, i) || line[i] == '.')) {
                i += utf8_char_len(static_cast<unsigned char>(line[i]));
            }
            if (i == start) { out_error = "常量符号 '#' 后缺少名称"; return false; }
            out_tokens.push_back({LexKind::ConstRef, std::string(line.substr(start, i - start))});
            continue;
        }

        // &子程序地址 或 &&
        if (c == '&') {
            if (i + 1 < n && line[i + 1] == '&') {
                out_tokens.push_back({LexKind::And, "&&"});
                i += 2;
                continue;
            }
            ++i;
            const size_t start = i;
            while (i < n && is_ident_continue(line, i)) {
                i += utf8_char_len(static_cast<unsigned char>(line[i]));
            }
            if (i == start) { out_error = "子程序地址符 '&' 后缺少子程序名"; return false; }
            out_tokens.push_back({LexKind::SubAddr, std::string(line.substr(start, i - start))});
            continue;
        }

        // 数字
        if (c >= '0' && c <= '9') {
            const size_t start = i;
            // Only accept separators between digits in the same part of a literal.
            auto scan_digits = [&](bool hex) {
                const size_t begin = i;
                auto digit = [hex](unsigned char ch) {
                    return hex ? std::isxdigit(ch) : std::isdigit(ch);
                };
                while (i < n) {
                    if (digit(line[i])) {
                        ++i;
                    } else if (line[i] == '_') {
                        if (i == begin || i + 1 == n || !digit(line[i + 1])) {
                            out_error = "数字分隔符 _ 必须位于两个数字之间";
                            return false;
                        }
                        ++i;
                    } else break;
                }
                return true;
            };
            if (c == '0' && i + 1 < n && (line[i + 1] == 'x' || line[i + 1] == 'X')) {
                i += 2;
                if (!scan_digits(true)) return false;
            } else {
                if (!scan_digits(false)) return false;
                if (i < n && line[i] == '.' && i + 1 < n && std::isdigit(static_cast<unsigned char>(line[i + 1]))) {
                    ++i;
                    if (!scan_digits(false)) return false;
                }
                if (i < n && (line[i] == 'e' || line[i] == 'E')) {
                    size_t j = i + 1;
                    if (j < n && (line[j] == '+' || line[j] == '-')) ++j;
                    if (j < n && std::isdigit(static_cast<unsigned char>(line[j]))) {
                        i = j;
                        if (!scan_digits(false)) return false;
                    }
                }
            }
            std::string literal(line.substr(start, i - start));
            std::erase(literal, '_');
            out_tokens.push_back({LexKind::Number, std::move(literal)});
            continue;
        }

        // 全角运算符与分隔符（注意 × / ÷ 在 UTF-8 中为 2 字节，统一按实际字面量长度推进）
        auto match_fw = [&](std::string_view lit, LexKind kind, const char* norm) -> bool {
            if (!rest.starts_with(lit)) return false;
            out_tokens.push_back({kind, norm});
            i += lit.size();
            return true;
        };
        if (match_fw("（", LexKind::LParen, "(")) continue;
        if (match_fw("）", LexKind::RParen, ")")) continue;
        if (match_fw("［", LexKind::LBracket, "[")) continue;
        if (match_fw("］", LexKind::RBracket, "]")) continue;
        if (match_fw("｛", LexKind::LBrace, "{")) continue;
        if (match_fw("｝", LexKind::RBrace, "}")) continue;
        if (match_fw("，", LexKind::Comma, ",")) continue;
        if (match_fw("：", LexKind::Colon, ":")) continue;
        if (match_fw("＝", LexKind::AssignOrEq, "=")) continue;
        if (match_fw("≠", LexKind::Neq, "<>")) continue;
        if (match_fw("≤", LexKind::Le, "<=")) continue;
        if (match_fw("≥", LexKind::Ge, ">=")) continue;
        if (match_fw("≈", LexKind::Like, "?=")) continue;
        if (match_fw("＜", LexKind::Lt, "<")) continue;
        if (match_fw("＞", LexKind::Gt, ">")) continue;
        if (match_fw("＋", LexKind::Plus, "+")) continue;
        if (match_fw("－", LexKind::Minus, "-")) continue;
        if (match_fw("×", LexKind::Mul, "*") || match_fw("＊", LexKind::Mul, "*")) continue;
        if (match_fw("÷", LexKind::Div, "/") || match_fw("／", LexKind::Div, "/")) continue;
        if (match_fw("＼", LexKind::IDiv, "\\")) continue;
        if (match_fw("％", LexKind::Mod, "%")) continue;

        // ASCII 运算符与分隔符
        if (rest.starts_with("==")) { out_tokens.push_back({LexKind::AssignOrEq, "=="}); i += 2; continue; }
        if (rest.starts_with("<>") || rest.starts_with("!=")) {
            out_tokens.push_back({LexKind::Neq, "<>"}); i += 2; continue;
        }
        if (rest.starts_with("<=")) { out_tokens.push_back({LexKind::Le, "<="}); i += 2; continue; }
        if (rest.starts_with(">=")) { out_tokens.push_back({LexKind::Ge, ">="}); i += 2; continue; }
        if (rest.starts_with("?=")) { out_tokens.push_back({LexKind::Like, "?="}); i += 2; continue; }
        if (rest.starts_with("||")) { out_tokens.push_back({LexKind::Or, "||"}); i += 2; continue; }

        switch (c) {
            case '(': out_tokens.push_back({LexKind::LParen, "("}); ++i; continue;
            case ')': out_tokens.push_back({LexKind::RParen, ")"}); ++i; continue;
            case ']': out_tokens.push_back({LexKind::RBracket, "]"}); ++i; continue;
            case '{': out_tokens.push_back({LexKind::LBrace, "{"}); ++i; continue;
            case '}': out_tokens.push_back({LexKind::RBrace, "}"}); ++i; continue;
            case ',': out_tokens.push_back({LexKind::Comma, ","}); ++i; continue;
            case ':': out_tokens.push_back({LexKind::Colon, ":"}); ++i; continue;
            case '.': out_tokens.push_back({LexKind::Dot, "."}); ++i; continue;
            case '=': out_tokens.push_back({LexKind::AssignOrEq, "="}); ++i; continue;
            case '<': out_tokens.push_back({LexKind::Lt, "<"}); ++i; continue;
            case '>': out_tokens.push_back({LexKind::Gt, ">"}); ++i; continue;
            case '+': out_tokens.push_back({LexKind::Plus, "+"}); ++i; continue;
            case '-': out_tokens.push_back({LexKind::Minus, "-"}); ++i; continue;
            case '*': out_tokens.push_back({LexKind::Mul, "*"}); ++i; continue;
            case '/': out_tokens.push_back({LexKind::Div, "/"}); ++i; continue;
            case '\\': out_tokens.push_back({LexKind::IDiv, "\\"}); ++i; continue;
            case '%': out_tokens.push_back({LexKind::Mod, "%"}); ++i; continue;
            default: break;
        }

        // 标识符与关键字（真/假/且/或）
        if (is_ident_start(line, i)) {
            const size_t start = i;
            while (i < n && is_ident_continue(line, i)) {
                i += utf8_char_len(static_cast<unsigned char>(line[i]));
            }
            if (line.substr(i).starts_with("::") && i + 2 < n && is_ident_start(line, i + 2)) {
                i += 2;
                while (i < n && is_ident_continue(line, i))
                    i += utf8_char_len(static_cast<unsigned char>(line[i]));
            }
            const std::string word(line.substr(start, i - start));
            if (word == "真") out_tokens.push_back({LexKind::BoolTrue, word});
            else if (word == "假") out_tokens.push_back({LexKind::BoolFalse, word});
            else if (word == "且") out_tokens.push_back({LexKind::And, word});
            else if (word == "或") out_tokens.push_back({LexKind::Or, word});
            else out_tokens.push_back({LexKind::Ident, word});
            continue;
        }

        out_error = "无法识别的字符: '" + std::string(line.substr(i, utf8_char_len(c))) + "'";
        return false;
    }

    out_tokens.push_back({LexKind::End, {}});
    return true;
}
