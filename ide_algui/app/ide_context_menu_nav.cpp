#include "ide_context_menu_internal.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

namespace easycore_ide {

ExtractedJumpSymbol extract_symbol_context_for_jump(std::string_view line, int32_t byte_pos,
                                                    bool strict_hit) {
    ExtractedJumpSymbol out{};
    if (line.empty()) return out;
    auto is_delim = [](std::string_view s, size_t pos, size_t& step) -> bool {
        const unsigned char c = static_cast<unsigned char>(s[pos]);
        step = 1;
        if (c <= 0x20 || c == '(' || c == ')' || c == '[' || c == ']' || c == ',' ||
            c == '=' || c == '+' || c == '-' || c == '*' || c == '/' || c == '\\' ||
            c == '<' || c == '>' || c == '.' || c == '"' || c == '\'' || c == ':' ||
            c == ';' || c == '%' || c == '&' || c == '|' || c == '#' || c == '?') {
            return true;
        }
        if (c >= 0xE0 && pos + 2 < s.size()) {
            const std::string_view u = s.substr(pos, 3);
            if (u == "（" || u == "）" || u == "，" || u == "＝" || u == "＋" ||
                u == "－" || u == "×" || u == "÷" || u == "＜" || u == "＞" ||
                u == "≤" || u == "≥" || u == "≠" || u == "≈" || u == "“" || u == "”" || u == "’") {
                step = 3;
                return true;
            }
        }
        return false;
    };
    auto utf8_prev = [&](size_t pos) -> size_t {
        if (pos == 0) return 0;
        --pos;
        while (pos > 0 && (static_cast<unsigned char>(line[pos]) & 0xC0u) == 0x80u) --pos;
        return pos;
    };
    auto utf8_next = [&](size_t pos) -> size_t {
        if (pos >= line.size()) return line.size();
        const unsigned char c = static_cast<unsigned char>(line[pos]);
        size_t step = 1;
        if ((c & 0xE0u) == 0xC0u) step = 2;
        else if ((c & 0xF0u) == 0xE0u) step = 3;
        else if ((c & 0xF8u) == 0xF0u) step = 4;
        return std::min(line.size(), pos + step);
    };

    size_t p = (byte_pos >= 0 && static_cast<size_t>(byte_pos) <= line.size())
                   ? static_cast<size_t>(byte_pos)
                   : 0u;
    size_t st = 1;

    // 悬停/Ctrl+点击精确命中：若光标落在字符串字面量或行尾注释 ' 之后，则不触发符号跳转
    if (strict_hit) {
        bool in_cn_str = false;
        bool in_ascii_str = false;
        size_t scan = 0;
        while (scan < p && scan < line.size()) {
            if (!in_ascii_str && scan + 2 < line.size()) {
                const std::string_view u = line.substr(scan, 3);
                if (!in_cn_str && u == "“") { in_cn_str = true; scan += 3; continue; }
                if (in_cn_str && u == "”")  { in_cn_str = false; scan += 3; continue; }
            }
            if (!in_cn_str && line[scan] == '"') {
                in_ascii_str = !in_ascii_str;
                ++scan;
                continue;
            }
            if (!in_cn_str && !in_ascii_str && line[scan] == '\'') {
                return out; // 位于注释区
            }
            scan = utf8_next(scan);
        }
        if (in_cn_str || in_ascii_str) return out;
    }

    // 若落在前缀 '#' 或 '&' 上，向右滑到紧随的标识符上
    if (p < line.size() && (line[p] == '#' || line[p] == '&') && p + 1 < line.size() &&
        !is_delim(line, p + 1, st)) {
        ++p;
    }
    if (p == line.size() || is_delim(line, p, st)) {
        if (p > 0) {
            const size_t prev = utf8_prev(p);
            if (!is_delim(line, prev, st)) p = prev;
        }
    }
    if (p >= line.size() || is_delim(line, p, st)) {
        if (strict_hit) return out;
        // 键盘命令未落在具体词上：扫描该行首个标识符
        p = 0;
        while (p < line.size()) {
            if (!is_delim(line, p, st)) break;
            p += st;
        }
        if (p >= line.size()) return out;
    }

    size_t beg = p;
    while (beg > 0) {
        const size_t prev = utf8_prev(beg);
        if (is_delim(line, prev, st)) break;
        beg = prev;
    }
    size_t end = p;
    while (end < line.size()) {
        if (is_delim(line, end, st)) break;
        end = utf8_next(end);
    }
    if (end <= beg) return out;

    // Treat the two halves of a qualified call as one navigation target.
    if (beg >= 2 && line.substr(beg - 2, 2) == "::") {
        beg -= 2;
        while (beg > 0) {
            const size_t prev = utf8_prev(beg);
            if (is_delim(line, prev, st)) break;
            beg = prev;
        }
    } else if (line.substr(end).starts_with("::")) {
        end += 2;
        while (end < line.size() && !is_delim(line, end, st)) end = utf8_next(end);
    }

    out.bare.assign(line.substr(beg, end - beg));
    // 纯数字字面量不作为符号跳转
    bool all_digits = true;
    for (unsigned char ch : out.bare) {
        if (!(ch >= '0' && ch <= '9')) { all_digits = false; break; }
    }
    if (all_digits) {
        out.bare.clear();
        return out;
    }

    if (beg > 0 && line[beg - 1] == '#') {
        out.is_const_ref = true;
        out.display = "#" + out.bare;
    } else if (beg > 0 && line[beg - 1] == '&') {
        out.is_addr_of = true;
        out.display = "&" + out.bare;
    } else {
        out.display = out.bare;
        // 检查左侧是否存在点号限定符 (lhs.rhs 或 lhs[i].rhs)
        size_t q = beg;
        while (q > 0 && (line[q - 1] == ' ' || line[q - 1] == '\t')) --q;
        if (q > 0 && line[q - 1] == '.') {
            --q;
            while (q > 0 && (line[q - 1] == ' ' || line[q - 1] == '\t')) --q;
            while (q > 0 && line[q - 1] == ']') {
                int depth = 0;
                while (q > 0) {
                    --q;
                    if (line[q] == ']') ++depth;
                    else if (line[q] == '[') {
                        --depth;
                        if (depth == 0) break;
                    }
                }
                while (q > 0 && (line[q - 1] == ' ' || line[q - 1] == '\t')) --q;
            }
            if (q > 0) {
                const size_t q_end = q;
                size_t q_beg = q;
                while (q_beg > 0) {
                    const size_t prev = utf8_prev(q_beg);
                    if (is_delim(line, prev, st)) break;
                    q_beg = prev;
                }
                if (q_end > q_beg) {
                    out.qualifier.assign(line.substr(q_beg, q_end - q_beg));
                    out.display = out.qualifier + "." + out.bare;
                }
            }
        }
    }
    return out;
}


std::string extract_symbol_token_for_jump(std::string_view line, int32_t caret_byte) {
    const auto sym = extract_symbol_context_for_jump(line, caret_byte, /*strict_hit=*/false);
    return sym.is_const_ref ? ("#" + sym.bare) : sym.bare;
}


bool is_type_ref_decl_col(int32_t dk, int32_t col) noexcept {
    if (col != 1) return false;
    switch (dk) {
        case ALGUI_CODE_DECL_CLASS:
        case ALGUI_CODE_DECL_ASSEMBLY_VAR:
        case ALGUI_CODE_DECL_SUB:
        case ALGUI_CODE_DECL_PARAM:
        case ALGUI_CODE_DECL_LOCAL:
        case ALGUI_CODE_DECL_GLOBAL:
        case ALGUI_CODE_DECL_MEMBER:
        case ALGUI_CODE_DECL_DLL_CMD:
        case ALGUI_CODE_DECL_DLL_PARAM:
            return true;
        default:
            return false;
    }
}


ResolvedDefTarget resolve_definition_target(const IdeApp& app, alg_widget ce,
                                            int32_t row, int32_t col,
                                            int32_t explicit_byte, bool probe_only,
                                            bool strict_click) {
    ResolvedDefTarget res{};
    if (!ce || row < 0) return res;
    const int32_t eff_col = std::max(0, col);
    int32_t ar = -1, ac = -1;
    const char* raw_text = nullptr;
    int32_t caret_b = explicit_byte;
    if (algui_code_editor_active_cell(ce, &ar, &ac) && ar == row && ac == eff_col) {
        // 跳转后焦点可能在另一个标签页，只读取来源编辑器自己的输入框。
        raw_text = algui_code_editor_active_text(ce);
        if (caret_b < 0) caret_b = algui_code_editor_active_caret_byte(ce);
    }
    if (!raw_text) raw_text = algui_code_editor_cell_text(ce, row, eff_col);
    if (!raw_text || !raw_text[0]) return res;

    const auto trim_ws = [](std::string_view sv) -> std::string_view {
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            sv.remove_suffix(1);
        return sv;
    };
    const auto same_name = [&](std::string_view a, std::string_view b) -> bool {
        const auto ta = trim_ws(a);
        const auto tb = trim_ws(b);
        return !ta.empty() && !tb.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(ta, tb);
    };

    const int32_t dk = algui_code_editor_row_decl_kind(ce, row);
    const bool strict_hit = probe_only || strict_click;

    ExtractedJumpSymbol sym{};
    bool type_ref_only = false;
    if (dk == ALGUI_CODE_DECL_NONE) {
        if (caret_b >= 0) {
            sym = extract_symbol_context_for_jump(raw_text, caret_b, /*strict_hit=*/true);
            if (sym.bare.empty() && !strict_hit) {
                sym = extract_symbol_context_for_jump(raw_text, caret_b, /*strict_hit=*/false);
            }
        } else {
            sym = extract_symbol_context_for_jump(raw_text, -1, strict_hit);
        }
    } else {
        if (is_type_ref_decl_col(dk, eff_col)) {
            type_ref_only = true;
            sym.bare.assign(trim_ws(raw_text));
            sym.display = sym.bare;
        } else if (!strict_hit) {
            sym.bare.assign(trim_ws(raw_text));
            sym.display = sym.bare;
        } else {
            return res; // Ctrl+悬停在声明名/备注/勾选列上不触发自跳转
        }
    }
    if (sym.bare.empty()) return res;

    const auto& preview = app.preview_conditions;
    const auto& raw = app.project_doc.raw;
    const auto enabled = [&](const auto& decl) {
        if (!preview.IncludesRemark(decl.remark)) return false;
        for (const auto& a : raw.extendedAttributes.entries) {
            if (a.targetId != decl.id || !eobjparse::sections::IsEnableCondition(a.name)) continue;
            if (!preview.Evaluate(a.value).value_or(false)) return false;
        }
        return true;
    };
    const auto live_page = [&](std::string_view key) -> alg_widget {
        for (const auto& tab : app.doc_list)
            if (tab.editor && tab.key == key) return tab.editor;
        return 0;
    };
    const auto inactive = [](alg_widget ed, int32_t r) {
        return (algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_INACTIVE) != 0;
    };
    const auto ambiguous = [&] {
        ResolvedDefTarget conflict;
        conflict.status_label = "当前目标有多个同名实现同时启用，请检查启用条件 · " + sym.display;
        return conflict;
    };
    bool conflict = false;
    bool excluded = false;
    const int32_t rc = algui_code_editor_row_count(ce);
    auto find_enclosing_sub = [&]() -> int32_t {
        for (int32_t r = row; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ce, r) == ALGUI_CODE_DECL_SUB) return r;
        }
        return -1;
    };
    auto find_in_current_sub = [&](const std::string& name, std::string* out_type) -> int32_t {
        const int32_t sub_r = find_enclosing_sub();
        if (sub_r < 0) return -1;
        for (int32_t r = sub_r + 1; r < rc; ++r) {
            const int32_t rdk = algui_code_editor_row_decl_kind(ce, r);
            if (rdk == ALGUI_CODE_DECL_SUB) break;
            if (rdk == ALGUI_CODE_DECL_PARAM || rdk == ALGUI_CODE_DECL_LOCAL) {
                const char* c0 = algui_code_editor_cell_text(ce, r, 0);
                if (c0 && same_name(name, c0)) {
                    if (inactive(ce, r)) { excluded = true; continue; }
                    if (out_type) {
                        const char* c1 = algui_code_editor_cell_text(ce, r, 1);
                        *out_type = c1 ? std::string(trim_ws(c1)) : "";
                    }
                    return r;
                }
            }
        }
        return -1;
    };
    auto find_decl_in_editor = [&](alg_widget ed, const std::string& name,
                                   bool const_only, bool sub_only,
                                   bool skip_sub_locals, std::string* out_type) -> int32_t {
        if (!ed || name.empty()) return -1;
        const int32_t erc = algui_code_editor_row_count(ed);
        int32_t match = -1;
        for (int32_t r = 0; r < erc; ++r) {
            const int32_t rdk = algui_code_editor_row_decl_kind(ed, r);
            if (rdk == ALGUI_CODE_DECL_NONE || rdk == ALGUI_CODE_DECL_ATTRIBUTE ||
                rdk == ALGUI_CODE_DECL_DLL_LIB || rdk == ALGUI_CODE_DECL_DLL_API ||
                rdk == ALGUI_CODE_DECL_DLL_PARAM) continue;
            if (const_only && rdk != ALGUI_CODE_DECL_CONSTANT && rdk != ALGUI_CODE_DECL_RESOURCE) continue;
            if (sub_only && rdk != ALGUI_CODE_DECL_SUB) continue;
            if (skip_sub_locals && (rdk == ALGUI_CODE_DECL_PARAM || rdk == ALGUI_CODE_DECL_LOCAL)) continue;
            const char* c0 = algui_code_editor_cell_text(ed, r, 0);
            if (c0 && same_name(name, c0)) {
                if (inactive(ed, r)) { excluded = true; continue; }
                if (match >= 0) { conflict = true; return -1; }
                if (out_type) {
                    const char* c1 = algui_code_editor_cell_text(ed, r, 1);
                    *out_type = c1 ? std::string(trim_ws(c1)) : "";
                }
                if (rdk != ALGUI_CODE_DECL_SUB && rdk != ALGUI_CODE_DECL_DLL_CMD) return r;
                match = r;
            }
        }
        return match;
    };
    auto resolve_type_name_from_id = [&](uint32_t type_id) -> std::string {
        if (!app.has_loaded_project || type_id == 0) return {};
        const auto& prog = app.project_doc.raw.program;
        for (const auto& dt : prog.dataTypes) {
            if (dt.id == type_id) return dt.name;
        }
        if (const auto* a = prog.FindAssembly(type_id)) return a->name;
        for (const auto& f : app.project_doc.raw.resource.forms) {
            if (f.id == type_id) return f.name;
        }
        return {};
    };

    // 0) 声明行类型/基类列跳转（自定义数据类型 / 类模块 / 窗体）
    if (type_ref_only) {
        // 优先查找已打开的“自定义数据类型”页（覆盖尚未提交到 Project 的新建类型）
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].kind != DocTabInfo::Kind::Code || !app.doc_list[i].editor) continue;
            if (app.doc_list[i].key == "code:datatypes") {
                const int32_t tr = find_decl_in_editor(app.doc_list[i].editor, sym.bare, false, false, true, nullptr);
                if (tr >= 0 && !(app.doc_list[i].editor == ce && tr == row)) {
                    res.kind = ResolvedDefTarget::Kind::OpenCodeTabRow;
                    res.tab_index = static_cast<int32_t>(i);
                    res.row = tr;
                    res.status_label = "已跳转到数据类型: " + sym.display;
                    return res;
                }
            }
        }
        if (app.has_loaded_project) {
            const auto& prog = app.project_doc.raw.program;
            for (const auto& dt : prog.dataTypes) {
                if (same_name(dt.name, sym.bare) && enabled(dt)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = "code:datatypes";
                    res.target_decl_name = dt.name;
                    res.status_label = "已跳转到数据类型: " + sym.display;
                    return res;
                }
            }
            for (size_t ai = 0; ai < prog.assemblies.size(); ++ai) {
                const auto& a = prog.assemblies[ai];
                if (a.IsClass() && !(a.classFlags & 2u) && same_name(a.name, sym.bare) && enabled(a)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = (ai == 0) ? "code:main" : ("code:asm:" + std::to_string(ai));
                    res.asm_index = static_cast<int32_t>(ai);
                    res.target_decl_name = a.name;
                    res.status_label = "已跳转到类模块: " + sym.display;
                    return res;
                }
            }
            const auto& forms = app.project_doc.raw.resource.forms;
            for (size_t fi = 0; fi < forms.size(); ++fi) {
                if (!forms[fi].name.empty() && same_name(forms[fi].name, sym.bare)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectForm;
                    res.form_index = fi;
                    res.unit_name = forms[fi].name;
                    res.status_label = "已跳转到窗体: " + sym.display;
                    return res;
                }
            }
        }
        if (!probe_only) {
            if (const auto* tm = app.sdk_meta.find_type_by_name(sym.bare)) {
                res.kind = ResolvedDefTarget::Kind::SdkCommand;
                res.target_decl_name = tm->name;
                res.status_label = "[支持库数据类型] " + tm->name +
                    (tm->explain.empty() ? "" : (" — " + tm->explain));
                return res;
            }
        }
        return res;
    }

    const core::CallName call(sym.bare);
    if (!call.source.empty() && !call.name.empty()) {
        const auto& prog = raw.program;
        for (size_t ai = 0; ai < prog.assemblies.size(); ++ai) {
            const auto& owner = prog.assemblies[ai];
            if (!owner.IsOrdinary() || !eobjparse::text::CaseInsensitiveEqualUtf8(call.source, owner.name) ||
                !enabled(owner)) continue;
            const auto key = ai == 0 ? std::string("code:main") : "code:asm:" + std::to_string(ai);
            const auto source = live_page(key);
            bool matched = false;
            if (source) {
                matched = find_decl_in_editor(source, std::string(call.name), false, true, true, nullptr) >= 0;
                if (conflict) return ambiguous();
            } else for (const auto id : owner.members) {
                const auto* h = prog.FindHandler(id);
                if (!h || !h->IsPublic() || !eobjparse::text::CaseInsensitiveEqualUtf8(h->name, call.name)) continue;
                if (!enabled(*h)) { excluded = true; continue; }
                if (matched) return ambiguous();
                matched = true;
            }
            if (matched) {
                res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                res.tab_key = key;
                res.asm_index = static_cast<int32_t>(ai);
                res.target_decl_name = call.name;
                res.target_sub_only = true;
                res.status_label = "已跳转到子程序: " + sym.display;
                return res;
            }
        }
    }

    // 1) 点号成员/方法限定访问 (qualifier.bare)
    if (!sym.qualifier.empty() && app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        std::string qual_type;
        // 1a) 先查当前子程序参数/局部变量 -> 程序集变量 -> 全局变量，反推 qualifier 的类型名
        if (find_in_current_sub(sym.qualifier, &qual_type) < 0) {
            if (find_decl_in_editor(ce, sym.qualifier, false, false, true, &qual_type) < 0) {
                for (const auto& g : prog.globals) {
                    if (g.name == sym.qualifier && enabled(g)) {
                        qual_type = resolve_type_name_from_id(g.type);
                        break;
                    }
                }
            }
        }
        // 1b) 若 qualifier 直接是窗口名 -> 跳窗口内指定组件
        const auto& forms = app.project_doc.raw.resource.forms;
        for (size_t fi = 0; fi < forms.size(); ++fi) {
            if (forms[fi].name == sym.qualifier || (!qual_type.empty() && forms[fi].name == qual_type)) {
                for (const auto& u : forms[fi].units) {
                    if (u.name == sym.bare) {
                        res.kind = ResolvedDefTarget::Kind::ProjectForm;
                        res.form_index = fi;
                        res.unit_id = u.id;
                        res.unit_name = sym.bare;
                        res.status_label = "已跳转到窗体组件: " + sym.display;
                        return res;
                    }
                }
            }
        }
        // 1c) 若 qualifier 的类型（或自身名）是自定义数据类型 -> 跳到该数据类型的对应成员
        const std::string type_key = qual_type.empty() ? sym.qualifier : qual_type;
        for (const auto& dt : prog.dataTypes) {
            if (dt.name == type_key && enabled(dt)) {
                for (const auto& m : dt.memberList) {
                    if (m.name == sym.bare) {
                        res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                        res.tab_key = "code:datatypes";
                        res.parent_decl_name = dt.name;
                        res.target_decl_name = sym.bare;
                        res.status_label = "已跳转到数据类型成员: " + sym.display;
                        return res;
                    }
                }
            }
        }
        // 1d) 若 qualifier 的类型（或自身名）是类模块 / 程序集 -> 沿继承链查找成员方法/变量
        for (size_t ai = 0; ai < prog.assemblies.size(); ++ai) {
            if (prog.assemblies[ai].name != type_key) continue;
            uint32_t cur_aid = prog.assemblies[ai].id;
            for (int depth = 0; depth < 8 && cur_aid != 0 && cur_aid != 0xFFFFFFFFu; ++depth) {
                size_t cur_ai = prog.assemblies.size();
                for (size_t k = 0; k < prog.assemblies.size(); ++k) {
                    if (prog.assemblies[k].id == cur_aid) { cur_ai = k; break; }
                }
                if (cur_ai >= prog.assemblies.size()) break;
                const auto& ca = prog.assemblies[cur_ai];
                const std::string key = cur_ai == 0 ? "code:main" : "code:asm:" + std::to_string(cur_ai);
                bool method = false;
                if (const auto live = live_page(key)) {
                    if (inactive(live, 0)) break;
                    method = find_decl_in_editor(live, sym.bare, false, true, true, nullptr) >= 0;
                    if (conflict) return ambiguous();
                } else {
                    if (!enabled(ca)) break;
                    for (uint32_t mid : ca.members) {
                        const auto* h = prog.FindHandler(mid);
                        if (!h || h->name != sym.bare) continue;
                        if (!enabled(*h)) { excluded = true; continue; }
                        if (method) return ambiguous();
                        method = true;
                    }
                }
                if (method) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = key;
                    res.asm_index = static_cast<int32_t>(cur_ai);
                    res.target_decl_name = sym.bare;
                    res.target_sub_only = true;
                    res.status_label = "已跳转到类方法: " + sym.display;
                    return res;
                }
                for (const auto& v : ca.variableList) {
                    if (v.name == sym.bare && enabled(v)) {
                        res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                        res.tab_key = (cur_ai == 0) ? "code:main" : ("code:asm:" + std::to_string(cur_ai));
                        res.asm_index = static_cast<int32_t>(cur_ai);
                        res.target_decl_name = sym.bare;
                        res.status_label = "已跳转到类成员变量: " + sym.display;
                        return res;
                    }
                }
                cur_aid = ca.baseClass;
            }
        }
    }

    // 2) 当前子程序局部作用域优先（参数 / 局部变量），避免同名串跳到其他子程序
    if (!sym.is_const_ref && !sym.is_addr_of) {
        const int32_t local_r = find_in_current_sub(sym.bare, nullptr);
        if (local_r >= 0 && !(strict_hit && local_r == row)) {
            res.kind = ResolvedDefTarget::Kind::CurrentEditorRow;
            res.row = local_r;
            res.status_label = "已跳转到定义: " + sym.display + " (第 " + std::to_string(local_r + 1) + " 行)";
            return res;
        }
    }

    // 3) 当前代码页程序集级声明（程序集变量 / 子程序 / 常量 / 声明）
    {
        const int32_t cur_r = find_decl_in_editor(ce, sym.bare, sym.is_const_ref, sym.is_addr_of,
                                                  /*skip_sub_locals=*/true, nullptr);
        if (conflict) return ambiguous();
        if (cur_r >= 0 && !(strict_hit && cur_r == row)) {
            res.kind = ResolvedDefTarget::Kind::CurrentEditorRow;
            res.row = cur_r;
            res.status_label = "已跳转到定义: " + sym.display + " (第 " + std::to_string(cur_r + 1) + " 行)";
            return res;
        }
    }

    // 4) 常量与图片/声音资源引用 (#常量名 / #资源名) -> 已打开常量页/资源页或工程常量表/资源表
    if (sym.is_const_ref) {
        const core::CallName ckey(sym.bare);
        const std::string c_bare = ckey.name.empty() ? sym.bare : std::string(ckey.name);
        if (ckey.source.empty()) {
            for (size_t i = 0; i < app.doc_list.size(); ++i) {
                if ((app.doc_list[i].key == "code:constants" || app.doc_list[i].key == "code:resources") &&
                    app.doc_list[i].editor) {
                    const int32_t tr = find_decl_in_editor(app.doc_list[i].editor, c_bare, true, false, true, nullptr);
                    if (tr >= 0) {
                        res.kind = ResolvedDefTarget::Kind::OpenCodeTabRow;
                        res.tab_index = static_cast<int32_t>(i);
                        res.row = tr;
                        res.status_label = (app.doc_list[i].key == "code:resources"
                                                ? "已跳转到资源定义: "
                                                : "已跳转到常量定义: ") + sym.display;
                        return res;
                    }
                }
            }
            if (app.has_loaded_project) {
                for (const auto& c : app.project_doc.raw.resource.constants) {
                    if (c.hidden || !same_name(c.name, c_bare)) continue;
                    if (c.kind == edk::ids::ResourceKind::Constant) {
                        res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                        res.tab_key = "code:constants";
                        res.target_decl_name = c.name;
                        res.target_const_only = true;
                        res.status_label = "已跳转到常量定义: " + sym.display;
                        return res;
                    }
                    if (c.kind == edk::ids::ResourceKind::Picture || c.kind == edk::ids::ResourceKind::Sound) {
                        res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                        res.tab_key = "code:resources";
                        res.target_decl_name = c.name;
                        res.target_const_only = true;
                        res.status_label = "已跳转到资源定义: " + sym.display;
                        return res;
                    }
                }
            }
        }
    }

    // 5) 其他已打开代码页（跳过其他子程序的局部参数/变量）
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind != DocTabInfo::Kind::Code || !app.doc_list[i].editor) continue;
        if (app.doc_list[i].editor == ce) continue;
        const int32_t tr = find_decl_in_editor(app.doc_list[i].editor, sym.bare,
                                               sym.is_const_ref, sym.is_addr_of, true, nullptr);
        if (conflict) return ambiguous();
        if (tr >= 0) {
            res.kind = ResolvedDefTarget::Kind::OpenCodeTabRow;
            res.tab_index = static_cast<int32_t>(i);
            res.row = tr;
            res.status_label = "已跳转到定义: " + sym.display + " (" + app.doc_list[i].title + ")";
            return res;
        }
    }

    // 6) 未打开的工程程序集 / 全局变量 / 自定义数据类型 / DLL 命令 / 窗体与组件
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        for (size_t ai = 0; ai < prog.assemblies.size(); ++ai) {
            const auto& a = prog.assemblies[ai];
            if ((a.classFlags & 2u) != 0u) continue;
            if (live_page(ai == 0 ? "code:main" : "code:asm:" + std::to_string(ai)) || !enabled(a)) continue;
            bool hit = (!sym.is_addr_of && !sym.is_const_ref && same_name(a.name, sym.bare));
            bool hit_sub = false;
            std::string hit_name = a.name;
            if (!hit && !sym.is_const_ref) {
                for (uint32_t mid : a.members) {
                    if (const auto* h = prog.FindHandler(mid); h && same_name(h->name, sym.bare)) {
                        if (!enabled(*h)) { excluded = true; continue; }
                        if (hit_sub) return ambiguous();
                        hit = true;
                        hit_sub = true;
                        hit_name = h->name;
                    }
                }
            }
            if (!hit && !sym.is_addr_of && !sym.is_const_ref) {
                for (const auto& v : a.variableList) {
                    if (same_name(v.name, sym.bare) && enabled(v)) { hit = true; hit_name = v.name; break; }
                }
            }
            if (hit) {
                res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                res.tab_key = (ai == 0) ? "code:main" : ("code:asm:" + std::to_string(ai));
                res.asm_index = static_cast<int32_t>(ai);
                res.target_decl_name = hit_name;
                res.target_sub_only = hit_sub;
                res.status_label = "已跳转到工程定义: " + sym.display;
                return res;
            }
        }
        if (!sym.is_addr_of && !sym.is_const_ref) {
            for (const auto& g : prog.globals) {
                if (same_name(g.name, sym.bare) && !live_page("code:globals") && enabled(g)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = "code:globals";
                    res.target_decl_name = g.name;
                    res.status_label = "已跳转到全局变量: " + sym.display;
                    return res;
                }
            }
            for (const auto& dt : prog.dataTypes) {
                if (same_name(dt.name, sym.bare) && !live_page("code:datatypes") && enabled(dt)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = "code:datatypes";
                    res.target_decl_name = dt.name;
                    res.status_label = "已跳转到数据类型: " + sym.display;
                    return res;
                }
            }
            if (!live_page("code:dll")) {
                std::string found_name;
                for (const auto& d : prog.dllCommands) {
                    if (d.IsHidden() || !same_name(d.name, sym.bare)) continue;
                    if (!enabled(d)) { excluded = true; continue; }
                    if (!found_name.empty()) return ambiguous();
                    found_name = d.name;
                }
                if (!found_name.empty()) {
                    res.kind = ResolvedDefTarget::Kind::ProjectTabKey;
                    res.tab_key = "code:dll";
                    res.target_decl_name = found_name;
                    res.status_label = "已跳转到动态库命令: " + sym.display;
                    return res;
                }
            }
            const auto& forms = app.project_doc.raw.resource.forms;
            for (size_t fi = 0; fi < forms.size(); ++fi) {
                const auto& f = forms[fi];
                if (!f.name.empty() && same_name(f.name, sym.bare)) {
                    res.kind = ResolvedDefTarget::Kind::ProjectForm;
                    res.form_index = fi;
                    res.unit_name = f.name;
                    res.status_label = "已跳转到窗体/组件: " + sym.display;
                    return res;
                }
                for (const auto& u : f.units) {
                    if (!u.name.empty() && same_name(u.name, sym.bare)) {
                        res.kind = ResolvedDefTarget::Kind::ProjectForm;
                        res.form_index = fi;
                        res.unit_id = u.id;
                        res.unit_name = u.name;
                        res.status_label = "已跳转到窗体/组件: " + sym.display;
                        return res;
                    }
                }
            }
        }
    } else if (!sym.is_const_ref && !sym.is_addr_of &&
               app.fne_host.core_loaded() && !app.fne_host.live_units().empty()) {
        const auto& units = app.fne_host.live_units();
        for (size_t ui = 0; ui < units.size(); ++ui) {
            if (!units[ui].name.empty() && same_name(units[ui].name, sym.bare)) {
                res.kind = ResolvedDefTarget::Kind::DemoFormUnit;
                res.form_index = ui;
                res.unit_name = units[ui].name;
                res.status_label = "已跳转到窗体/组件: " + sym.display;
                return res;
            }
        }
    }

    if (excluded) {
        res.status_label = "当前目标未启用该定义 · " + sym.display;
        return res;
    }

    // 7) 支持库常量 / 支持库命令 / 易模块符号参考（仅键盘 Ctrl+B / 右键菜单触发，Ctrl+悬停不下划线外部库符号）
    if (!probe_only && sym.is_const_ref && sym.qualifier.empty()) {
        if (const auto* lc = app.sdk_meta.find_const(sym.bare)) {
            res.kind = ResolvedDefTarget::Kind::SdkCommand;
            res.target_decl_name = "#" + lc->name;
            const auto* lib = app.sdk_meta.find_library_info(lc->library_slot);
            std::string val;
            if (lc->const_type == static_cast<int16_t>(edk::abi::ConstType::Text)) val = "“" + lc->text_value + "”";
            else if (lc->const_type == static_cast<int16_t>(edk::abi::ConstType::Bool)) val = lc->num_value != 0.0 ? "真" : "假";
            else {
                char buf[64]{};
                std::snprintf(buf, sizeof(buf), "%.15g", lc->num_value);
                val = buf;
            }
            res.status_label = "[支持库常量] #" + lc->name + " = " + val +
                (lib && !lib->name.empty() ? ("（" + lib->name + "）") : "") +
                (lc->explain.empty() ? "" : (" — " + lc->explain));
            return res;
        }
        if (app.has_loaded_project) {
            for (const auto& c : app.project_doc.raw.resource.constants) {
                if (c.hidden && same_name(c.name, sym.bare)) {
                    res.kind = ResolvedDefTarget::Kind::SdkCommand;
                    res.target_decl_name = "#" + c.name;
                    res.status_label = "[易模块常量/资源] #" + c.name +
                        (c.remark.empty() ? "（定义于已引用的易模块中）" : (" — " + c.remark));
                    return res;
                }
            }
        }
    }
    if (!probe_only && !sym.is_const_ref && !sym.is_addr_of && sym.qualifier.empty()) {
        std::string diagnostic;
        const auto* cmd = app.sdk_meta.find_global_command(sym.bare, active_project_target_os(app), &diagnostic);
        if (diagnostic.empty()) for (const auto& mod : app.sdk_meta.module_commands()) {
            if (!eobjparse::text::CaseInsensitiveEqualUtf8(mod.name, call.name) ||
                (!call.source.empty() && !eobjparse::text::CaseInsensitiveEqualUtf8(mod.source, call.source))) continue;
            if (cmd || res.kind == ResolvedDefTarget::Kind::SdkCommand) return ambiguous();
            res.kind = ResolvedDefTarget::Kind::SdkCommand;
            res.target_decl_name = mod.source + "::" + mod.name;
            res.status_label = res.target_decl_name + " " + mod.signature + " " + mod.remark;
        }
        if (cmd) {
            res.kind = ResolvedDefTarget::Kind::SdkCommand;
            res.target_decl_name = sym.bare;
            return res;
        }
        if (!diagnostic.empty()) res.status_label = std::move(diagnostic);
    }

    return res;
}


