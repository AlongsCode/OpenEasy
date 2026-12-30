#include "ide_core/ide_symbol_rename.hpp"

#include <cctype>
#include <cstddef>
#include <vector>

namespace easycore_ide::core {

namespace {

inline unsigned char ascii_lower_byte(unsigned char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<unsigned char>(c + ('a' - 'A')) : c;
}

std::string_view trim_sv(std::string_view sv) noexcept {
    while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n')) {
        sv.remove_suffix(1);
    }
    return sv;
}

// 解码一个 UTF-8 码点并推进 pos；遇到非法字节按单字节推进并返回 0xFFFD。
uint32_t decode_utf8(std::string_view sv, size_t& pos) noexcept {
    if (pos >= sv.size()) return 0u;
    const unsigned char b0 = static_cast<unsigned char>(sv[pos]);
    if (b0 < 0x80u) {
        ++pos;
        return b0;
    }
    if ((b0 & 0xE0u) == 0xC0u && pos + 1 < sv.size()) {
        const unsigned char b1 = static_cast<unsigned char>(sv[pos + 1]);
        if ((b1 & 0xC0u) == 0x80u) {
            pos += 2;
            return ((b0 & 0x1Fu) << 6) | (b1 & 0x3Fu);
        }
    }
    if ((b0 & 0xF0u) == 0xE0u && pos + 2 < sv.size()) {
        const unsigned char b1 = static_cast<unsigned char>(sv[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(sv[pos + 2]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
            pos += 3;
            return ((b0 & 0x0Fu) << 12) | ((b1 & 0x3Fu) << 6) | (b2 & 0x3Fu);
        }
    }
    if ((b0 & 0xF8u) == 0xF0u && pos + 3 < sv.size()) {
        const unsigned char b1 = static_cast<unsigned char>(sv[pos + 1]);
        const unsigned char b2 = static_cast<unsigned char>(sv[pos + 2]);
        const unsigned char b3 = static_cast<unsigned char>(sv[pos + 3]);
        if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u && (b3 & 0xC0u) == 0x80u) {
            pos += 4;
            return ((b0 & 0x07u) << 18) | ((b1 & 0x3Fu) << 12) | ((b2 & 0x3Fu) << 6) | (b3 & 0x3Fu);
        }
    }
    ++pos;
    return 0xFFFDu;
}

bool is_eyuyan_ident_cp(uint32_t cp) noexcept {
    if (cp == 0u || cp == 0xFFFDu) return false;
    if (cp < 0x80u) {
        return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
               (cp >= '0' && cp <= '9') || cp == '_';
    }
    // 排除中英文全角标点、空白和数学运算符（易语言操作符：＝ ≠ ≤ ≥ × ÷ “ ” （ ） ， 等）
    if (cp == 0x00A0u || cp == 0x00B7u || cp == 0x00D7u || cp == 0x00F7u) return false;
    if (cp >= 0x2000u && cp <= 0x206Fu) return false;
    if (cp >= 0x2200u && cp <= 0x22FFu) return false;
    if (cp >= 0x3000u && cp <= 0x303Fu) return false;
    if (cp >= 0xFE30u && cp <= 0xFE6Fu) return false;
    if (cp >= 0xFF00u && cp <= 0xFF0Fu) return false;
    if (cp >= 0xFF1Au && cp <= 0xFF20u) return false;
    if (cp >= 0xFF3Bu && cp <= 0xFF40u) return false;
    if (cp >= 0xFF5Bu && cp <= 0xFF65u) return false;
    return true;
}

bool is_reserved_word(std::string_view name) noexcept {
    static constexpr std::string_view kReserved[] = {
        "如果", "如果真", "如果真结束", "否则", "如果结束",
        "判断", "判断开始", "默认", "判断结束",
        "计次循环首", "计次循环尾", "变量循环首", "变量循环尾",
        "判断循环首", "判断循环尾", "循环判断首", "循环判断尾",
        "条件判断", "条件否则", "条件结束",
        "返回", "跳出循环", "到循环尾", "结束",
        "且", "或", "真", "假", "空",
        "字节型", "短整数型", "整数型", "长整数型", "小数型", "双精度小数型",
        "逻辑型", "日期时间型", "子程序指针", "文本型", "字节集", "通用型",
        "平台整数型", "平台正整数型",
    };
    for (std::string_view w : kReserved) {
        if (name == w) return true;
    }
    return false;
}

bool contains_icase(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    const unsigned char first = ascii_lower_byte(static_cast<unsigned char>(needle[0]));
    const size_t limit = haystack.size() - needle.size();
    for (size_t i = 0; i <= limit; ++i) {
        if (ascii_lower_byte(static_cast<unsigned char>(haystack[i])) != first) continue;
        bool ok = true;
        for (size_t j = 1; j < needle.size(); ++j) {
            if (ascii_lower_byte(static_cast<unsigned char>(haystack[i + j])) !=
                ascii_lower_byte(static_cast<unsigned char>(needle[j]))) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

bool starts_with_directive_kw(std::string_view trimmed, std::string_view kw) noexcept {
    if (!trimmed.starts_with(kw)) return false;
    if (trimmed.size() == kw.size()) return true;
    const unsigned char next = static_cast<unsigned char>(trimmed[kw.size()]);
    return next == ' ' || next == '\t' || next == ',' || next == '(' ||
           (trimmed.size() >= kw.size() + 3 && trimmed.substr(kw.size(), 3) == "（");
}

// 解析声明行（如 ".子程序 名称, 类型, ..."）指定 0 基字段的字节范围 [start, end)（已去前后空白）。
// 返回 false 表示字段不存在。
bool find_decl_field_range(std::string_view line, std::string_view kw, int field_idx,
                           size_t& out_start, size_t& out_end) noexcept {
    size_t i = 0;
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    if (!line.substr(i).starts_with(kw)) return false;
    i += kw.size();
    if (i < line.size()) {
        const unsigned char c = static_cast<unsigned char>(line[i]);
        if (c != ' ' && c != '\t' && c != ',') return false;
    }
    while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;

    int cur_field = 0;
    size_t field_start = i;
    bool in_ascii_q = false;
    bool in_cn_q = false;
    for (size_t p = i; p <= line.size(); ) {
        bool at_sep = (p == line.size());
        size_t sep_len = 0;
        if (!at_sep) {
            if (in_cn_q) {
                if (p + 3 <= line.size() && line.substr(p, 3) == "”") {
                    in_cn_q = false;
                    p += 3;
                    continue;
                }
                ++p;
                continue;
            }
            if (in_ascii_q) {
                if (line[p] == '"') in_ascii_q = false;
                ++p;
                continue;
            }
            if (line[p] == '"') {
                in_ascii_q = true;
                ++p;
                continue;
            }
            if (p + 3 <= line.size() && line.substr(p, 3) == "“") {
                in_cn_q = true;
                p += 3;
                continue;
            }
            if (line[p] == ',') {
                at_sep = true;
                sep_len = 1;
            } else if (p + 3 <= line.size() && line.substr(p, 3) == "，") {
                at_sep = true;
                sep_len = 3;
            }
        }
        if (at_sep) {
            if (cur_field == field_idx) {
                size_t s = field_start;
                size_t e = p;
                while (s < e && (line[s] == ' ' || line[s] == '\t')) ++s;
                while (e > s && (line[e - 1] == ' ' || line[e - 1] == '\t')) --e;
                out_start = s;
                out_end = e;
                return true;
            }
            if (p == line.size()) break;
            ++cur_field;
            p += sep_len;
            field_start = p;
        } else {
            ++p;
        }
    }
    return false;
}

std::string_view decl_field_sv(std::string_view line, std::string_view kw, int field_idx) noexcept {
    size_t s = 0, e = 0;
    if (!find_decl_field_range(line, kw, field_idx, s, e)) return {};
    return line.substr(s, e - s);
}

bool replace_decl_field(std::string_view line, std::string_view kw, int field_idx,
                        std::string_view old_val, std::string_view new_val,
                        std::string& out_line) {
    size_t s = 0, e = 0;
    if (!find_decl_field_range(line, kw, field_idx, s, e) || s >= e) return false;
    if (!rename_ident_equals(line.substr(s, e - s), old_val)) return false;
    out_line.clear();
    out_line.reserve(line.size() + new_val.size());
    out_line.append(line.substr(0, s));
    out_line.append(new_val);
    out_line.append(line.substr(e));
    return true;
}

struct LineSlice {
    size_t start = 0;
    size_t content_end = 0; // 不含 \r / \n
    size_t eol_end = 0;     // 含 \r\n 或 \n
};

std::vector<LineSlice> split_line_slices(std::string_view src) {
    std::vector<LineSlice> out;
    size_t pos = 0;
    while (pos < src.size()) {
        const size_t nl = src.find('\n', pos);
        if (nl == std::string_view::npos) {
            size_t ce = src.size();
            if (ce > pos && src[ce - 1] == '\r') --ce;
            out.push_back({pos, ce, src.size()});
            break;
        }
        size_t ce = nl;
        if (ce > pos && src[ce - 1] == '\r') --ce;
        out.push_back({pos, ce, nl + 1});
        pos = nl + 1;
    }
    return out;
}

// 检查是否为带条件/循环表达式的流控指令行，若是则返回表达式开始偏移（位于指令关键字之后），否则返回 npos。
size_t flow_expr_start_offset(std::string_view line) noexcept {
    size_t indent = 0;
    while (indent < line.size() && (line[indent] == ' ' || line[indent] == '\t')) ++indent;
    const std::string_view trimmed = line.substr(indent);
    if (trimmed.empty() || trimmed[0] != '.') return std::string_view::npos;
    static constexpr std::string_view kFlowExprKws[] = {
        ".如果真", ".如果", ".判断开始", ".判断",
        ".计次循环首", ".变量循环首", ".判断循环首", ".循环判断尾",
    };
    for (std::string_view kw : kFlowExprKws) {
        if (starts_with_directive_kw(trimmed, kw)) {
            return indent + kw.size();
        }
    }
    return std::string_view::npos;
}

bool is_dot_directive_line(std::string_view line) noexcept {
    size_t indent = 0;
    while (indent < line.size() && (line[indent] == ' ' || line[indent] == '\t')) ++indent;
    return indent < line.size() && line[indent] == '.';
}

// 查找位于 tok_start 之前最近一个非空白字符（忽略空格/制表符），并解析是否为 '.' / '#' / '&' / "::"
struct PrevContext {
    bool after_dot = false;
    bool after_hash = false;       // 紧邻 '#' 或 '#' 后接本标识符
    bool after_amp = false;        // '&' 取子程序地址
    bool after_scope_op = false;   // "::" 作用域限定
    bool dot_prefix_chained = false; // dot_prefix 自身前接 '.' / '#' / '&' / '::'
    std::string_view scope_prefix; // 若 after_scope_op，为 "::" 左侧的程序集/模块标识符
    std::string_view dot_prefix;   // 若 after_dot，为 '.' / '．' 左侧紧邻标识符
};

PrevContext analyze_prev_context(std::string_view s, size_t tok_start) noexcept {
    PrevContext ctx;
    if (tok_start == 0) return ctx;

    // 紧邻 '#' 判定（标准易语言常量 #常量名 允许无空格或空格）
    size_t p = tok_start;
    while (p > 0 && (s[p - 1] == ' ' || s[p - 1] == '\t')) --p;
    if (p == 0) return ctx;

    auto extract_left_ident = [&](size_t end_pos, size_t& out_start) noexcept -> std::string_view {
        size_t q = end_pos;
        while (q > 0 && (s[q - 1] == ' ' || s[q - 1] == '\t')) --q;
        size_t scan = 0;
        size_t last_ident_start = q;
        bool last_was_ident = false;
        while (scan < q) {
            const size_t cp_pos = scan;
            const uint32_t cp = decode_utf8(s.substr(0, q), scan);
            if (is_eyuyan_ident_cp(cp)) {
                if (!last_was_ident) last_ident_start = cp_pos;
                last_was_ident = true;
            } else {
                last_was_ident = false;
            }
        }
        if (last_was_ident) {
            out_start = last_ident_start;
            return s.substr(last_ident_start, q - last_ident_start);
        }
        out_start = q;
        return {};
    };

    const char ch = s[p - 1];
    const bool fullwidth_dot = (p >= 3 && s.substr(p - 3, 3) == "．");
    if (ch == '.' || fullwidth_dot) {
        ctx.after_dot = true;
        size_t dp_start = 0;
        ctx.dot_prefix = extract_left_ident(fullwidth_dot ? (p - 3) : (p - 1), dp_start);
        if (!ctx.dot_prefix.empty()) {
            size_t b = dp_start;
            while (b > 0 && (s[b - 1] == ' ' || s[b - 1] == '\t')) --b;
            if (b > 0) {
                const char bc = s[b - 1];
                if (bc == '.' || bc == '#' || bc == '&' ||
                    (bc == ':' && b >= 2 && s[b - 2] == ':') ||
                    (b >= 3 && s.substr(b - 3, 3) == "．")) {
                    ctx.dot_prefix_chained = true;
                }
            }
        }
    } else if (ch == '#') {
        ctx.after_hash = true;
    } else if (ch == '&') {
        ctx.after_amp = true;
    } else if (ch == ':' && p >= 2 && s[p - 2] == ':') {
        ctx.after_scope_op = true;
        size_t id_start = 0;
        ctx.scope_prefix = extract_left_ident(p - 2, id_start);
    }
    return ctx;
}

struct NextContext {
    bool before_lparen = false;   // 后接 '(' 或 '（'（函数/子程序/DLL调用）
    bool before_scope_op = false; // 后接 "::"（程序集限定前缀）
};

NextContext analyze_next_context(std::string_view s, size_t tok_end) noexcept {
    NextContext ctx;
    size_t p = tok_end;
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t')) ++p;
    if (p >= s.size()) return ctx;
    if (s[p] == '(' || (p + 3 <= s.size() && s.substr(p, 3) == "（")) {
        ctx.before_lparen = true;
    } else if (s[p] == ':' && p + 1 < s.size() && s[p + 1] == ':') {
        ctx.before_scope_op = true;
    }
    return ctx;
}

} // namespace

bool rename_ident_equals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (ascii_lower_byte(static_cast<unsigned char>(a[i])) !=
            ascii_lower_byte(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

bool is_valid_rename_identifier(std::string_view name_utf8) {
    const std::string_view sv = trim_sv(name_utf8);
    if (sv.empty() || sv.size() != name_utf8.size()) return false;
    const unsigned char first = static_cast<unsigned char>(sv[0]);
    if (first >= '0' && first <= '9') return false;
    if (is_reserved_word(sv)) return false;

    size_t pos = 0;
    while (pos < sv.size()) {
        const uint32_t cp = decode_utf8(sv, pos);
        if (!is_eyuyan_ident_cp(cp)) return false;
    }
    return true;
}

int32_t rename_symbol_in_statement(std::string_view stmt_utf8,
                                   SymbolRenameKind kind,
                                   std::string_view old_name,
                                   std::string_view new_name,
                                   std::string_view owner_assembly,
                                   bool shadowed_by_var,
                                   std::string& out_stmt) {
    out_stmt.clear();
    if (old_name.empty() || new_name.empty() || old_name == new_name) {
        out_stmt.assign(stmt_utf8);
        return 0;
    }
    if (!contains_icase(stmt_utf8, old_name)) {
        out_stmt.assign(stmt_utf8);
        return 0;
    }

    int32_t count = 0;
    out_stmt.reserve(stmt_utf8.size() + 16);
    size_t copy_from = 0;
    size_t pos = 0;

    while (pos < stmt_utf8.size()) {
        const char c = stmt_utf8[pos];

        // 1. 单引号行尾注释：后续全部原样保留
        if (c == '\'') {
            break;
        }
        // 2. ASCII 双引号字符串字面量
        if (c == '"') {
            ++pos;
            while (pos < stmt_utf8.size() && stmt_utf8[pos] != '"') ++pos;
            if (pos < stmt_utf8.size()) ++pos;
            continue;
        }
        // 3. 易语言中文双引号字符串字面量 “...”
        if (pos + 3 <= stmt_utf8.size() && stmt_utf8.substr(pos, 3) == "“") {
            pos += 3;
            while (pos < stmt_utf8.size()) {
                if (pos + 3 <= stmt_utf8.size() && stmt_utf8.substr(pos, 3) == "”") {
                    pos += 3;
                    break;
                }
                ++pos;
            }
            continue;
        }

        // 4. 标识符词元扫描
        size_t next_pos = pos;
        const uint32_t cp = decode_utf8(stmt_utf8, next_pos);
        if (!is_eyuyan_ident_cp(cp)) {
            pos = next_pos;
            continue;
        }

        const size_t tok_start = pos;
        pos = next_pos;
        while (pos < stmt_utf8.size()) {
            size_t probe = pos;
            const uint32_t ncp = decode_utf8(stmt_utf8, probe);
            if (!is_eyuyan_ident_cp(ncp)) break;
            pos = probe;
        }
        const size_t tok_end = pos;
        const std::string_view tok = stmt_utf8.substr(tok_start, tok_end - tok_start);
        if (!rename_ident_equals(tok, old_name)) continue;

        const PrevContext prev = analyze_prev_context(stmt_utf8, tok_start);
        const NextContext next = analyze_next_context(stmt_utf8, tok_end);

        // 后接 "::" 时是程序集限定名前缀，不作为变量/子程序/常量替换
        if (next.before_scope_op) continue;

        bool should_replace = false;
        switch (kind) {
            case SymbolRenameKind::Constant:
                should_replace = prev.after_hash && !prev.after_dot && !prev.after_scope_op;
                break;

            case SymbolRenameKind::Param:
            case SymbolRenameKind::LocalVar:
            case SymbolRenameKind::AssemblyVar:
            case SymbolRenameKind::GlobalVar:
                // 变量引用不能在 . / # / :: / & 之后，也不能直接作为函数调用 ident(...)
                should_replace = !prev.after_dot && !prev.after_hash &&
                                 !prev.after_scope_op && !prev.after_amp &&
                                 !next.before_lparen && !shadowed_by_var;
                break;

            case SymbolRenameKind::Subroutine:
                if (prev.after_dot || prev.after_hash) {
                    should_replace = false;
                } else if (prev.after_scope_op) {
                    should_replace = !owner_assembly.empty() &&
                                     rename_ident_equals(prev.scope_prefix, owner_assembly);
                } else if (prev.after_amp || next.before_lparen) {
                    // &子程序名 或 子程序名(...) 明确指向子程序，不受同名局部变量遮蔽
                    should_replace = true;
                } else {
                    should_replace = !shadowed_by_var;
                }
                break;

            case SymbolRenameKind::DllCommand:
                if (prev.after_dot || prev.after_hash || prev.after_scope_op) {
                    should_replace = false;
                } else if (prev.after_amp || next.before_lparen) {
                    should_replace = true;
                } else {
                    should_replace = !shadowed_by_var;
                }
                break;

            case SymbolRenameKind::DataType:
                should_replace = false;
                break;
        }

        if (should_replace) {
            out_stmt.append(stmt_utf8.substr(copy_from, tok_start - copy_from));
            out_stmt.append(new_name);
            copy_from = tok_end;
            ++count;
        }
    }

    out_stmt.append(stmt_utf8.substr(copy_from));
    return count;
}

SymbolRenameResult rename_symbol_in_assembly_source(std::string_view source_utf8,
                                                    const SymbolRenameRequest& req,
                                                    bool is_owner_assembly) {
    SymbolRenameResult res;
    if (req.old_name.empty() || req.new_name.empty() || req.old_name == req.new_name) {
        return res;
    }
    if (!contains_icase(source_utf8, req.old_name)) {
        return res;
    }

    // 作用域快速裁剪
    if ((req.kind == SymbolRenameKind::Param || req.kind == SymbolRenameKind::LocalVar ||
         req.kind == SymbolRenameKind::AssemblyVar) && !is_owner_assembly) {
        return res;
    }
    if (req.kind == SymbolRenameKind::Subroutine && req.owner_is_class && !is_owner_assembly) {
        return res;
    }

    const auto lines = split_line_slices(source_utf8);
    if (lines.empty()) return res;

    // 第一遍：收集程序集变量遮蔽和每个子程序区间的局部/参数遮蔽信息
    struct SubRange {
        size_t      start_line = 0;
        size_t      end_line = 0; // exclusive
        std::string name;
        bool        has_var_shadow = false;
    };
    bool has_asm_var_shadow = false;
    std::vector<SubRange> subs;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::string_view ln = source_utf8.substr(lines[li].start, lines[li].content_end - lines[li].start);
        const std::string_view trimmed = trim_sv(ln);
        if (starts_with_directive_kw(trimmed, ".程序集变量")) {
            const std::string_view vname = decl_field_sv(ln, ".程序集变量", 0);
            if (!vname.empty() && rename_ident_equals(vname, req.old_name)) {
                has_asm_var_shadow = true;
            }
        } else if (starts_with_directive_kw(trimmed, ".子程序")) {
            if (!subs.empty()) subs.back().end_line = li;
            SubRange sr;
            sr.start_line = li;
            sr.end_line = lines.size();
            sr.name = std::string(decl_field_sv(ln, ".子程序", 0));
            subs.push_back(std::move(sr));
        } else if (!subs.empty()) {
            if (starts_with_directive_kw(trimmed, ".参数")) {
                const std::string_view pname = decl_field_sv(ln, ".参数", 0);
                if (!pname.empty() && rename_ident_equals(pname, req.old_name)) {
                    subs.back().has_var_shadow = true;
                }
            } else if (starts_with_directive_kw(trimmed, ".局部变量")) {
                const std::string_view lname = decl_field_sv(ln, ".局部变量", 0);
                if (!lname.empty() && rename_ident_equals(lname, req.old_name)) {
                    subs.back().has_var_shadow = true;
                }
            }
        }
    }

    // 全局变量在声明了同名程序集变量的程序集中被整页遮蔽
    if (req.kind == SymbolRenameKind::GlobalVar && has_asm_var_shadow) {
        return res;
    }

    // 构建行号 -> 所属子程序索引映射
    std::vector<int> line_sub_idx(lines.size(), -1);
    for (size_t si = 0; si < subs.size(); ++si) {
        for (size_t li = subs[si].start_line; li < subs[si].end_line; ++li) {
            line_sub_idx[li] = static_cast<int>(si);
        }
    }

    std::string out;
    out.reserve(source_utf8.size() + 32);
    int32_t total_repl = 0;
    std::string replaced_line;

    for (size_t li = 0; li < lines.size(); ++li) {
        const auto& sl = lines[li];
        const std::string_view ln = source_utf8.substr(sl.start, sl.content_end - sl.start);
        const std::string_view eol = source_utf8.substr(sl.content_end, sl.eol_end - sl.content_end);
        const std::string_view trimmed = trim_sv(ln);

        if (req.kind == SymbolRenameKind::DataType) {
            static constexpr std::string_view kTypeCol1Kws[] = {
                ".类模块", ".程序集变量", ".子程序", ".参数", ".局部变量",
            };
            bool matched_decl = false;
            for (std::string_view kw : kTypeCol1Kws) {
                if (starts_with_directive_kw(trimmed, kw)) {
                    if (replace_decl_field(ln, kw, 1, req.old_name, req.new_name, replaced_line)) {
                        out.append(replaced_line);
                        out.append(eol);
                        ++total_repl;
                        matched_decl = true;
                    }
                    break;
                }
            }
            if (!matched_decl) {
                out.append(ln);
                out.append(eol);
            }
            continue;
        }

        // 非 DataType：仅处理子程序体内的语句行与流控条件表达式
        const int si = line_sub_idx[li];
        if (si < 0) {
            out.append(ln);
            out.append(eol);
            continue;
        }
        const SubRange& sub = subs[static_cast<size_t>(si)];

        bool process_sub = true;
        bool shadowed = false;
        switch (req.kind) {
            case SymbolRenameKind::Param:
            case SymbolRenameKind::LocalVar:
                process_sub = !req.enclosing_sub.empty() && rename_ident_equals(sub.name, req.enclosing_sub);
                break;
            case SymbolRenameKind::AssemblyVar:
            case SymbolRenameKind::GlobalVar:
                process_sub = !sub.has_var_shadow;
                break;
            case SymbolRenameKind::Subroutine:
            case SymbolRenameKind::DllCommand:
                shadowed = has_asm_var_shadow || sub.has_var_shadow;
                break;
            case SymbolRenameKind::Constant:
                break;
            case SymbolRenameKind::DataType:
                process_sub = false;
                break;
        }

        if (!process_sub || trimmed.empty()) {
            out.append(ln);
            out.append(eol);
            continue;
        }

        if (is_dot_directive_line(ln)) {
            const size_t expr_off = flow_expr_start_offset(ln);
            if (expr_off != std::string_view::npos && expr_off < ln.size()) {
                const int32_t n = rename_symbol_in_statement(
                    ln.substr(expr_off), req.kind, req.old_name, req.new_name,
                    req.owner_assembly, shadowed, replaced_line);
                if (n > 0) {
                    out.append(ln.substr(0, expr_off));
                    out.append(replaced_line);
                    out.append(eol);
                    total_repl += n;
                    continue;
                }
            }
            out.append(ln);
            out.append(eol);
            continue;
        }

        const int32_t n = rename_symbol_in_statement(
            ln, req.kind, req.old_name, req.new_name,
            req.owner_assembly, shadowed, replaced_line);
        if (n > 0) {
            out.append(replaced_line);
            out.append(eol);
            total_repl += n;
        } else {
            out.append(ln);
            out.append(eol);
        }
    }

    if (total_repl > 0) {
        res.changed = true;
        res.replacements = total_repl;
        res.source_utf8 = std::move(out);
    }
    return res;
}

SymbolRenameResult rename_type_in_decl_table_source(std::string_view source_utf8,
                                                    std::string_view old_type,
                                                    std::string_view new_type) {
    SymbolRenameResult res;
    if (old_type.empty() || new_type.empty() || old_type == new_type) return res;
    if (!contains_icase(source_utf8, old_type)) return res;

    const auto lines = split_line_slices(source_utf8);
    if (lines.empty()) return res;

    std::string out;
    out.reserve(source_utf8.size() + 32);
    int32_t total_repl = 0;
    std::string replaced_line;

    static constexpr std::string_view kTableTypeKws[] = {
        ".全局变量", ".成员", ".DLL命令", ".DLL参数",
    };

    for (const auto& sl : lines) {
        const std::string_view ln = source_utf8.substr(sl.start, sl.content_end - sl.start);
        const std::string_view eol = source_utf8.substr(sl.content_end, sl.eol_end - sl.content_end);
        const std::string_view trimmed = trim_sv(ln);
        bool replaced = false;
        for (std::string_view kw : kTableTypeKws) {
            if (starts_with_directive_kw(trimmed, kw)) {
                if (replace_decl_field(ln, kw, 1, old_type, new_type, replaced_line)) {
                    out.append(replaced_line);
                    out.append(eol);
                    ++total_repl;
                    replaced = true;
                }
                break;
            }
        }
        if (!replaced) {
            out.append(ln);
            out.append(eol);
        }
    }

    if (total_repl > 0) {
        res.changed = true;
        res.replacements = total_repl;
        res.source_utf8 = std::move(out);
    }
    return res;
}

namespace {

int32_t rename_form_unit_in_statement(std::string_view stmt_utf8,
                                      std::string_view form_name,
                                      std::string_view old_unit_name,
                                      std::string_view new_unit_name,
                                      bool allow_bare,
                                      bool unit_shadowed,
                                      bool form_shadowed,
                                      std::string& out_stmt) {
    out_stmt.clear();
    if (old_unit_name.empty() || new_unit_name.empty() || old_unit_name == new_unit_name ||
        !contains_icase(stmt_utf8, old_unit_name)) {
        out_stmt.assign(stmt_utf8);
        return 0;
    }

    int32_t count = 0;
    out_stmt.reserve(stmt_utf8.size() + 16);
    size_t copy_from = 0;
    size_t pos = 0;

    while (pos < stmt_utf8.size()) {
        const char c = stmt_utf8[pos];
        if (c == '\'') break;
        if (c == '"') {
            ++pos;
            while (pos < stmt_utf8.size() && stmt_utf8[pos] != '"') ++pos;
            if (pos < stmt_utf8.size()) ++pos;
            continue;
        }
        if (pos + 3 <= stmt_utf8.size() && stmt_utf8.substr(pos, 3) == "“") {
            pos += 3;
            while (pos < stmt_utf8.size()) {
                if (pos + 3 <= stmt_utf8.size() && stmt_utf8.substr(pos, 3) == "”") {
                    pos += 3;
                    break;
                }
                ++pos;
            }
            continue;
        }

        size_t next_pos = pos;
        const uint32_t cp = decode_utf8(stmt_utf8, next_pos);
        if (!is_eyuyan_ident_cp(cp)) {
            pos = next_pos;
            continue;
        }

        const size_t tok_start = pos;
        pos = next_pos;
        while (pos < stmt_utf8.size()) {
            size_t probe = pos;
            const uint32_t ncp = decode_utf8(stmt_utf8, probe);
            if (!is_eyuyan_ident_cp(ncp)) break;
            pos = probe;
        }
        const size_t tok_end = pos;
        const std::string_view tok = stmt_utf8.substr(tok_start, tok_end - tok_start);
        if (!rename_ident_equals(tok, old_unit_name)) continue;

        const PrevContext prev = analyze_prev_context(stmt_utf8, tok_start);
        const NextContext next = analyze_next_context(stmt_utf8, tok_end);
        if (next.before_scope_op || next.before_lparen) continue;

        bool should_replace = false;
        if (prev.after_dot) {
            should_replace = !prev.dot_prefix_chained && !form_name.empty() && !form_shadowed &&
                             rename_ident_equals(prev.dot_prefix, form_name);
        } else if (allow_bare && !unit_shadowed && !prev.after_hash && !prev.after_scope_op && !prev.after_amp) {
            should_replace = true;
        }

        if (should_replace) {
            out_stmt.append(stmt_utf8.substr(copy_from, tok_start - copy_from));
            out_stmt.append(new_unit_name);
            copy_from = tok_end;
            ++count;
        }
    }

    out_stmt.append(stmt_utf8.substr(copy_from));
    return count;
}

} // namespace

FormUnitRenameResult rename_form_unit_in_assembly_source(std::string_view source_utf8,
                                                         std::string_view form_name,
                                                         std::string_view old_unit_name,
                                                         std::string_view new_unit_name,
                                                         bool is_owner_form_assembly) {
    FormUnitRenameResult res;
    if (old_unit_name.empty() || new_unit_name.empty() || old_unit_name == new_unit_name) {
        return res;
    }
    if (!contains_icase(source_utf8, old_unit_name)) {
        return res;
    }
    if (!is_owner_form_assembly && (form_name.empty() || !contains_icase(source_utf8, form_name))) {
        return res;
    }

    const auto lines = split_line_slices(source_utf8);
    if (lines.empty()) return res;

    struct SubRange {
        size_t      start_line = 0;
        size_t      end_line = 0;
        std::string name;
        bool        unit_shadow = false;
        bool        form_shadow = false;
    };
    bool asm_unit_shadow = false;
    bool asm_form_shadow = false;
    std::vector<SubRange> subs;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::string_view ln = source_utf8.substr(lines[li].start, lines[li].content_end - lines[li].start);
        const std::string_view trimmed = trim_sv(ln);
        if (starts_with_directive_kw(trimmed, ".程序集变量")) {
            const std::string_view vname = decl_field_sv(ln, ".程序集变量", 0);
            if (!vname.empty()) {
                if (rename_ident_equals(vname, old_unit_name)) asm_unit_shadow = true;
                if (!form_name.empty() && rename_ident_equals(vname, form_name)) asm_form_shadow = true;
            }
        } else if (starts_with_directive_kw(trimmed, ".子程序")) {
            if (!subs.empty()) subs.back().end_line = li;
            SubRange sr;
            sr.start_line = li;
            sr.end_line = lines.size();
            sr.name = std::string(decl_field_sv(ln, ".子程序", 0));
            subs.push_back(std::move(sr));
        } else if (!subs.empty()) {
            std::string_view vname;
            if (starts_with_directive_kw(trimmed, ".参数")) {
                vname = decl_field_sv(ln, ".参数", 0);
            } else if (starts_with_directive_kw(trimmed, ".局部变量")) {
                vname = decl_field_sv(ln, ".局部变量", 0);
            }
            if (!vname.empty()) {
                if (rename_ident_equals(vname, old_unit_name)) subs.back().unit_shadow = true;
                if (!form_name.empty() && rename_ident_equals(vname, form_name)) subs.back().form_shadow = true;
            }
        }
    }

    auto sub_name_exists = [&](std::string_view candidate, size_t skip_sub_idx) noexcept {
        for (size_t i = 0; i < subs.size(); ++i) {
            if (i == skip_sub_idx) continue;
            if (rename_ident_equals(subs[i].name, candidate)) return true;
        }
        return false;
    };

    std::vector<int> line_sub_idx(lines.size(), -1);
    for (size_t si = 0; si < subs.size(); ++si) {
        for (size_t li = subs[si].start_line; li < subs[si].end_line; ++li) {
            line_sub_idx[li] = static_cast<int>(si);
        }
    }

    const std::string old_event_prefix = "_" + std::string(old_unit_name) + "_";
    const std::string new_event_prefix = "_" + std::string(new_unit_name) + "_";

    std::string out;
    out.reserve(source_utf8.size() + 64);
    std::string replaced_line;

    for (size_t li = 0; li < lines.size(); ++li) {
        const auto& sl = lines[li];
        const std::string_view ln = source_utf8.substr(sl.start, sl.content_end - sl.start);
        const std::string_view eol = source_utf8.substr(sl.content_end, sl.eol_end - sl.content_end);
        const std::string_view trimmed = trim_sv(ln);
        const int si = line_sub_idx[li];

        // 1. 所属窗口程序集内的组件事件子程序声明：.子程序 _旧名_<事件名> -> .子程序 _新名_<事件名>
        if (is_owner_form_assembly && si >= 0 && li == subs[static_cast<size_t>(si)].start_line &&
            starts_with_directive_kw(trimmed, ".子程序")) {
            size_t s = 0, e = 0;
            if (find_decl_field_range(ln, ".子程序", 0, s, e) && e > s) {
                const std::string_view cur_sub = ln.substr(s, e - s);
                if (cur_sub.size() > old_event_prefix.size() &&
                    rename_ident_equals(cur_sub.substr(0, old_event_prefix.size()), old_event_prefix)) {
                    const std::string_view ev_suffix = cur_sub.substr(old_event_prefix.size());
                    const std::string target_sub = new_event_prefix + std::string(ev_suffix);
                    if (!sub_name_exists(target_sub, static_cast<size_t>(si))) {
                        out.append(ln.substr(0, s));
                        out.append(target_sub);
                        out.append(ln.substr(e));
                        out.append(eol);
                        res.renamed_handlers.emplace_back(std::string(cur_sub), target_sub);
                        ++res.event_handlers_renamed;
                        continue;
                    }
                }
            }
            out.append(ln);
            out.append(eol);
            continue;
        }

        if (si < 0 || trimmed.empty()) {
            out.append(ln);
            out.append(eol);
            continue;
        }

        const SubRange& sub = subs[static_cast<size_t>(si)];
        const bool unit_shadowed = asm_unit_shadow || sub.unit_shadow;
        const bool form_shadowed = asm_form_shadow || sub.form_shadow;

        if (is_dot_directive_line(ln)) {
            const size_t expr_off = flow_expr_start_offset(ln);
            if (expr_off != std::string_view::npos && expr_off < ln.size()) {
                const int32_t n = rename_form_unit_in_statement(
                    ln.substr(expr_off), form_name, old_unit_name, new_unit_name,
                    is_owner_form_assembly, unit_shadowed, form_shadowed, replaced_line);
                if (n > 0) {
                    out.append(ln.substr(0, expr_off));
                    out.append(replaced_line);
                    out.append(eol);
                    res.ref_replacements += n;
                    continue;
                }
            }
            out.append(ln);
            out.append(eol);
            continue;
        }

        const int32_t n = rename_form_unit_in_statement(
            ln, form_name, old_unit_name, new_unit_name,
            is_owner_form_assembly, unit_shadowed, form_shadowed, replaced_line);
        if (n > 0) {
            out.append(replaced_line);
            out.append(eol);
            res.ref_replacements += n;
        } else {
            out.append(ln);
            out.append(eol);
        }
    }

    if (res.event_handlers_renamed > 0 || res.ref_replacements > 0) {
        res.changed = true;
        res.source_utf8 = std::move(out);
        // 同步更新本程序集内对已改名事件子程序的直接调用（如 _按钮111_被单击 () / &_按钮111_被单击）
        for (const auto& [old_h, new_h] : res.renamed_handlers) {
            SymbolRenameRequest sreq;
            sreq.kind = SymbolRenameKind::Subroutine;
            sreq.old_name = old_h;
            sreq.new_name = new_h;
            const auto sr = rename_symbol_in_assembly_source(res.source_utf8, sreq, true);
            if (sr.changed && sr.replacements > 0) {
                res.source_utf8 = sr.source_utf8;
                res.ref_replacements += sr.replacements;
            }
        }
    }
    return res;
}

} // namespace easycore_ide::core
