#include "ide_smart_var_internal.hpp"
#include "ide_text_utils.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::core::smart_var_detail {

namespace {

bool is_ascii_ident_start(unsigned char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_ascii_ident_cont(unsigned char c) noexcept {
    return is_ascii_ident_start(c) || (c >= '0' && c <= '9');
}

bool is_punct_2b(std::string_view bi) noexcept {
    return bi == "×" || bi == "÷";
}

bool is_fullwidth_punct_3b(std::string_view tri) noexcept {
    return tri == "（" || tri == "）" || tri == "，" || tri == "＝" ||
           tri == "≠" || tri == "＜" || tri == "＞" || tri == "≤" ||
           tri == "≥" || tri == "≈" || tri == "＋" || tri == "－" ||
           tri == "＊" || tri == "／" || tri == "＼" || tri == "％" || tri == "［" ||
           tri == "］" || tri == "【" || tri == "】" || tri == "｛" ||
           tri == "｝" || tri == "“" || tri == "”" || tri == "‘" ||
           tri == "’" || tri == "　" || tri == "．" || tri == "。" ||
           tri == "、" || tri == "；" || tri == "：";
}

bool token_can_end_expr(TokKind k) noexcept {
    return k == TokKind::Ident || k == TokKind::RParen || k == TokKind::RBracket;
}

class ExprParser {
public:
    explicit ExprParser(const std::vector<Token>& toks) : toks_(toks) {}

    std::unique_ptr<Expr> parse_statement() {
        if (peek().kind == TokKind::Ident && peek().text == "异步") {
            advance();
        }
        if (peek().kind == TokKind::Eof) return nullptr;

        const size_t eq_pos = find_top_level_eq();
        if (eq_pos != std::string::npos) {
            auto lhs = parse_expr_until(eq_pos);
            pos_ = eq_pos + 1;
            auto rhs = parse_or();
            auto node = std::make_unique<Expr>();
            node->kind = ExprKind::Assign;
            node->text = "＝";
            node->left = std::move(lhs);
            node->right = std::move(rhs);
            return node;
        }
        return parse_or();
    }

private:
    const std::vector<Token>& toks_;
    size_t                    pos_ = 0;
    size_t                    limit_ = std::string::npos;

    const Token& peek() const noexcept {
        if (pos_ >= toks_.size() || (limit_ != std::string::npos && pos_ >= limit_)) {
            static const Token kEof{TokKind::Eof, {}};
            return kEof;
        }
        return toks_[pos_];
    }

    const Token& advance() noexcept {
        const Token& t = peek();
        if (t.kind != TokKind::Eof) ++pos_;
        return t;
    }

    size_t find_top_level_eq() const noexcept {
        int paren = 0;
        int bracket = 0;
        int brace = 0;
        for (size_t i = pos_; i < toks_.size(); ++i) {
            const TokKind k = toks_[i].kind;
            if (k == TokKind::Eof) break;
            if (k == TokKind::LParen) ++paren;
            else if (k == TokKind::RParen && paren > 0) --paren;
            else if (k == TokKind::LBracket) ++bracket;
            else if (k == TokKind::RBracket && bracket > 0) --bracket;
            else if (k == TokKind::LBrace) ++brace;
            else if (k == TokKind::RBrace && brace > 0) --brace;
            else if (k == TokKind::Eq && paren == 0 && bracket == 0 && brace == 0 && i > pos_) {
                return i;
            }
        }
        return std::string::npos;
    }

    std::unique_ptr<Expr> parse_expr_until(size_t end_idx) {
        const size_t saved = limit_;
        limit_ = end_idx;
        auto e = parse_or();
        limit_ = saved;
        return e;
    }

    std::unique_ptr<Expr> parse_or() {
        auto lhs = parse_and();
        while (peek().kind == TokKind::Or) {
            std::string op = advance().text;
            auto rhs = parse_and();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_and() {
        auto lhs = parse_compare();
        while (peek().kind == TokKind::And) {
            std::string op = advance().text;
            auto rhs = parse_compare();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_compare() {
        auto lhs = parse_additive();
        while (peek().kind == TokKind::Eq || peek().kind == TokKind::Cmp) {
            std::string op = advance().text;
            auto rhs = parse_additive();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_additive() {
        auto lhs = parse_multiplicative();
        while (peek().kind == TokKind::Plus || peek().kind == TokKind::Minus) {
            std::string op = advance().text;
            auto rhs = parse_multiplicative();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_multiplicative() {
        auto lhs = parse_unary();
        while (peek().kind == TokKind::Mul) {
            std::string op = advance().text;
            auto rhs = parse_unary();
            auto bin = std::make_unique<Expr>();
            bin->kind = ExprKind::Binary;
            bin->text = std::move(op);
            bin->left = std::move(lhs);
            bin->right = std::move(rhs);
            lhs = std::move(bin);
        }
        return lhs;
    }

    std::unique_ptr<Expr> parse_unary() {
        if (peek().kind == TokKind::Minus || peek().kind == TokKind::Plus || peek().kind == TokKind::Not) {
            std::string op = advance().text;
            auto operand = parse_unary();
            auto node = std::make_unique<Expr>();
            node->kind = ExprKind::Unary;
            node->text = std::move(op);
            node->left = std::move(operand);
            return node;
        }
        return parse_postfix();
    }

    std::unique_ptr<Expr> parse_postfix() {
        auto base = parse_primary();
        if (!base) return nullptr;
        for (;;) {
            if (peek().kind == TokKind::Dot) {
                advance();
                if (peek().kind == TokKind::Ident) {
                    auto mem = std::make_unique<Expr>();
                    mem->kind = ExprKind::Member;
                    mem->text = advance().text;
                    mem->left = std::move(base);
                    base = std::move(mem);
                } else {
                    break;
                }
            } else if (peek().kind == TokKind::LParen) {
                advance();
                auto call = std::make_unique<Expr>();
                call->kind = ExprKind::Call;
                call->left = std::move(base);
                if (peek().kind != TokKind::RParen && peek().kind != TokKind::Eof) {
                    for (;;) {
                        if (peek().kind == TokKind::Comma) {
                            auto emp = std::make_unique<Expr>();
                            emp->kind = ExprKind::Empty;
                            call->args.push_back(std::move(emp));
                            advance();
                            if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) {
                                auto tail = std::make_unique<Expr>();
                                tail->kind = ExprKind::Empty;
                                call->args.push_back(std::move(tail));
                                break;
                            }
                            continue;
                        }
                        if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) break;
                        auto arg = parse_or();
                        if (!arg) {
                            arg = std::make_unique<Expr>();
                            arg->kind = ExprKind::Empty;
                        }
                        call->args.push_back(std::move(arg));
                        if (peek().kind == TokKind::Comma) {
                            advance();
                            if (peek().kind == TokKind::RParen || peek().kind == TokKind::Eof) {
                                auto tail = std::make_unique<Expr>();
                                tail->kind = ExprKind::Empty;
                                call->args.push_back(std::move(tail));
                                break;
                            }
                        } else {
                            break;
                        }
                    }
                }
                if (peek().kind == TokKind::RParen) advance();
                base = std::move(call);
            } else if (peek().kind == TokKind::LBracket) {
                advance();
                auto idx = std::make_unique<Expr>();
                idx->kind = ExprKind::Index;
                idx->left = std::move(base);
                while (peek().kind != TokKind::RBracket && peek().kind != TokKind::Eof) {
                    auto sub = parse_or();
                    if (sub) idx->args.push_back(std::move(sub));
                    if (peek().kind == TokKind::Comma) advance();
                    else break;
                }
                if (peek().kind == TokKind::RBracket) advance();
                base = std::move(idx);
            } else {
                break;
            }
        }
        return base;
    }

    std::unique_ptr<Expr> parse_primary() {
        const Token& t = peek();
        switch (t.kind) {
            case TokKind::Ident: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::Ident;
                node->text = advance().text;
                return node;
            }
            case TokKind::StringLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::StringLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::IntLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::IntLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::FloatLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::FloatLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::BoolLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::BoolLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::DateTimeLit: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::DateTimeLit;
                node->text = advance().text;
                return node;
            }
            case TokKind::ConstRef: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::ConstRef;
                node->text = advance().text;
                return node;
            }
            case TokKind::SubPtrRef: {
                auto node = std::make_unique<Expr>();
                node->kind = ExprKind::SubPtrRef;
                node->text = advance().text;
                return node;
            }
            case TokKind::LParen: {
                advance();
                auto inner = parse_or();
                if (peek().kind == TokKind::RParen) advance();
                return inner;
            }
            case TokKind::LBrace: {
                advance();
                auto bin = std::make_unique<Expr>();
                bin->kind = ExprKind::BinLit;
                while (peek().kind != TokKind::RBrace && peek().kind != TokKind::Eof) {
                    auto elem = parse_or();
                    if (elem) bin->args.push_back(std::move(elem));
                    if (peek().kind == TokKind::Comma) advance();
                    else break;
                }
                if (peek().kind == TokKind::RBrace) advance();
                return bin;
            }
            default:
                return nullptr;
        }
    }
};

} // namespace

bool is_epl_keyword(std::string_view w) noexcept {
    static constexpr std::string_view kKeywords[] = {
        "真", "假", "且", "或", "非", "空",
        "返回", "结束", "跳出循环", "到循环尾", "异步", "等待",
        "如果", "如果真", "如果结束", "如果真结束", "否则",
        "判断", "判断开始", "判断结束", "默认",
        "条件判断", "条件判断开始", "条件判断结束", "条件默认",
        "计次循环首", "计次循环尾", "判断循环首", "判断循环尾",
        "循环判断首", "循环判断尾", "变量循环首", "变量循环尾",
        "尝试", "出错", "尝试结束", "并发", "并行",
        "本对象", "父对象",
    };
    for (std::string_view kw : kKeywords) {
        if (w == kw) return true;
    }
    return false;
}

std::vector<Token> lex_smart_var_statement(std::string_view s) {
    std::vector<Token> out;
    size_t i = 0;
    const size_t n = s.size();

    auto prev_kind = [&]() -> TokKind {
        return out.empty() ? TokKind::Eof : out.back().kind;
    };

    auto scan_ident = [&](size_t start) -> size_t {
        size_t j = start;
        while (j < n) {
            const unsigned char ch = static_cast<unsigned char>(s[j]);
            if (ch < 0x80u) {
                if (!is_ascii_ident_cont(ch)) break;
                ++j;
            } else {
                const size_t clen = utf8_next_cp(s, j) - j;
                if (clen == 2 && is_punct_2b(s.substr(j, 2))) break;
                if (clen == 3 && is_fullwidth_punct_3b(s.substr(j, 3))) break;
                j += clen;
            }
        }
        return j;
    };

    while (i < n) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') { ++i; continue; }
        if (i + 3 <= n && s.substr(i, 3) == "\xE3\x80\x80") { i += 3; continue; }

        if (c == '\'' || (c == '/' && i + 1 < n && s[i + 1] == '/')) break;
        if (i + 3 <= n && (s.substr(i, 3) == "‘" || s.substr(i, 3) == "’")) break;

        if (c == '"') {
            const size_t start = i++;
            while (i < n && s[i] != '"') ++i;
            if (i < n) ++i;
            out.push_back(Token{TokKind::StringLit, std::string(s.substr(start, i - start))});
            continue;
        }
        if (i + 3 <= n && s.substr(i, 3) == "“") {
            const size_t start = i;
            int depth = 1;
            i += 3;
            while (i < n && depth > 0) {
                if (i + 3 <= n && s.substr(i, 3) == "“") { ++depth; i += 3; }
                else if (i + 3 <= n && s.substr(i, 3) == "”") { --depth; i += 3; }
                else { ++i; }
            }
            out.push_back(Token{TokKind::StringLit, std::string(s.substr(start, i - start))});
            continue;
        }

        if (c == '[' && !token_can_end_expr(prev_kind())) {
            const size_t start = i++;
            while (i < n && s[i] != ']') ++i;
            if (i < n) ++i;
            out.push_back(Token{TokKind::DateTimeLit, std::string(s.substr(start, i - start))});
            continue;
        }

        if (c == '#') {
            ++i;
            while (i < n && (s[i] == ' ' || s[i] == '\t')) ++i;
            const size_t id_start = i;
            i = scan_ident(i);
            if (i < n && (s[i] == '.' || (i + 3 <= n && s.substr(i, 3) == "．"))) {
                const size_t dot_len = (s[i] == '.') ? 1u : 3u;
                const size_t after_dot = i + dot_len;
                const size_t member_end = scan_ident(after_dot);
                if (member_end > after_dot) {
                    std::string full(s.substr(id_start, i - id_start));
                    full.push_back('.');
                    full.append(s.substr(after_dot, member_end - after_dot));
                    i = member_end;
                    out.push_back(Token{TokKind::ConstRef, std::move(full)});
                    continue;
                }
            }
            out.push_back(Token{TokKind::ConstRef, std::string(s.substr(id_start, i - id_start))});
            continue;
        }

        if (c == '&') {
            if (i + 1 < n && s[i + 1] == '&') {
                out.push_back(Token{TokKind::And, "&&"});
                i += 2;
                continue;
            }
            ++i;
            while (i < n && (s[i] == ' ' || s[i] == '\t')) ++i;
            const size_t id_start = i;
            i = scan_ident(i);
            out.push_back(Token{TokKind::SubPtrRef, std::string(s.substr(id_start, i - id_start))});
            continue;
        }

        if (c >= '0' && c <= '9') {
            const size_t start = i;
            auto is_dec = [](unsigned char ch) noexcept { return ch >= '0' && ch <= '9'; };
            auto is_hex = [](unsigned char ch) noexcept {
                return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F');
            };
            auto scan_digits = [&](bool hex) {
                const size_t begin = i;
                auto is_d = [&](unsigned char ch) noexcept { return hex ? is_hex(ch) : is_dec(ch); };
                while (i < n) {
                    const unsigned char ch = static_cast<unsigned char>(s[i]);
                    if (is_d(ch)) {
                        ++i;
                    } else if (ch == '_' && i > begin && i + 1 < n && is_d(static_cast<unsigned char>(s[i + 1]))) {
                        ++i;
                    } else {
                        break;
                    }
                }
            };
            bool has_dot_or_exp = false;
            if (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X') &&
                i + 2 < n && is_hex(static_cast<unsigned char>(s[i + 2]))) {
                i += 2;
                scan_digits(true);
            } else if (c == '0' && i + 1 < n && (s[i + 1] == 'b' || s[i + 1] == 'B') &&
                       i + 2 < n && (s[i + 2] == '0' || s[i + 2] == '1')) {
                i += 2;
                while (i < n && (s[i] == '0' || s[i] == '1' || s[i] == '_')) ++i;
            } else {
                scan_digits(false);
                if (i + 1 < n && s[i] == '.' && is_dec(static_cast<unsigned char>(s[i + 1]))) {
                    has_dot_or_exp = true;
                    ++i;
                    scan_digits(false);
                }
                if (i < n && (s[i] == 'e' || s[i] == 'E')) {
                    size_t j = i + 1;
                    if (j < n && (s[j] == '+' || s[j] == '-')) ++j;
                    if (j < n && is_dec(static_cast<unsigned char>(s[j]))) {
                        has_dot_or_exp = true;
                        i = j;
                        scan_digits(false);
                    }
                }
            }
            std::string lit(s.substr(start, i - start));
            std::erase(lit, '_');
            out.push_back(Token{has_dot_or_exp ? TokKind::FloatLit : TokKind::IntLit, std::move(lit)});
            continue;
        }

        if (i + 2 <= n) {
            const std::string_view bi = s.substr(i, 2);
            if (is_punct_2b(bi)) {
                out.push_back(Token{TokKind::Mul, std::string(bi)});
                i += 2;
                continue;
            }
        }

        if (i + 3 <= n) {
            const std::string_view tri = s.substr(i, 3);
            if (tri == "（") { out.push_back(Token{TokKind::LParen, "("}); i += 3; continue; }
            if (tri == "）") { out.push_back(Token{TokKind::RParen, ")"}); i += 3; continue; }
            if (tri == "［" || tri == "【") { out.push_back(Token{TokKind::LBracket, "["}); i += 3; continue; }
            if (tri == "］" || tri == "】") { out.push_back(Token{TokKind::RBracket, "]"}); i += 3; continue; }
            if (tri == "｛") { out.push_back(Token{TokKind::LBrace, "{"}); i += 3; continue; }
            if (tri == "｝") { out.push_back(Token{TokKind::RBrace, "}"}); i += 3; continue; }
            if (tri == "，") { out.push_back(Token{TokKind::Comma, ","}); i += 3; continue; }
            if (tri == "．") { out.push_back(Token{TokKind::Dot, "."}); i += 3; continue; }
            if (tri == "＝") { out.push_back(Token{TokKind::Eq, "＝"}); i += 3; continue; }
            if (tri == "≠" || tri == "＞" || tri == "＜" || tri == "≥" || tri == "≤" || tri == "≈") {
                out.push_back(Token{TokKind::Cmp, std::string(tri)});
                i += 3;
                continue;
            }
            if (tri == "＋") { out.push_back(Token{TokKind::Plus, "＋"}); i += 3; continue; }
            if (tri == "－") { out.push_back(Token{TokKind::Minus, "－"}); i += 3; continue; }
            if (tri == "＊") { out.push_back(Token{TokKind::Mul, "*"}); i += 3; continue; }
            if (tri == "／") { out.push_back(Token{TokKind::Mul, "/"}); i += 3; continue; }
            if (tri == "＼" || tri == "％") {
                out.push_back(Token{TokKind::Mul, std::string(tri)});
                i += 3;
                continue;
            }
            if (is_fullwidth_punct_3b(tri)) { i += 3; continue; }
        }

        if (i + 1 < n) {
            const std::string_view two = s.substr(i, 2);
            if (two == "+=" || two == "-=" || two == "*=" || two == "/=" || two == "\\=" || two == "%=") {
                out.push_back(Token{TokKind::Eq, "="});
                i += 2;
                continue;
            }
            if (two == "++" || two == "--") {
                if (!out.empty()) {
                    out.push_back(Token{TokKind::Eq, "="});
                    out.push_back(Token{TokKind::IntLit, "1"});
                }
                i += 2;
                continue;
            }
            if (two == "==") { out.push_back(Token{TokKind::Eq, "=="}); i += 2; continue; }
            if (two == "||") { out.push_back(Token{TokKind::Or, "||"}); i += 2; continue; }
            if (two == "!=" || two == "<>" || two == ">=" || two == "<=" || two == "?=") {
                out.push_back(Token{TokKind::Cmp, std::string(two)});
                i += 2;
                continue;
            }
        }

        if (c == '(') { out.push_back(Token{TokKind::LParen, "("}); ++i; continue; }
        if (c == ')') { out.push_back(Token{TokKind::RParen, ")"}); ++i; continue; }
        if (c == '[') { out.push_back(Token{TokKind::LBracket, "["}); ++i; continue; }
        if (c == ']') { out.push_back(Token{TokKind::RBracket, "]"}); ++i; continue; }
        if (c == '{') { out.push_back(Token{TokKind::LBrace, "{"}); ++i; continue; }
        if (c == '}') { out.push_back(Token{TokKind::RBrace, "}"}); ++i; continue; }
        if (c == ',') { out.push_back(Token{TokKind::Comma, ","}); ++i; continue; }
        if (c == '.') { out.push_back(Token{TokKind::Dot, "."}); ++i; continue; }
        if (c == '=') { out.push_back(Token{TokKind::Eq, "="}); ++i; continue; }
        if (c == '<' || c == '>') { out.push_back(Token{TokKind::Cmp, std::string(1, static_cast<char>(c))}); ++i; continue; }
        if (c == '+') { out.push_back(Token{TokKind::Plus, "+"}); ++i; continue; }
        if (c == '-') { out.push_back(Token{TokKind::Minus, "-"}); ++i; continue; }
        if (c == '*' || c == '/' || c == '\\' || c == '%') {
            out.push_back(Token{TokKind::Mul, std::string(1, static_cast<char>(c))});
            ++i;
            continue;
        }

        if (is_ascii_ident_start(c) || c >= 0x80u) {
            const size_t start = i;
            i = scan_ident(i);
            if (i > start) {
                std::string word(s.substr(start, i - start));
                if (word == "真" || word == "假") {
                    out.push_back(Token{TokKind::BoolLit, std::move(word)});
                } else if (word == "且") {
                    out.push_back(Token{TokKind::And, std::move(word)});
                } else if (word == "或") {
                    out.push_back(Token{TokKind::Or, std::move(word)});
                } else if (word == "非") {
                    out.push_back(Token{TokKind::Not, std::move(word)});
                } else {
                    out.push_back(Token{TokKind::Ident, std::move(word)});
                }
                continue;
            }
        }

        ++i;
    }

    out.push_back(Token{TokKind::Eof, {}});
    return out;
}

std::unique_ptr<Expr> parse_smart_var_statement(const std::vector<Token>& toks) {
    ExprParser parser(toks);
    return parser.parse_statement();
}

} // namespace easycore_ide::core::smart_var_detail