bool probe_definition_at_row(const IdeApp& app, alg_widget ce, int32_t row, int32_t col,
                             int32_t explicit_byte) {
    const auto tgt = resolve_definition_target(app, ce, row, col, explicit_byte, /*probe_only=*/true, /*strict_click=*/true);
    return tgt.kind != ResolvedDefTarget::Kind::None;
}


bool jump_to_definition_at_row(IdeApp& app, alg_widget ce, int32_t row, int32_t col,
                               int32_t explicit_byte, bool strict_click) {
    if (!ce || row < 0) return false;
    const auto tgt = resolve_definition_target(app, ce, row, col, explicit_byte, /*probe_only=*/false, strict_click);
    if (tgt.kind == ResolvedDefTarget::Kind::None) {
        if (!strict_click) {
            sync_status_and_title(app, tgt.status_label.empty() ?
                "当前位置没有可跳转的符号定义" : tgt.status_label.c_str());
        }
        return false;
    }

    core::IdeNavLocation origin = capture_current_nav_location(app);
    if (!nav_location_is_form(origin)) {
        origin.row = row;
        origin.col = std::max(0, col);
    }

    auto same_cell = [](std::string_view target, const char* raw) -> bool {
        if (!raw) return false;
        std::string_view sv(raw);
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t' || sv.front() == '\r' || sv.front() == '\n'))
            sv.remove_prefix(1);
        while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t' || sv.back() == '\r' || sv.back() == '\n'))
            sv.remove_suffix(1);
        return !sv.empty() && eobjparse::text::CaseInsensitiveEqualUtf8(target, sv);
    };

    auto find_target_row = [&](alg_widget ed) -> int32_t {
        if (!ed || tgt.target_decl_name.empty()) return -1;
        const int32_t erc = algui_code_editor_row_count(ed);
        if (!tgt.parent_decl_name.empty()) {
            int32_t parent_r = -1;
            for (int32_t r = 0; r < erc; ++r) {
                if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_DATA_TYPE &&
                    !(algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_INACTIVE)) {
                    const char* c0 = algui_code_editor_cell_text(ed, r, 0);
                    if (same_cell(tgt.parent_decl_name, c0)) { parent_r = r; break; }
                }
            }
            if (parent_r >= 0) {
                for (int32_t r = parent_r + 1; r < erc; ++r) {
                    const int32_t rdk = algui_code_editor_row_decl_kind(ed, r);
                    if (rdk == ALGUI_CODE_DECL_DATA_TYPE) break;
                    if (rdk == ALGUI_CODE_DECL_MEMBER) {
                        const char* c0 = algui_code_editor_cell_text(ed, r, 0);
                        if (same_cell(tgt.target_decl_name, c0)) return r;
                    }
                }
            }
        }
        for (int32_t r = 0; r < erc; ++r) {
            const int32_t rdk = algui_code_editor_row_decl_kind(ed, r);
            if (rdk == ALGUI_CODE_DECL_NONE || rdk == ALGUI_CODE_DECL_ATTRIBUTE ||
                rdk == ALGUI_CODE_DECL_DLL_LIB || rdk == ALGUI_CODE_DECL_DLL_API ||
                rdk == ALGUI_CODE_DECL_DLL_PARAM ||
                (algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_INACTIVE)) continue;
            if (tgt.target_const_only && rdk != ALGUI_CODE_DECL_CONSTANT && rdk != ALGUI_CODE_DECL_RESOURCE) continue;
            if (tgt.target_sub_only && rdk != ALGUI_CODE_DECL_SUB) continue;
            if (rdk == ALGUI_CODE_DECL_PARAM || rdk == ALGUI_CODE_DECL_LOCAL) continue;
            const char* c0 = algui_code_editor_cell_text(ed, r, 0);
            if (same_cell(tgt.target_decl_name, c0)) return r;
        }
        return -1;
    };

    switch (tgt.kind) {
        case ResolvedDefTarget::Kind::CurrentEditorRow:
            if (tgt.row != row) app.nav_history.push_before_jump(origin);
            algui_code_editor_fold_all(ce, 0);
            algui_code_editor_scroll_to_row(ce, tgt.row);
            algui_code_editor_focus_cell(ce, tgt.row, 0, 0);
            alg_widget_set_focus(ce);
            sync_status_and_title(app, tgt.status_label.c_str());
            return true;

        case ResolvedDefTarget::Kind::OpenCodeTabRow:
            if (tgt.tab_index >= 0 && static_cast<size_t>(tgt.tab_index) < app.doc_list.size()) {
                app.nav_history.push_before_jump(origin);
                select_doc_tab(app, tgt.tab_index);
                if (alg_widget ed = app.doc_list[static_cast<size_t>(tgt.tab_index)].editor) {
                    algui_code_editor_fold_all(ed, 0);
                    algui_code_editor_scroll_to_row(ed, tgt.row);
                    algui_code_editor_focus_cell(ed, tgt.row, 0, 0);
                    alg_widget_set_focus(ed);
                }
                sync_status_and_title(app, tgt.status_label.c_str());
                return true;
            }
            return false;

        case ResolvedDefTarget::Kind::ProjectTabKey:
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, tgt.tab_key, tgt.asm_index);
            if (alg_widget aed = app.active_code_editor()) {
                const int32_t tr = find_target_row(aed);
                if (tr >= 0) {
                    algui_code_editor_fold_all(aed, 0);
                    algui_code_editor_scroll_to_row(aed, tr);
                    algui_code_editor_focus_cell(aed, tr, 0, 0);
                    alg_widget_set_focus(aed);
                    sync_status_and_title(app, tgt.status_label.c_str());
                    return true;
                }
            }
            sync_status_and_title(app, "当前目标没有可跳转的定义");
            return false;

        case ResolvedDefTarget::Kind::ProjectForm:
            app.nav_history.push_before_jump(origin);
            open_or_focus_form_tab(app, tgt.form_index);
            if (app.fne_host.core_loaded() && !app.fne_host.live_units().empty()) {
                const auto& units = app.fne_host.live_units();
                size_t target_u = 0;
                for (size_t ui = 0; ui < units.size(); ++ui) {
                    if ((tgt.unit_id != 0u && units[ui].id == tgt.unit_id) ||
                        (!tgt.unit_name.empty() && units[ui].name == tgt.unit_name)) {
                        target_u = ui;
                        break;
                    }
                }
                if (target_u > 0) select_designer_units(app, {target_u}, target_u);
                else select_designer_units(app, {}, 0);
            }
            sync_status_and_title(app, tgt.status_label.c_str());
            return true;

        case ResolvedDefTarget::Kind::DemoFormUnit:
            app.nav_history.push_before_jump(origin);
            select_doc_tab(app, 0);
            if (tgt.form_index > 0) select_designer_units(app, {tgt.form_index}, tgt.form_index);
            else select_designer_units(app, {}, 0);
            sync_status_and_title(app, tgt.status_label.c_str());
            return true;

        case ResolvedDefTarget::Kind::SdkCommand:
            if (!tgt.status_label.empty()) {
                show_ide_hint(app, tgt.status_label, true);
                return true;
            }
            if (const auto* cmd = app.sdk_meta.find_global_command(tgt.target_decl_name, active_project_target_os(app))) {
                const std::string info = format_lib_cmd_tree_detail(*cmd, app.sdk_meta, "支持库", "命令");
                log_out(app, ALG_CONSOLE_INFO, info);
                sync_status_and_title(app, info.c_str());
                return true;
            }
            return false;

        default:
            return false;
    }
}

} // namespace easycore_ide
