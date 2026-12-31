#include "ide_app.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_plugin_contributes.hpp"
#include <eobjparse/universal_controls.hpp>
#include <platform/ec_platform.h>

#include <filesystem>
#include <fstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace easycore_ide {

uint32_t resolve_resource_id_at_row(IdeApp& app, alg_widget ed, int32_t row);
void reload_open_resources_tab(IdeApp& app);

// 右键上下文菜单（原版 e.exe MENU 236 / 609 / 610 / 240）
void style_ide_popup_menu(alg_widget m, bool lt) {
    if (!m) return;
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BG,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_BORDER,
                                   lt ? alg_color{204, 204, 214, 255} : alg_color{68, 68, 68, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_TEXT,
                                   lt ? alg_color{30, 30, 36, 255} : alg_color{234, 234, 234, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_HOVER,
                                   lt ? alg_color{232, 228, 250, 255} : alg_color{59, 59, 64, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_DISABLED,
                                   lt ? alg_color{160, 160, 172, 255} : alg_color{118, 118, 124, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SHORTCUT,
                                   lt ? alg_color{116, 116, 128, 255} : alg_color{154, 154, 162, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_SEP,
                                   lt ? alg_color{224, 224, 232, 255} : alg_color{64, 64, 68, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_ARROW,
                                   lt ? alg_color{108, 108, 122, 255} : alg_color{176, 176, 184, 255});
    alg_widget_set_style_color_all(m, ALGUI_STYLE_MENU_CHECK,
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{138, 126, 224, 255});
}


alg_widget prepare_context_menu(IdeApp& app) {
    if (!app.window) return 0;
    if (!app.ctx_menu) {
        app.ctx_menu = alg_widget_create_ex(alg_window_root(app.window), ALGUI_CLASS_MENU, &kZeroRect);
        if (!app.ctx_menu) return 0;
        alg_widget_set_font_size(app.ctx_menu, 13.0f);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_ITEM_H, 22.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_SEP_H, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_LEFT_W, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(app.ctx_menu, ALGUI_STYLE_MENU_PAD, 4.0f, ALG_STYLE_ANY_STATE);
        app.popup_menus.push_back(app.ctx_menu);
        algui_menu_on_pick(app.ctx_menu, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto it = a.ctx_actions.find(id);
            if (it != a.ctx_actions.end() && it->second) {
                auto fn = std::move(it->second);
                a.ctx_actions.clear();
                fn();
            }
        }, &app);
    }
    algui_menu_close(app.ctx_menu);
    algui_menu_clear(app.ctx_menu);
    app.ctx_actions.clear();
    style_ide_popup_menu(app.ctx_menu, app.light_theme);
    return app.ctx_menu;
}


int32_t ctx_menu_add(IdeApp& app, int32_t parent_id, const char* label, const char* shortcut,
                     int32_t flags, std::function<void()> action) {
    if (!app.ctx_menu) return -1;
    const int32_t id = algui_menu_add_item(app.ctx_menu, parent_id, label, flags);
    if (id >= 0) {
        if (shortcut && shortcut[0]) algui_menu_set_item_shortcut(app.ctx_menu, id, shortcut);
        if ((flags & ALGUI_MENU_ITEM_DISABLED) == 0 && action) {
            app.ctx_actions[id] = std::move(action);
        }
    }
    return id;
}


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


std::string format_hover_tip_as_hint_doc(const core::HoverTipResult& res) {
    std::string out = "    ";
    if (!res.kind_tag.empty()) out += "[" + res.kind_tag + "] ";
    out += res.title;
    if (!res.signature.empty()) out += res.signature;
    if (!res.return_type.empty()) out += "  →  " + res.return_type;
    out += "\n";
    if (!res.meta_line.empty()) {
        out += "    " + res.meta_line + "\n";
    }
    if (!res.description.empty()) {
        out += "    说明：" + res.description + "\n";
    }
    return out;
}


bool show_context_help_at_cell(IdeApp& app, alg_widget ce, int32_t row, int32_t col, int32_t caret_b, bool activate_tab) {
    if (!ce || row < 0) return false;
    algui_code_active_param_info active_param{};
    active_param.struct_size = sizeof(active_param);
    const bool in_expanded_param =
        (algui_code_editor_active_param_info(ce, &active_param) != 0 &&
         active_param.row == row &&
         active_param.param_index >= 0 &&
         active_param.callee_utf8[0] != '\0' &&
         active_param.is_key == 0);
    const char* raw_text = nullptr;
    const bool expanded_value = in_expanded_param && active_param.label_hit == 0;
    if (expanded_value) {
        // 展开参数的实参值格：用值文本和值内光标解析符号（#常量/变量/命令等），不能用整条语句文本。
        raw_text = algui_code_editor_active_text(ce);
        const int32_t value_caret = algui_code_editor_active_caret_byte(ce);
        caret_b = value_caret >= 0 ? value_caret : 0;
    } else {
        if (caret_b < 0) caret_b = algui_code_editor_active_caret_byte(ce);
        {
            int32_t ar = -1, ac = -1;
            if (algui_code_editor_active_cell(ce, &ar, &ac) && ar == row && ac == std::max(0, col)) {
                if (alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0; fw && fw != ce) {
                    raw_text = alg_widget_get_text(fw);
                }
            }
        }
    }
    if (!raw_text) raw_text = algui_code_editor_cell_text(ce, row, std::max(0, col));
    const std::string line_str = raw_text ? std::string(raw_text) : std::string{};
    int32_t dk = algui_code_editor_row_decl_kind(ce, row);

    std::string token = (dk == ALGUI_CODE_DECL_NONE)
        ? extract_symbol_token_for_jump(line_str, caret_b)
        : line_str;
    while (!token.empty() && (token.front() == ' ' || token.front() == '\t')) token.erase(token.begin());
    while (!token.empty() && (token.back() == ' ' || token.back() == '\t')) token.pop_back();
    const bool is_const_ref = (!token.empty() && token[0] == '#');
    const std::string bare = is_const_ref ? token.substr(1) : token;

    // 同步调用跨平台 Hover 解析器，以精准识别成员链（如 按钮1.标题 / _启动窗口.移动）、局部变量与用户子程序
    const eobjparse::sections::Assembly* ed_asm = app.active_assembly();
    if (app.has_loaded_project) {
        for (const auto& d : app.doc_list) {
            if (d.editor == ce && d.asm_index >= 0 &&
                static_cast<size_t>(d.asm_index) < app.project_doc.raw.program.assemblies.size()) {
                ed_asm = &app.project_doc.raw.program.assemblies[static_cast<size_t>(d.asm_index)];
                break;
            }
        }
    }
    LiveEditorContext ctx;
    std::vector<std::string> extra_storage;
    std::vector<std::string_view> extra_views;
    detect_live_editor_context(ce, row, col, app.project_doc.raw, ed_asm, ctx);
    collect_live_extra_sources(app, ce, extra_storage, extra_views);

    // 点击展开参数行：参数名/前缀，以及普通实参值（非 #常量）都绘制当前参数的注释表；
    // 点击 #常量 引用（如 #喜报）仍走符号解析显示常量表。
    if (in_expanded_param && dk == ALGUI_CODE_DECL_NONE &&
        (active_param.label_hit != 0 || !is_const_ref)) {
        const std::string pname = active_param.meta.name_utf8[0] != '\0'
            ? std::string(active_param.meta.name_utf8)
            : ("参数" + std::to_string(active_param.param_index + 1));
        const std::string ptype = active_param.meta.type_utf8[0] != '\0'
            ? std::string(active_param.meta.type_utf8) : std::string("—");
        const std::string callee = active_param.callee_utf8[0] != '\0'
            ? std::string(active_param.callee_utf8) : std::string("—");
        const std::string pflags = active_param.meta.flags_utf8[0] != '\0'
            ? std::string(active_param.meta.flags_utf8) : std::string("—");
        const std::string premark = active_param.meta.remark_utf8[0] != '\0'
            ? std::string(active_param.meta.remark_utf8) : std::string("—");
        std::vector<std::pair<std::string, std::string>> pattrs;
        for (int32_t ai = 0; ai < active_param.meta.attr_count && ai < ALGUI_CODE_PARAM_ATTR_MAX; ++ai) {
            const char* an = active_param.meta.attrs[ai].name_utf8;
            const char* av = active_param.meta.attrs[ai].value_utf8;
            if ((an && an[0]) || (av && av[0])) {
                pattrs.emplace_back(an ? an : "", av ? av : "");
            }
        }
        const bool has_attrs = !pattrs.empty();
        // 修饰属性拆成独立列：只有参数实际带 参考/可空/数组 时才绘制该列，值打对勾。
        std::vector<std::string> flag_cols;
        {
            std::vector<std::string> tokens;
            const char* fl = active_param.meta.flags_utf8;
            std::string_view fs = fl ? std::string_view(fl) : std::string_view();
            size_t pos = 0;
            while (pos < fs.size()) {
                while (pos < fs.size() && (fs[pos] == ' ' || fs[pos] == '\t' ||
                       fs[pos] == ',' || fs.substr(pos).starts_with("，") ||
                       fs.substr(pos).starts_with("、") || fs[pos] == '/' ||
                       fs.substr(pos).starts_with("／") || fs[pos] == '|' ||
                       fs.substr(pos).starts_with("；") || fs[pos] == ';')) {
                    if (static_cast<unsigned char>(fs[pos]) < 0x80) ++pos;
                    else {
                        size_t adv = 1;
                        while (adv < 3 && pos + adv < fs.size() &&
                               (static_cast<unsigned char>(fs[pos + adv]) & 0xC0) == 0x80) ++adv;
                        pos += adv;
                    }
                }
                const size_t st = pos;
                while (pos < fs.size() && fs[pos] != ' ' && fs[pos] != '\t' &&
                       fs[pos] != ',' && !fs.substr(pos).starts_with("，") &&
                       !fs.substr(pos).starts_with("、") && fs[pos] != '/' &&
                       !fs.substr(pos).starts_with("／") && fs[pos] != '|' &&
                       !fs.substr(pos).starts_with("；") && fs[pos] != ';') {
                    if (static_cast<unsigned char>(fs[pos]) < 0x80) ++pos;
                    else {
                        size_t adv = 1;
                        while (adv < 3 && pos + adv < fs.size() &&
                               (static_cast<unsigned char>(fs[pos + adv]) & 0xC0) == 0x80) ++adv;
                        pos += adv;
                    }
                }
                if (pos > st) tokens.emplace_back(fs.substr(st, pos - st));
            }
            auto has_flag = [&](const char* name) {
                if (std::string_view(name) == "可空" && active_param.meta.optional) return true;
                for (const auto& t : tokens) if (t == name) return true;
                return false;
            };
            for (const char* f : {"参考", "可空", "数组"}) {
                if (has_flag(f)) flag_cols.emplace_back(f);
            }
        }
        const int base_cols = 3;
        const int flag_cols_n = static_cast<int>(flag_cols.size());
        const int ncols = base_cols + flag_cols_n + (has_attrs ? 2 : 0) + 1;
        core::HintTableDoc doc;
        doc.fixed_cols = ncols - 1;
        core::HintSeg seg;
        seg.weights.reserve(static_cast<size_t>(ncols));
        seg.weights.push_back(0.16f);
        seg.weights.push_back(0.13f);
        seg.weights.push_back(0.15f);
        for (int i = 0; i < flag_cols_n; ++i) seg.weights.push_back(0.08f);
        if (has_attrs) {
            seg.weights.push_back(0.13f);
            seg.weights.push_back(0.14f);
        }
        float used_w = 0.0f;
        for (float w : seg.weights) used_w += w;
        seg.weights.push_back(std::max(0.15f, 1.0f - used_w));
        seg.col_roles = {core::kHintRoleParam, core::kHintRoleType, core::kHintRoleCmd};
        for (int i = 0; i < flag_cols_n; ++i) seg.col_roles.push_back(core::kHintRoleVar);
        if (has_attrs) { seg.col_roles.push_back(core::kHintRoleVar); seg.col_roles.push_back(core::kHintRoleText); }
        seg.col_roles.push_back(core::kHintRoleNote);
        auto add_cell = [](std::string text, int32_t role) {
            core::HintCell c;
            c.text = std::move(text);
            c.span = 1;
            c.role = role;
            return c;
        };
        core::HintRow head;
        head.kind = 1;
        head.cells.push_back(add_cell("参数名称为", core::kHintRoleCmd));
        head.cells.push_back(add_cell("数据类型", core::kHintRoleCmd));
        head.cells.push_back(add_cell("所处语句", core::kHintRoleCmd));
        for (const auto& f : flag_cols) head.cells.push_back(add_cell(f, core::kHintRoleCmd));
        if (has_attrs) {
            head.cells.push_back(add_cell("属性名", core::kHintRoleCmd));
            head.cells.push_back(add_cell("属性值", core::kHintRoleCmd));
        }
        head.cells.push_back(add_cell("注释", core::kHintRoleCmd));
        seg.rows.push_back(std::move(head));
        core::HintRow data;
        data.kind = 0;
        data.cells.push_back(add_cell(pname, core::kHintRoleParam));
        data.cells.push_back(add_cell(ptype, core::kHintRoleType));
        data.cells.push_back(add_cell(callee, core::kHintRoleCmd));
        for (int i = 0; i < flag_cols_n; ++i) data.cells.push_back(add_cell("✓", core::kHintRoleVar));
        if (has_attrs) {
            data.cells.push_back(add_cell(pattrs[0].first, core::kHintRoleVar));
            data.cells.push_back(add_cell(pattrs[0].second, core::kHintRoleText));
        }
        data.cells.push_back(add_cell(premark, core::kHintRoleNote));
        seg.rows.push_back(std::move(data));
        for (size_t ai = 1; ai < pattrs.size(); ++ai) {
            core::HintRow extra;
            extra.kind = 0;
            extra.cells.push_back(add_cell("", core::kHintRoleParam));
            extra.cells.push_back(add_cell("", core::kHintRoleType));
            extra.cells.push_back(add_cell("", core::kHintRoleCmd));
            for (int i = 0; i < flag_cols_n; ++i) extra.cells.push_back(add_cell("", core::kHintRoleVar));
            extra.cells.push_back(add_cell(pattrs[ai].first, core::kHintRoleVar));
            extra.cells.push_back(add_cell(pattrs[ai].second, core::kHintRoleText));
            extra.cells.push_back(add_cell("", core::kHintRoleNote));
            seg.rows.push_back(std::move(extra));
        }
        doc.segs.push_back(std::move(seg));
        std::string full_text = "参数名称为“" + pname + "”，数据类型为“" + ptype +
                                "”，所处语句为“" + callee + "”，属性为“" + pflags +
                                "”，注释为“" + premark + "”。";
        if (has_attrs) {
            full_text += "扩展属性：";
            for (size_t ai = 0; ai < pattrs.size(); ++ai) {
                if (ai) full_text += "；";
                full_text += pattrs[ai].first + "=" + pattrs[ai].second;
            }
            full_text += "。";
        }
        app.dock_status_visible = true;
        show_ide_hint_doc(app, full_text, std::move(doc), activate_tab);
        return true;
    }

    core::HoverTipRequest hreq;
    hreq.project = app.has_loaded_project ? &app.project_doc.raw : nullptr;
    hreq.assembly = ed_asm;
    hreq.sdk = &app.sdk_meta;
    hreq.handler = ctx.handler;
    hreq.live_active_source = ctx.live_active_source;
    hreq.live_active_sub = ctx.live_active_sub;
    hreq.live_extra_sources = extra_views;
    hreq.decl_kind = static_cast<core::HoverDeclKind>(std::clamp<int32_t>(dk, 0, 16));
    hreq.column = std::max(0, col);
    // 采集声明行（子程序 + 参数 + 各自紧随的 .属性 续行）的多组「属性名/属性值」（列 3/4）
    auto collect_sub_attrs = [&](alg_widget ed, int32_t srow) {
        auto cell_sv = [&](int32_t r, int32_t c) -> std::string {
            const char* t = algui_code_editor_cell_text(ed, r, c);
            return t ? std::string(t) : std::string();
        };
        hreq.sub_attrs.clear();
        hreq.param_attr_names.clear();
        hreq.param_attr_values.clear();
        hreq.param_attrs_list.clear();
        {
            std::string an = cell_sv(srow, 3), av = cell_sv(srow, 4);
            if (!an.empty() || !av.empty()) hreq.sub_attrs.emplace_back(an, av);
        }
        int32_t cur_param = -1;
        for (int32_t r = srow + 1; r < srow + 200; ++r) {
            const int32_t k = algui_code_editor_row_decl_kind(ed, r);
            if (k == ALGUI_CODE_DECL_PARAM) {
                std::string an = cell_sv(r, 3), av = cell_sv(r, 4);
                hreq.param_attr_names.push_back(an);
                hreq.param_attr_values.push_back(av);
                std::vector<std::pair<std::string, std::string>> list;
                if (!an.empty() || !av.empty()) list.emplace_back(an, av);
                hreq.param_attrs_list.push_back(std::move(list));
                cur_param = static_cast<int32_t>(hreq.param_attrs_list.size()) - 1;
                continue;
            }
            if (k == ALGUI_CODE_DECL_ATTRIBUTE) {
                std::string an = cell_sv(r, 3), av = cell_sv(r, 4);
                if (an.empty() && av.empty()) continue;
                if (cur_param < 0) hreq.sub_attrs.emplace_back(an, av);
                else hreq.param_attrs_list[static_cast<size_t>(cur_param)].emplace_back(an, av);
                continue;
            }
            break;
        }
    };
    if (dk == ALGUI_CODE_DECL_NONE) {
        hreq.line_utf8 = line_str;
        size_t hb = caret_b >= 0 ? static_cast<size_t>(caret_b) : 0u;
        if (!line_str.empty() && hb >= line_str.size()) hb = line_str.size() - 1;
        hreq.hover_byte = hb;
    } else {
        for (int32_t c = 0; c < 8; ++c) {
            const char* ct = algui_code_editor_cell_text(ce, row, c);
            if (!ct) break;
            hreq.row_cells.emplace_back(ct);
        }
        if (dk == ALGUI_CODE_DECL_SUB) {
            collect_sub_attrs(ce, row);
        } else if (dk == ALGUI_CODE_DECL_PARAM) {
            // 参数行 + 其后的 .属性 续行：采集全部属性（列 3/4）
            auto cell_sv = [&](int32_t r, int32_t c) -> std::string {
                const char* t = algui_code_editor_cell_text(ce, r, c);
                return t ? std::string(t) : std::string();
            };
            std::vector<std::pair<std::string, std::string>> list;
            std::string an = cell_sv(row, 3), av = cell_sv(row, 4);
            hreq.param_attr_names.push_back(an);
            hreq.param_attr_values.push_back(av);
            if (!an.empty() || !av.empty()) list.emplace_back(an, av);
            for (int32_t r = row + 1; r < row + 200; ++r) {
                if (algui_code_editor_row_decl_kind(ce, r) != ALGUI_CODE_DECL_ATTRIBUTE) break;
                an = cell_sv(r, 3); av = cell_sv(r, 4);
                if (!an.empty() || !av.empty()) list.emplace_back(an, av);
            }
            hreq.param_attrs_list.push_back(std::move(list));
        }
    }
    core::HoverTipResult hres = core::resolve_ide_hover_tip(hreq);
    // 代码里引用用户子程序时：从已打开的编辑器里找到该子程序声明行，采集属性后重新生成表格
    if (dk == ALGUI_CODE_DECL_NONE && hres.active && hreq.sub_attrs.empty() && !hres.title.empty()) {
        const std::string want = hres.title;
        bool found = false;
        auto try_find = [&](alg_widget ed) {
            if (!ed || found) return;
            const int32_t rc = algui_code_editor_row_count(ed);
            for (int32_t r = 0; r < rc && r < 20000; ++r) {
                if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
                const char* nm = algui_code_editor_cell_text(ed, r, 0);
                if (nm && want == nm) {
                    collect_sub_attrs(ed, r);
                    found = true;
                    return;
                }
            }
        };
        try_find(ce);
        if (!found) {
            for (const auto& d : app.doc_list) {
                if (d.editor && d.editor != ce) { try_find(d.editor); if (found) break; }
            }
        }
        if (found && (!hreq.sub_attrs.empty() || !hreq.param_attrs_list.empty())) {
            hres = core::resolve_ide_hover_tip(hreq);
        }
    }

    // 命中支持库对象属性或方法时优先展开完整说明
    if (hres.active && hres.title.find('.') != std::string::npos) {
        const size_t dot = hres.title.rfind('.');
        const std::string_view owner_sv(hres.title.data(), dot);
        const std::string_view mem_sv(hres.title.data() + dot + 1, hres.title.size() - dot - 1);
        const core::SdkTypeMeta* owner_tm = app.sdk_meta.find_type_by_name(owner_sv);
        if (!owner_tm) {
            const std::string_view tag = "所属类型: ";
            if (const size_t pos = hres.meta_line.find(tag); pos != std::string::npos) {
                std::string_view tname = std::string_view(hres.meta_line).substr(pos + tag.size());
                if (const size_t sep = tname.find(" · "); sep != std::string_view::npos) {
                    tname = tname.substr(0, sep);
                }
                owner_tm = app.sdk_meta.find_type_by_name(tname);
            }
        }
        if (owner_tm) {
            if (const auto* prop = app.sdk_meta.find_property(owner_tm->type_id, mem_sv)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_property_hint(*owner_tm, *prop, app.sdk_meta),
                                  core::build_lib_property_table(*owner_tm, *prop, app.sdk_meta), activate_tab);
                return true;
            }
            if (const auto* mc = app.sdk_meta.find_method(owner_tm->type_id, mem_sv)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_command_hint(*mc, app.sdk_meta, owner_tm->name),
                                  core::build_lib_command_table(*mc, app.sdk_meta, owner_tm->name), activate_tab);
                return true;
            }
        }
    }

    // 2b) 库常量（#常量名）
    if (is_const_ref && !bare.empty()) {
        if (const auto* c = app.sdk_meta.find_const(bare)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                              core::build_lib_constant_table(*c), activate_tab);
            return true;
        }
        if (const auto* c = app.sdk_meta.find_const(token)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                              core::build_lib_constant_table(*c), activate_tab);
            return true;
        }
    }

    // 2c) 支持库命令完整调用格式与参数说明
    if (!bare.empty()) {
        if (const auto* cmd = app.sdk_meta.find_global_command(bare, active_project_target_os(app))) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_command_hint(*cmd, app.sdk_meta),
                              core::build_lib_command_table(*cmd, app.sdk_meta), activate_tab);
            return true;
        }
        if (const auto* dt = app.sdk_meta.find_type_by_name(bare)) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_datatype_hint(*dt, app.sdk_meta),
                              core::build_lib_datatype_table(*dt, app.sdk_meta), activate_tab);
            return true;
        }
        if (!is_const_ref) {
            if (const auto* c = app.sdk_meta.find_const(bare)) {
                app.dock_status_visible = true;
                show_ide_hint_doc(app, core::format_lib_constant_hint(*c),
                                  core::build_lib_constant_table(*c), activate_tab);
                return true;
            }
        }
    }

    // 2d) 工程用户符号（子程序 / 局部变量 / 程序集变量 / 全局变量 / 自定义类型 / DLL 命令 / 声明格）
    if (hres.active) {
        app.dock_status_visible = true;
        show_ide_hint_doc(app, format_hover_tip_as_hint_doc(hres), hres.table_doc, activate_tab);
        return true;
    }

    sync_status_and_title(app, "当前光标处无可用文档说明（可将光标置于支持库命令、常量、类型或自定义符号上按 F1）");
    return false;
}


bool show_context_help_cmd(IdeApp& app) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();

    // 1) 窗体设计器上下文：定位到左侧「支持库」树中的数据类型定义，并同步刷新底部「提示」文档表
    if (is_active_tab_form(app)) {
        uint32_t dt = 0u;
        std::string tname;
        const auto& units = designer_units(app);
        if (!units.empty()) {
            const size_t uidx = (app.selected_live_unit < units.size()) ? app.selected_live_unit : 0u;
            const auto& u = units[uidx];
            dt = u.data_type;
            tname = u.type_name;
            if (tname.empty() && uidx == 0u) tname = using_universal(app) ? "页面" : "窗口";
        } else {
            tname = using_universal(app) ? "页面" : "窗口";
        }
        if (locate_data_type_in_lib_tree(app, dt, tname)) {
            return true;
        }
        const core::SdkTypeMeta* tm = (dt != 0u) ? app.sdk_meta.find_type_by_id(dt) : nullptr;
        if (!tm && !tname.empty()) tm = app.sdk_meta.find_type_by_name(tname);
        if (tm) {
            app.dock_status_visible = true;
            show_ide_hint_doc(app, core::format_lib_datatype_hint(*tm, app.sdk_meta),
                              core::build_lib_datatype_table(*tm, app.sdk_meta), /*activate_tab=*/true);
            return true;
        }
        app.dock_status_visible = true;
        show_ide_hint(app,
            "    [窗口设计器] 快捷键指南：\n"
            "    Tab / Shift+Tab：按序切换子组件 · Enter / 双击：编辑默认事件 · F4：聚焦属性表\n"
            "    方向键：微调 1px · Ctrl+方向键：8px 步进 · Shift+方向键：调整尺寸 · Esc：返回主窗体\n",
            /*activate_tab=*/true);
        return true;
    }

    // 1.5) 焦点在支持库树：按选中节点的真实元数据重建提示表格（F1 在树上也生效）
    if (app.window && app.lib_tree && alg_window_focused_widget(app.window) == app.lib_tree) {
        const int32_t id = algui_tree_selected(app.lib_tree);
        if (id >= 0 && id < static_cast<int32_t>(app.lib_model.nodes.size())) {
            const auto& nd = app.lib_model.nodes[static_cast<size_t>(id)];
            if (!nd.detail_text.empty()) {
                core::HintTableDoc doc;
                if (build_lib_node_doc(app, nd, &doc)) {
                    show_ide_hint_doc(app, nd.detail_text, std::move(doc), /*activate_tab=*/true);
                } else {
                    show_ide_hint(app, nd.detail_text, /*activate_tab=*/true);
                }
                return true;
            }
        }
    }

    // 2) 代码编辑器上下文：按光标处成员链 / 库常量 / 支持库命令 / 数据类型 / 实时 QuickInfo 展示完整文档
    alg_widget ce = app.active_code_editor();
    if (!ce) return false;

    int32_t row = -1, col = 0;
    if (!algui_code_editor_active_cell(ce, &row, &col) || row < 0) {
        row = app.last_caret_row;
        col = std::max(0, app.last_caret_col);
    }
    if (row < 0) {
        sync_status_and_title(app, "当前光标处无可用文档说明（请将光标置于命令、常量、类型或符号上按 F1）");
        return false;
    }

    return show_context_help_at_cell(app, ce, row, col, algui_code_editor_active_caret_byte(ce));
}



bool open_code_tab_by_title_and_line(IdeApp& app, std::string_view title, int32_t one_based_line,
                                     bool push_nav, bool focus_editor) {
    if (title.empty()) return false;
    const core::IdeNavLocation origin = capture_current_nav_location(app);

    int32_t matched_tab = -1;
    std::string open_key;
    int32_t open_asm = -1;

    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        if (app.doc_list[i].kind == DocTabInfo::Kind::Code && app.doc_list[i].title == title) {
            matched_tab = static_cast<int32_t>(i);
            break;
        }
    }
    if (matched_tab < 0) {
        if (title == "全局变量表") open_key = "code:globals";
        else if (title == "常量表") open_key = "code:constants";
        else if (title == "自定义数据类型") open_key = "code:datatypes";
        else if (title == "动态库命令表" || title == "DLL 命令表" || title == "DLL命令表") open_key = "code:dll";
        else if (app.has_loaded_project) {
            const auto& asms = app.project_doc.raw.program.assemblies;
            for (size_t i = 0; i < asms.size(); ++i) {
                const std::string aname = asms[i].name.empty()
                    ? ("程序集" + std::to_string(i + 1)) : asms[i].name;
                if (aname == title) {
                    open_key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    open_asm = static_cast<int32_t>(i);
                    break;
                }
            }
        }
        if (open_key.empty() && title.rfind("窗口程序集", 0) == 0 && app.doc_list.size() > 1u &&
            app.doc_list[1].kind == DocTabInfo::Kind::Code) {
            matched_tab = 1;
        }
    }

    if (matched_tab < 0 && open_key.empty()) return false;
    if (push_nav) app.nav_history.push_before_jump(origin);

    if (matched_tab >= 0) {
        select_doc_tab(app, matched_tab);
    } else {
        open_doc_by_key(app, open_key, open_asm);
    }

    if (alg_widget ce = app.active_code_editor()) {
        algui_code_editor_fold_all(ce, 0);
        const int32_t rc = algui_code_editor_row_count(ce);
        if (one_based_line > 0 && rc > 0) {
            const int32_t target_r = std::clamp<int32_t>(one_based_line - 1, 0, rc - 1);
            algui_code_editor_scroll_to_row(ce, target_r);
            algui_code_editor_focus_cell(ce, target_r, 0, 0);
        }
        if (focus_editor) alg_widget_set_focus(ce);
        sync_statusbar_context_only(app);
        return true;
    }
    return false;
}


bool jump_to_error_diag(IdeApp& app, size_t visible_row, bool focus_editor) {
    if (visible_row >= app.visible_diag_indices.size()) return false;
    const size_t di = app.visible_diag_indices[visible_row];
    if (di >= app.build_diagnostics.size()) return false;
    const core::BuildDiagnostic diag = app.build_diagnostics[di];

    if (app.err_list) {
        const bool prev_sup = app.suppress_err_select_jump;
        app.suppress_err_select_jump = true;
        algui_list_view_set_selected(app.err_list, static_cast<int32_t>(visible_row));
        algui_list_view_scroll_to_row(app.err_list, static_cast<int32_t>(visible_row));
        app.suppress_err_select_jump = prev_sup;
    }

    const core::IdeNavLocation origin = capture_current_nav_location(app);
    bool jumped = false;

    auto finish_jump_on_active_tab = [&]() -> bool {
        const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        if (sel_tab < 0 || static_cast<size_t>(sel_tab) >= app.doc_list.size()) return false;
        const auto& tab = app.doc_list[static_cast<size_t>(sel_tab)];
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return false;
        const alg_widget ce = tab.editor;
        algui_code_editor_fold_all(ce, 0);
        int32_t target_r = resolve_diagnostic_editor_row(app, tab, diag);
        const int32_t rc = algui_code_editor_row_count(ce);
        if (target_r < 0 && diag.line > 0 && rc > 0) {
            target_r = std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
        }
        if (target_r >= 0 && target_r < rc) {
            algui_code_editor_scroll_to_row(ce, target_r);
            algui_code_editor_focus_cell(ce, target_r, 0, 0);
        }
        if (focus_editor) alg_widget_set_focus(ce);
        sync_statusbar_context_only(app);
        return true;
    };

    // 1) easycl 结构化定位（全局变量 / 数据类型成员 / DLL 参数 / 程序集变量 / 子程序 / 参数 / 局部变量 / 语句）
    using TK = core::BuildDiagTargetKind;
    if (app.has_loaded_project) {
        const auto& prog = app.project_doc.raw.program;
        if (diag.target_kind == TK::GlobalVariable) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:globals");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::DataType || diag.target_kind == TK::DataTypeMember) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:datatypes");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::DllParameter) {
            app.nav_history.push_before_jump(origin);
            open_doc_by_key(app, "code:dll");
            jumped = finish_jump_on_active_tab();
        } else if (diag.target_kind == TK::AssemblyVariable && diag.owner_id != 0) {
            for (size_t i = 0; i < prog.assemblies.size(); ++i) {
                if (prog.assemblies[i].id == diag.owner_id) {
                    app.nav_history.push_before_jump(origin);
                    const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    open_doc_by_key(app, key, static_cast<int32_t>(i));
                    jumped = finish_jump_on_active_tab();
                    break;
                }
            }
        } else if (diag.handler_id != 0) {
            if (const auto* h = prog.FindHandler(diag.handler_id)) {
                for (size_t i = 0; i < prog.assemblies.size(); ++i) {
                    if (prog.assemblies[i].id == h->assembly) {
                        app.nav_history.push_before_jump(origin);
                        const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                        open_doc_by_key(app, key, static_cast<int32_t>(i));
                        jumped = finish_jump_on_active_tab();
                        break;
                    }
                }
            }
        }
    }

    // 2) 代码页实时语法诊断按 file（标签名）+ 1 基行号精准跳转
    if (!jumped && !diag.file.empty()) {
        jumped = open_code_tab_by_title_and_line(app, diag.file, diag.line,
                                                 /*push_nav=*/true, focus_editor);
    }

    // 3) 兜底定位到主代码页对应行
    if (!jumped && app.doc_list.size() > 1u) {
        app.nav_history.push_before_jump(origin);
        select_doc_tab(app, 1);
        jumped = finish_jump_on_active_tab();
    }

    if (jumped) {
        // 仅错误列表跳转到的这一行显示错误/警告背景高亮，其余行只保留波浪线
        alg_widget active_ce = app.active_code_editor();
        int32_t focus_r = -1;
        if (active_ce) {
            for (const auto& tab : app.doc_list) {
                if (tab.kind != DocTabInfo::Kind::Code || tab.editor != active_ce) continue;
                focus_r = resolve_diagnostic_editor_row(app, tab, diag);
                const int32_t rc = algui_code_editor_row_count(active_ce);
                if (focus_r < 0 && diag.line > 0 && rc > 0) {
                    focus_r = std::clamp<int32_t>(diag.line - 1, 0, rc - 1);
                }
                if (focus_r >= rc) focus_r = rc > 0 ? rc - 1 : -1;
                break;
            }
        }
        for (const auto& tab : app.doc_list) {
            if (tab.kind == DocTabInfo::Kind::Code && tab.editor) {
                algui_code_editor_set_diag_focus(tab.editor, tab.editor == active_ce ? focus_r : -1);
            }
        }
        const std::string tag = diag.code.empty() ? "诊断" : diag.code;
        sync_status_and_title(app, ("已定位 [" + tag + "]: " + diag.message).c_str());
    }
    return jumped;
}


bool jump_adjacent_error_cmd(IdeApp& app, int32_t delta) {
    if (app.visible_diag_indices.empty()) {
        sync_status_and_title(app, app.build_diagnostics.empty()
            ? "错误列表为空"
            : "当前筛选条件下无可见诊断（可检查错误列表范围或筛选按钮）");
        return false;
    }
    const int32_t n = static_cast<int32_t>(app.visible_diag_indices.size());
    const int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
    int32_t next = 0;
    if (sel < 0 || sel >= n) {
        next = (delta >= 0) ? 0 : (n - 1);
    } else {
        next = (sel + (delta >= 0 ? 1 : -1) + n) % n;
    }
    return jump_to_error_diag(app, static_cast<size_t>(next));
}


std::string format_error_diag_line(const core::BuildDiagnostic& d) {
    const char* kstr = (d.kind == 0) ? "错误" : (d.kind == 1 ? "警告" : "消息");
    std::string out = std::string("[") + kstr + "] ";
    if (!d.code.empty()) out += d.code + ": ";
    out += d.message;
    if (!d.file.empty()) {
        out += " (" + d.file;
        if (d.line > 0) out += ":" + std::to_string(d.line);
        out += ")";
    }
    return out;
}


bool copy_selected_error_diag_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.visible_diag_indices.empty()) {
        sync_status_and_title(app, "错误列表没有可复制的条目");
        return false;
    }
    std::string out;
    if (copy_all) {
        for (size_t idx : app.visible_diag_indices) {
            if (idx >= app.build_diagnostics.size()) continue;
            if (!out.empty()) out.push_back('\n');
            out += format_error_diag_line(app.build_diagnostics[idx]);
        }
    } else {
        int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.visible_diag_indices.size()) sel = 0;
        const size_t di = app.visible_diag_indices[static_cast<size_t>(sel)];
        if (di < app.build_diagnostics.size()) {
            out = format_error_diag_line(app.build_diagnostics[di]);
        }
    }
    if (out.empty()) return false;
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, copy_all ? "已复制全部可见诊断到剪贴板" : "已复制选中诊断到剪贴板");
    return true;
}


namespace {

std::string error_diag_source_line(IdeApp& app, const core::BuildDiagnostic& d) {
    if (d.line <= 0) return {};
    // 1) 已打开的代码页：直接取编辑器单元格（与跳转/实时校验一致）
    for (const auto& tab : app.doc_list) {
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        if (tab.title != d.file && tab.key != d.file) continue;
        const int32_t rc = algui_code_editor_row_count(tab.editor);
        int32_t row = resolve_diagnostic_editor_row(app, tab, d);
        if (row < 0) row = d.line - 1;
        if (row < 0 || row >= rc) continue;
        if (const char* cell = algui_code_editor_cell_text(tab.editor, row, 0); cell && cell[0] != '\0') {
            return cell;
        }
    }
    // 2) 未打开的源码文件：按工程目录解析相对路径后读对应行
    if (app.project_doc.path_utf8.empty() || d.file.empty()) return {};
    const auto proj_dir = core::utf8_to_fs_path(app.project_doc.path_utf8).parent_path();
    std::vector<std::filesystem::path> cands;
    const auto direct = core::utf8_to_fs_path(d.file);
    if (direct.is_absolute()) cands.push_back(direct);
    cands.push_back(proj_dir / direct);
    cands.push_back(proj_dir / direct.filename());
    for (const auto& path : cands) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(path, ec)) continue;
        std::ifstream in(path, std::ios::binary);
        if (!in) continue;
        std::string line;
        for (int32_t ln = 1; ln <= d.line && std::getline(in, line); ++ln) {
            if (ln == d.line) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                return line;
            }
        }
    }
    return {};
}

} // namespace

bool copy_error_code_line_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.visible_diag_indices.empty()) {
        sync_status_and_title(app, "错误列表没有可复制的条目");
        return false;
    }
    std::string out;
    auto append_one = [&](size_t idx) {
        if (idx >= app.build_diagnostics.size()) return;
        const std::string line = error_diag_source_line(app, app.build_diagnostics[idx]);
        if (line.empty()) return;
        if (!out.empty()) out.push_back('\n');
        out += line;
    };
    if (copy_all) {
        for (size_t idx : app.visible_diag_indices) append_one(idx);
    } else {
        int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.visible_diag_indices.size()) sel = 0;
        append_one(app.visible_diag_indices[static_cast<size_t>(sel)]);
    }
    if (out.empty()) {
        sync_status_and_title(app, "未找到对应的错误代码行");
        return false;
    }
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, "已复制错误代码行到剪贴板");
    return true;
}


void clear_error_list_cmd(IdeApp& app) {
    app.build_diagnostics.clear();
    rebuild_error_list(app);
    sync_status_and_title(app, "已清空错误列表");
}


int32_t show_debug_watch_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m || !app.wat_list) return 0;
    const int32_t sel = algui_list_view_selected(app.wat_list);
    const bool has_row = (sel >= 0 && static_cast<size_t>(sel) < app.debug_watches.size());
    ctx_menu_add(app, -1, "添加新的监视表达式...", "Shift+F9", 0, [&app]() {
        open_eval_expr_dialog(app, true);
    });
    ctx_menu_add(app, -1, "查看/修改所选表达式...", "Enter", has_row ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app, sel]() {
        if (sel >= 0 && static_cast<size_t>(sel) < app.debug_watches.size()) {
            open_eval_expr_dialog(app, true, nullptr, app.debug_watches[static_cast<size_t>(sel)].expr);
        }
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "删除所选监视项", "", has_row ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app, sel]() {
        if (sel >= 0 && static_cast<size_t>(sel) < app.debug_watches.size()) {
            app.debug_watches.erase(app.debug_watches.begin() + sel);
            refresh_debug_watches_panel(app);
        }
    });
    ctx_menu_add(app, -1, "清空监视表", "", app.debug_watches.empty() ? ALGUI_MENU_ITEM_DISABLED : 0, [&app]() {
        app.debug_watches.clear();
        refresh_debug_watches_panel(app);
    });
    algui_menu_popup(m, wx, wy);
    return 1;
}


int32_t show_error_list_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t sel = app.err_list ? algui_list_view_selected(app.err_list) : -1;
    const bool has_rows = !app.visible_diag_indices.empty();
    const bool has_sel = (sel >= 0 && static_cast<size_t>(sel) < app.visible_diag_indices.size());

    ctx_menu_add(app, -1, "转到该错误位置", "Enter", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { (void)jump_to_error_diag(app, static_cast<size_t>(sel)); });
    ctx_menu_add(app, -1, "下一条错误", "Alt+F8", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_error_cmd(app, 1); });
    ctx_menu_add(app, -1, "上一条错误", "Alt+Shift+F8", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_error_cmd(app, -1); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制错误代码行", "", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_error_code_line_cmd(app, false); });
    ctx_menu_add(app, -1, "复制错误信息", "Ctrl+C", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_error_diag_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部可见诊断", "", has_rows ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_error_diag_cmd(app, true); });
    algui_menu_add_separator(m, -1);
    const int32_t sc_id = ctx_menu_add(app, -1, "仅显示当前文档", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        app.err_scope_mode = (app.err_scope_mode == 1) ? 0 : 1;
        if (app.err_scope_cb) algui_combo_box_set_selected(app.err_scope_cb, app.err_scope_mode);
        rebuild_error_list(app);
    });
    if (sc_id >= 0) algui_menu_set_item_check(m, sc_id, app.err_scope_mode == 1 ? 1 : 0);
    ctx_menu_add(app, -1, "清空全部", "", app.build_diagnostics.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { clear_error_list_cmd(app); });
    return algui_menu_popup(m, wx, wy);
}


void update_search_results_summary(IdeApp& app) {
    if (!app.sym_summary_lbl) return;
    if (app.global_search_hits.empty()) {
        alg_widget_set_text(app.sym_summary_lbl, "查找结果: 0 处");
    } else {
        const std::string msg = app.last_find_query.empty()
            ? ("查找结果: 共 " + std::to_string(app.global_search_hits.size()) + " 处")
            : ("查找 “" + app.last_find_query + "”: 共 " + std::to_string(app.global_search_hits.size()) + " 处");
        alg_widget_set_text(app.sym_summary_lbl, msg.c_str());
    }
}


bool jump_adjacent_search_hit_cmd(IdeApp& app, int32_t delta) {
    if (app.global_search_hits.empty()) {
        sync_status_and_title(app, "当前没有整体搜寻结果");
        return false;
    }
    const int32_t n = static_cast<int32_t>(app.global_search_hits.size());
    const int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
    int32_t next = 0;
    if (sel < 0 || sel >= n) {
        next = (delta >= 0) ? 0 : (n - 1);
    } else {
        next = (sel + (delta >= 0 ? 1 : -1) + n) % n;
    }
    if (app.sym_list) {
        algui_list_view_set_selected(app.sym_list, next);
        algui_list_view_scroll_to_row(app.sym_list, next);
    }
    jump_to_search_hit(app, static_cast<size_t>(next));
    return true;
}


bool copy_selected_search_hit_cmd(IdeApp& app, bool copy_all) {
    if (!app.window || app.global_search_hits.empty()) {
        sync_status_and_title(app, "查找符号结果为空");
        return false;
    }
    auto fmt_hit = [](const SearchHit& h) {
        return "[" + h.kind + "] " + h.location + ": " + h.line_text;
    };
    std::string out;
    if (copy_all) {
        for (const auto& h : app.global_search_hits) {
            if (!out.empty()) out.push_back('\n');
            out += fmt_hit(h);
        }
    } else {
        int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
        if (sel < 0 || static_cast<size_t>(sel) >= app.global_search_hits.size()) sel = 0;
        out = fmt_hit(app.global_search_hits[static_cast<size_t>(sel)]);
    }
    if (out.empty()) return false;
    alg_clipboard_set_text(app.window, out.c_str());
    sync_status_and_title(app, copy_all ? "已复制全部查找结果到剪贴板" : "已复制选中查找结果到剪贴板");
    return true;
}


void clear_search_results_cmd(IdeApp& app) {
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);
    sync_status_and_title(app, "已清空查找符号结果");
}


int32_t show_search_results_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t sel = app.sym_list ? algui_list_view_selected(app.sym_list) : -1;
    const bool has_hits = !app.global_search_hits.empty();
    const bool has_sel = (sel >= 0 && static_cast<size_t>(sel) < app.global_search_hits.size());

    ctx_menu_add(app, -1, "转到匹配位置", "Enter", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { jump_to_search_hit(app, static_cast<size_t>(sel)); });
    ctx_menu_add(app, -1, "上一条结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_search_hit_cmd(app, -1); });
    ctx_menu_add(app, -1, "下一条结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)jump_adjacent_search_hit_cmd(app, 1); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制当前结果", "Ctrl+C", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_search_hit_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_search_hit_cmd(app, true); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "重新整体搜寻...", "Ctrl+Alt+F", 0,
        [&app]() { open_global_search_dialog(app, true); });
    ctx_menu_add(app, -1, "清空查找结果", "", has_hits ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { clear_search_results_cmd(app); });
    return algui_menu_popup(m, wx, wy);
}


std::string read_console_line_utf8(alg_widget console, int32_t idx) {
    if (!console || idx < 0) return {};
    const int32_t need = algui_console_line_text(console, idx, nullptr, 0);
    if (need <= 0) return {};
    std::string buf(static_cast<size_t>(need) + 2u, '\0');
    if (algui_console_line_text(console, idx, buf.data(), static_cast<int32_t>(buf.size())) < 0) return {};
    buf.resize(std::strlen(buf.c_str()));
    return buf;
}


bool parse_output_line_location(std::string_view line, std::string& out_title, int32_t& out_line) {
    out_title.clear();
    out_line = 0;
    auto parse_pos_int = [](std::string_view s) -> int32_t {
        if (s.empty()) return 0;
        int32_t val = 0;
        for (char c : s) {
            if (c < '0' || c > '9') return 0;
            if (val > 10000000) return 0;
            val = val * 10 + (c - '0');
        }
        return val;
    };

    // 模式 1：(<标题>:<行号>)，例如 "代码编译错误 (窗口程序集_启动窗口:12): ..."
    size_t pos = 0;
    while (pos < line.size()) {
        const size_t lp = line.find('(', pos);
        if (lp == std::string_view::npos) break;
        const size_t rp = line.find(')', lp + 1);
        if (rp == std::string_view::npos) break;
        const std::string_view inner = line.substr(lp + 1, rp - lp - 1);
        if (const size_t colon = inner.rfind(':'); colon != std::string_view::npos && colon > 0) {
            const int32_t ln = parse_pos_int(inner.substr(colon + 1));
            if (ln > 0) {
                std::string_view t = inner.substr(0, colon);
                while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.remove_prefix(1);
                while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.remove_suffix(1);
                if (!t.empty()) {
                    out_title = std::string(t);
                    out_line = ln;
                    return true;
                }
            }
        }
        // 模式 2：<标题>(<行号>) 或 <标题>(第 <行号> 行)，例如搜寻输出 "[程序集] 窗口程序集_启动窗口(12): ..."
        int32_t ln = parse_pos_int(inner);
        if (ln <= 0 && inner.rfind("第 ", 0) == 0 && inner.size() > 6 &&
            inner.substr(inner.size() - 4) == " 行") {
            ln = parse_pos_int(inner.substr(4, inner.size() - 8));
        }
        if (ln > 0 && lp > 0) {
            size_t t_end = lp;
            size_t t_beg = t_end;
            while (t_beg > 0) {
                const char c = line[t_beg - 1];
                if (c == ' ' || c == '\t' || c == ']' || c == ':' || c == '(') break;
                --t_beg;
            }
            if (t_end > t_beg) {
                out_title = std::string(line.substr(t_beg, t_end - t_beg));
                out_line = ln;
                return true;
            }
        }
        pos = rp + 1;
    }
    return false;
}


bool copy_output_console_cmd(IdeApp& app, bool all_lines) {
    if (!app.out_console || !app.window) return false;
    if (!all_lines) {
        if (algui_console_copy(app.out_console) > 0) {
            sync_status_and_title(app, "已复制选中的输出行到剪贴板");
            return true;
        }
        const int32_t sel = algui_console_selected(app.out_console);
        if (sel >= 0) {
            const std::string txt = read_console_line_utf8(app.out_console, sel);
            if (!txt.empty()) {
                alg_clipboard_set_text(app.window, txt.c_str());
                sync_status_and_title(app, "已复制选中输出行到剪贴板");
                return true;
            }
        }
    }
    const int32_t need = algui_console_text(app.out_console, nullptr, 0);
    if (need <= 0) {
        sync_status_and_title(app, "输出控制台为空");
        return false;
    }
    std::string buf(static_cast<size_t>(need) + 2u, '\0');
    if (algui_console_text(app.out_console, buf.data(), static_cast<int32_t>(buf.size())) < 0) return false;
    buf.resize(std::strlen(buf.c_str()));
    if (buf.empty()) return false;
    alg_clipboard_set_text(app.window, buf.c_str());
    sync_status_and_title(app, "已复制全部输出内容到剪贴板");
    return true;
}


bool jump_to_output_line_cmd(IdeApp& app, int32_t line_idx) {
    if (!app.out_console || line_idx < 0) return false;
    const std::string line = read_console_line_utf8(app.out_console, line_idx);
    if (line.empty()) return false;
    std::string title;
    int32_t line_no = 0;
    if (!parse_output_line_location(line, title, line_no)) return false;
    if (open_code_tab_by_title_and_line(app, title, line_no, /*push_nav=*/true)) {
        sync_status_and_title(app, ("已从输出定位: " + title + " 第 " + std::to_string(line_no) + " 行").c_str());
        return true;
    }
    return false;
}


int32_t show_output_console_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const int32_t cnt = app.out_console ? algui_console_line_count(app.out_console) : 0;
    const int32_t sel = app.out_console ? algui_console_selected(app.out_console) : -1;
    std::string parsed_t;
    int32_t parsed_ln = 0;
    const bool can_jump = (sel >= 0 && parse_output_line_location(read_console_line_utf8(app.out_console, sel),
                                                                  parsed_t, parsed_ln));

    ctx_menu_add(app, -1, "定位到该行源码位置", "Enter", can_jump ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, sel]() { (void)jump_to_output_line_cmd(app, sel); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "复制选中行", "Ctrl+C", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_output_console_cmd(app, false); });
    ctx_menu_add(app, -1, "复制全部输出", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_output_console_cmd(app, true); });
    ctx_menu_add(app, -1, "全选", "Ctrl+A", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui_console_select_all(app.out_console);
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "滚动到底部", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui_console_scroll_to_bottom(app.out_console);
    });
    ctx_menu_add(app, -1, "清空输出", "", cnt > 0 ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.out_console) algui::Console(app.out_console).clear();
        sync_status_and_title(app, "已清空输出控制台");
    });
    return algui_menu_popup(m, wx, wy);
}


int32_t show_hint_panel_context_menu(IdeApp& app, float wx, float wy) {
    if (!app.hint_memo && !app.hint_table_view) return 0;
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;
    const bool table_mode = hint_table_mode_active(app);
    int32_t s0 = 0, s1 = 0;
    bool has_sel = false;
    if (app.hint_memo && !table_mode) {
        algui_edit_box_selection(app.hint_memo, &s0, &s1);
        has_sel = (s0 != s1);
    }
    std::string all_txt = app.hint_raw_text;
    if (all_txt.empty() && app.hint_memo) {
        const char* t = alg_widget_get_text(app.hint_memo);
        if (t) all_txt = t;
    }
    const bool has_txt = !all_txt.empty();

    // 文本显示 / 表格显示切换（单选打勾）
    const int32_t text_id = ctx_menu_add(app, -1, "文本显示", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        apply_hint_view_mode(app, false, /*persist=*/true);
    });
    const int32_t table_id = ctx_menu_add(app, -1, "表格显示", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        apply_hint_view_mode(app, true, /*persist=*/true);
    });
    if (text_id >= 0) algui_menu_set_item_check(m, text_id, table_mode ? 0 : 1);
    if (table_id >= 0) algui_menu_set_item_check(m, table_id, table_mode ? 1 : 0);
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "复制选中文本", "Ctrl+C", has_sel ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.hint_memo) (void)algui_edit_box_copy(app.hint_memo);
    });
    ctx_menu_add(app, -1, "复制全部提示", "", has_txt ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (!app.window) return;
        std::string t = app.hint_raw_text;
        if (t.empty() && app.hint_memo) {
            const char* raw = alg_widget_get_text(app.hint_memo);
            if (raw) t = raw;
        }
        if (!t.empty()) {
            alg_clipboard_set_text(app.window, t.c_str());
            sync_status_and_title(app, "已复制全部提示说明到剪贴板");
        }
    });
    ctx_menu_add(app, -1, "全选", "Ctrl+A", (has_txt && !table_mode) ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app]() {
        if (app.hint_memo) (void)algui_edit_box_select_all(app.hint_memo);
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "在模块及支持库中查找...", "Ctrl+Shift+F", 0, [&app]() {
        open_lib_module_search_dialog(app, true);
    });
    return algui_menu_popup(m, wx, wy);
}

int32_t show_hint_memo_context_menu(IdeApp& app, float wx, float wy) {
    return show_hint_panel_context_menu(app, wx, wy);
}


int32_t show_code_editor_context_menu(IdeApp& app, alg_widget ce, const algui_code_context_info& info) {
    if (!ce) return 0;
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();

    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    auto exec_act = [&app, ce](int32_t act, int32_t param, const char* msg, bool refresh_loc = false) {
        if (algui_code_editor_exec_action(ce, act, param)) {
            const bool is_nav_or_fold =
                (act == ALGUI_CODE_ACT_PREV_SUB || act == ALGUI_CODE_ACT_NEXT_SUB ||
                 act == ALGUI_CODE_ACT_GOTO_EXEC_ROW ||
                 act == ALGUI_CODE_ACT_FOLD_ENCLOSING || act == ALGUI_CODE_ACT_UNFOLD_ENCLOSING);
            if (!is_nav_or_fold) {
                mark_code_editor_unsaved(app, ce);
            }
            if (refresh_loc) refresh_locate_toolbar(app);
            if (msg && msg[0]) sync_status_and_title(app, msg);
        }
    };
    const int32_t edit_flags = algui_code_editor_readonly(ce) ? ALGUI_MENU_ITEM_DISABLED : 0;
    auto can_flag = [&](int32_t act, int32_t param = 0) -> int32_t {
        return algui_code_editor_can_exec_action(ce, act, param) ? 0 : ALGUI_MENU_ITEM_DISABLED;
    };

    // 当前标签页键值（区分常量表 / 程序集 / 全局 / 数据类型 / DLL）
    std::string tab_key;
    for (const auto& d : app.doc_list) {
        if (d.editor == ce) { tab_key = d.key; break; }
    }

    // 1) 左侧装订栏（断点/书签栏与行号栏） -> 原版 e.exe MENU 609
    if (info.zone == ALGUI_CODE_CTX_ZONE_MARKS || info.zone == ALGUI_CODE_CTX_ZONE_LINENUM) {
        const uint32_t rflags = info.row >= 0 ? algui_code_editor_row_flags(ce, info.row) : 0u;
        const int32_t bm_id = ctx_menu_add(app, -1, "B.设置或取消书签", "Ctrl+F6",
            ALGUI_MENU_ITEM_CHECK | (info.row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0),
            [&app, ce]() { toggle_bookmark_cmd(app, ce); });
        if (bm_id >= 0) algui_menu_set_item_check(m, bm_id, (rflags & ALGUI_CODE_ROW_BOOKMARK) ? 1 : 0);

        ctx_menu_add(app, -1, "P.到前书签", "Shift+F6", can_flag(ALGUI_CODE_ACT_PREV_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, false); });
        ctx_menu_add(app, -1, "N.到后书签", "F6", can_flag(ALGUI_CODE_ACT_NEXT_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, true); });
        ctx_menu_add(app, -1, "K.书签跳转...", "Ctrl+F7", 0,
            [&app]() { open_bookmark_jump_dialog(app, true); });

        algui_menu_add_separator(m, -1);

        const int32_t bp_id = ctx_menu_add(app, -1, "T.设置或清除断点", "F9",
            ALGUI_MENU_ITEM_CHECK | (info.row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0),
            [&app, ce]() { toggle_breakpoint_cmd(app, ce); });
        if (bp_id >= 0) algui_menu_set_item_check(m, bp_id, (rflags & ALGUI_CODE_ROW_BREAKPOINT) ? 1 : 0);

        ctx_menu_add(app, -1, "A.条件断点...", "Ctrl+F9", 0,
            [&app]() { open_cond_breakpoint_dialog(app, true); });
        ctx_menu_add(app, -1, "C.清除所有断点", "Ctrl+Shift+F9",
            can_flag(ALGUI_CODE_ACT_CLEAR_ALL_BREAKPOINTS),
            [&app, ce]() { clear_all_breakpoints_cmd(app, ce); });

        algui_menu_add_separator(m, -1);

        const bool paused = app.debug_session.is_paused() && app.debug_exec_handler != 0;
        ctx_menu_add(app, -1, "G.到现行执行位置", "Ctrl+.",
            paused ? 0 : can_flag(ALGUI_CODE_ACT_GOTO_EXEC_ROW),
            [&app, exec_act, paused]() {
                if (paused) execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
                else exec_act(ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0, "已定位到现行执行位置");
            });

        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 2) 常量表 -> 原版 e.exe MENU 610
    if (tab_key == "code:constants" || info.decl_kind == ALGUI_CODE_DECL_CONSTANT) {
        ctx_menu_add(app, -1, "增强编辑常量 (多行 / 导入文本 / JSON)...", "", edit_flags,
            [&app, ce, row = info.row]() { (void)open_enhanced_constant_editor_dialog(app, ce, row, true); });
        ctx_menu_add(app, -1, "X.新长文本常量...", "", edit_flags,
            [&app]() { insert_long_text_constant_cmd(app); });
        ctx_menu_add(app, -1, "N.新常量", "Ctrl+N", edit_flags,
            [&app]() { insert_current_unit_cmd(app); });
        ctx_menu_add(app, -1, "导入资源...", "", edit_flags,
            [&app]() { (void)open_batch_import_resources_dialog(app, true); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
        ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
        ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
        ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
        ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
        ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除当前常量行"); });
        ctx_menu_add(app, -1, "I.插入新行", "Ins", can_flag(ALGUI_CODE_ACT_INSERT_NEW_LINE),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_NEW_LINE, 0, "已插入新常量行"); });
        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 2b) 图片与声音资源表
    if (tab_key == "code:resources" || info.decl_kind == ALGUI_CODE_DECL_RESOURCE) {
        const uint32_t row_res_id = resolve_resource_id_at_row(app, ce, info.row);
        if (row_res_id != 0u) {
            ctx_menu_add(app, -1, "编辑/替换资源...", "", edit_flags,
                [&app, row_res_id]() { (void)open_image_res_prop_dialog(app, true, nullptr, row_res_id); });
        }
        ctx_menu_add(app, -1, "导入资源...", "", edit_flags,
            [&app]() { (void)open_batch_import_resources_dialog(app, true); });
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
        ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
        ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
        ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
        ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
        ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });
        algui_menu_add_separator(m, -1);
        if (row_res_id != 0u) {
            ctx_menu_add(app, -1, "E.删除当前资源", "F10", edit_flags,
                [&app, row_res_id]() {
                    std::string err;
                    if (core::delete_binary_resource(app.project_doc.raw, row_res_id, err)) {
                        app.project_doc.dirty = true;
                        populate_program_tree(app);
                        reload_open_resources_tab(app);
                        show_ide_toast(app, "已删除资源");
                    } else {
                        log_out(app, ALG_CONSOLE_ERROR, "删除资源失败: " + err);
                    }
                });
        } else {
            ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除当前资源行"); });
        }
        return algui_menu_popup(m, info.window_x, info.window_y);
    }

    // 3) 程序集代码页 / 声明表正文 -> 原版 e.exe MENU 236
    const bool is_special_decl_page =
        (tab_key == "code:globals" || tab_key == "code:datatypes" ||
         tab_key == "code:dll" || tab_key == "code:resources");
    switch (info.decl_kind) {
        case ALGUI_CODE_DECL_LOCAL:
            ctx_menu_add(app, -1, "N.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
            ctx_menu_add(app, -1, "新子程序", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        case ALGUI_CODE_DECL_PARAM:
            ctx_menu_add(app, -1, "N.新参数", "", can_flag(ALGUI_CODE_ACT_INSERT_PARAM),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_PARAM, 0, "已插入新子程序参数"); });
            ctx_menu_add(app, -1, "L.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
            break;
        case ALGUI_CODE_DECL_ASSEMBLY_VAR:
            ctx_menu_add(app, -1, "N.新程序集变量", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新程序集变量"); });
            ctx_menu_add(app, -1, "新子程序", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            if (const auto* cur_asm = find_assembly_for_editor(app, ce); cur_asm && cur_asm->IsClass()) {
                size_t cur_ai = std::string::npos;
                for (size_t i = 0; i < app.project_doc.raw.program.assemblies.size(); ++i) {
                    if (&app.project_doc.raw.program.assemblies[i] == cur_asm) { cur_ai = i; break; }
                }
                if (cur_ai != std::string::npos) {
                    const std::string mname = extract_class_member_name_at_row(ce, info.row);
                    algui_menu_add_separator(m, -1);
                    if (!mname.empty()) {
                        const std::string lbl = "为成员「" + mname + "」生成 取/置 访问方法";
                        ctx_menu_add(app, -1, lbl.c_str(), "", edit_flags,
                            [&app, cur_ai, mname]() { generate_class_accessors_cmd(app, cur_ai, mname, true, true); });
                    }
                    ctx_menu_add(app, -1, "为本类全部成员一键生成访问方法", "", edit_flags,
                        [&app, cur_ai]() { generate_class_accessors_cmd(app, cur_ai, {}, true, true); });
                }
            }
            break;
        case ALGUI_CODE_DECL_GLOBAL:
            ctx_menu_add(app, -1, "N.新全局变量", "Ctrl+G", 0,
                [&app]() { insert_global_var_cmd(app); });
            break;
        case ALGUI_CODE_DECL_DATA_TYPE:
        case ALGUI_CODE_DECL_MEMBER:
            ctx_menu_add(app, -1, "N.新数据成员", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新数据类型成员"); });
            ctx_menu_add(app, -1, "新数据类型", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        case ALGUI_CODE_DECL_DLL_CMD:
        case ALGUI_CODE_DECL_DLL_LIB:
        case ALGUI_CODE_DECL_DLL_API:
        case ALGUI_CODE_DECL_DLL_PARAM:
            ctx_menu_add(app, -1, "N.新动态库参数", "", can_flag(ALGUI_CODE_ACT_INSERT_DECL_AFTER),
                [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_DECL_AFTER, 0, "已插入新动态库参数"); });
            ctx_menu_add(app, -1, "新动态库命令", "Ctrl+N", 0,
                [&app]() { insert_current_unit_cmd(app); });
            break;
        default:
            if (tab_key == "code:globals") {
                ctx_menu_add(app, -1, "N.新全局变量", "Ctrl+G", 0,
                    [&app]() { insert_global_var_cmd(app); });
            } else if (tab_key == "code:datatypes") {
                ctx_menu_add(app, -1, "N.新数据类型", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
            } else if (tab_key == "code:dll") {
                ctx_menu_add(app, -1, "N.新动态库命令", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
            } else {
                ctx_menu_add(app, -1, is_special_decl_page ? "N.新现行组件" : "N.新子程序", "Ctrl+N", 0,
                    [&app]() { insert_current_unit_cmd(app); });
                if (!is_special_decl_page) {
                    ctx_menu_add(app, -1, "L.新局部变量", "Ctrl+L", can_flag(ALGUI_CODE_ACT_INSERT_LOCAL_VAR),
                        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_LOCAL_VAR, 0, "已插入新局部变量"); });
                }
            }
            break;
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "U.撤消", "Ctrl+Z", edit_flags, [ce]() { (void)algui_code_editor_undo(ce); });
    ctx_menu_add(app, -1, "R.重复", "Ctrl+Y", edit_flags, [ce]() { (void)algui_code_editor_redo(ce); });
    ctx_menu_add(app, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); });
    ctx_menu_add(app, -1, "T.剪切", "Ctrl+X", edit_flags, [&app]() { edit_clipboard_cut(app); });
    ctx_menu_add(app, -1, "P.粘贴", "Ctrl+V", edit_flags, [&app]() { edit_clipboard_paste(app); });
    ctx_menu_add(app, -1, "F.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "E.删除行", "F10", can_flag(ALGUI_CODE_ACT_DELETE_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_DELETE_LINE, 0, "已删除代码行", true); });
    ctx_menu_add(app, -1, "I.插入新行", "Ins", can_flag(ALGUI_CODE_ACT_INSERT_NEW_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_NEW_LINE, 0, "已插入新行"); });
    ctx_menu_add(app, -1, "K.编译当前行", "Shift+Enter", can_flag(ALGUI_CODE_ACT_FORMAT_CURRENT_LINE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_FORMAT_CURRENT_LINE, 0, "已格式化并检查当前语句行"); });

    if (info.row >= 0 && algui_code_editor_can_expand_params(ce, info.row)) {
        const bool exp = algui_code_editor_is_param_expanded(ce, info.row) != 0;
        const int32_t p_row = info.row;
        const int32_t pid = ctx_menu_add(app, -1, exp ? "收起调用参数表" : "展开调用参数表", "+ / -",
            ALGUI_MENU_ITEM_CHECK,
            [ce, p_row]() { (void)algui_code_editor_toggle_param_expand(ce, p_row); });
        if (pid >= 0) algui_menu_set_item_check(m, pid, exp ? 1 : 0);
    }

    algui_menu_add_separator(m, -1);

    struct BlockItem { int32_t kind; const char* label; bool sep_after; };
    static constexpr BlockItem kBlockItems[] = {
        {ALGUI_CODE_WRAP_IF_ELSE,  "如果",       false},
        {ALGUI_CODE_WRAP_IF_TRUE,  "如果真",     false},
        {ALGUI_CODE_WRAP_SWITCH,   "判断",       true},
        {ALGUI_CODE_WRAP_WHILE,    "判断循环首", false},
        {ALGUI_CODE_WRAP_DO_WHILE, "循环判断首", false},
        {ALGUI_CODE_WRAP_COUNTER,  "计次循环首", false},
        {ALGUI_CODE_WRAP_FOR,      "变量循环首", false},
    };

    const int32_t wrap_sub = algui_menu_add_item(
        m, -1, "L.加到当前块首尾", ALGUI_MENU_ITEM_SUB | can_flag(ALGUI_CODE_ACT_WRAP_BLOCK));
    if (wrap_sub >= 0) {
        for (const auto& bi : kBlockItems) {
            const int32_t bk = bi.kind;
            const char* bl = bi.label;
            ctx_menu_add(app, wrap_sub, bl, "", can_flag(ALGUI_CODE_ACT_WRAP_BLOCK, bk),
                [exec_act, bk, bl]() {
                    const std::string msg = std::string("已将当前行包裹进「") + bl + "」流程块";
                    exec_act(ALGUI_CODE_ACT_WRAP_BLOCK, bk, msg.c_str());
                });
            if (bi.sep_after) algui_menu_add_separator(m, wrap_sub);
        }
    }

    const int32_t conv_sub = algui_menu_add_item(
        m, -1, "H.转换为 ->", ALGUI_MENU_ITEM_SUB | can_flag(ALGUI_CODE_ACT_CONVERT_BLOCK));
    if (conv_sub >= 0) {
        for (const auto& bi : kBlockItems) {
            const int32_t bk = bi.kind;
            const char* bl = bi.label;
            ctx_menu_add(app, conv_sub, bl, "", can_flag(ALGUI_CODE_ACT_CONVERT_BLOCK, bk),
                [exec_act, bk, bl]() {
                    const std::string msg = std::string("已将当前流程块转换为「") + bl + "」";
                    exec_act(ALGUI_CODE_ACT_CONVERT_BLOCK, bk, msg.c_str());
                });
            if (bi.sep_after) algui_menu_add_separator(m, conv_sub);
        }
    }

    ctx_menu_add(app, -1, "W.插入判断分支", "", can_flag(ALGUI_CODE_ACT_INSERT_SWITCH_CASE),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_INSERT_SWITCH_CASE, 0, "已插入新判断分支"); });

    algui_menu_add_separator(m, -1);

    const int32_t move_sub = algui_menu_add_item(m, -1, "R.相对光标移动", ALGUI_MENU_ITEM_SUB);
    if (move_sub >= 0) {
        ctx_menu_add(app, move_sub, "到上一子程序", "Alt+↑", can_flag(ALGUI_CODE_ACT_PREV_SUB),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_PREV_SUB, 0, "已定位到上一子程序"); });
        ctx_menu_add(app, move_sub, "到下一子程序", "Alt+↓", can_flag(ALGUI_CODE_ACT_NEXT_SUB),
            [exec_act]() { exec_act(ALGUI_CODE_ACT_NEXT_SUB, 0, "已定位到下一子程序"); });
        algui_menu_add_separator(m, move_sub);
        ctx_menu_add(app, move_sub, "到前书签", "Shift+F6", can_flag(ALGUI_CODE_ACT_PREV_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, false); });
        ctx_menu_add(app, move_sub, "到后书签", "F6", can_flag(ALGUI_CODE_ACT_NEXT_BOOKMARK),
            [&app, ce]() { (void)jump_bookmark_cmd(app, ce, true); });
    }

    const int32_t jump_row = info.row;
    const int32_t jump_col = info.column;
    int32_t jump_byte = -1;
    if (info.struct_size >= offsetof(algui_code_context_info, byte_offset) + sizeof(info.byte_offset)) {
        jump_byte = info.byte_offset;
    }
    if (jump_byte < 0 && jump_row >= 0) {
        int32_t ar = -1, ac = -1;
        if (algui_code_editor_active_cell(ce, &ar, &ac) && ar == jump_row && ac == std::max(0, jump_col)) {
            jump_byte = algui_code_editor_active_caret_byte(ce);
        }
    }
    if (jump_byte < 0 && jump_row >= 0) {
        algui_code_hover_info hi{};
        hi.struct_size = sizeof(hi);
        if (algui_code_editor_hit_test(ce, info.window_x - 2.0f, info.window_y - 2.0f, &hi) &&
            hi.on_heading == 0 && hi.row == jump_row && hi.column == std::max(0, jump_col)) {
            jump_byte = hi.byte_offset;
        }
    }
    ctx_menu_add(app, -1, "S.跳转到定义处", "Ctrl+B", jump_row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app, ce, jump_row, jump_col, jump_byte]() {
            (void)jump_to_definition_at_row(app, ce, jump_row, jump_col, jump_byte, false);
        });
    ctx_menu_add(app, -1, "查看命令/符号说明", "F1", jump_row < 0 ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app, ce, jump_row, jump_col, jump_byte]() {
            if (jump_row >= 0) {
                (void)show_context_help_at_cell(app, ce, jump_row, std::max(0, jump_col), jump_byte, true);
            } else {
                (void)show_context_help_cmd(app);
            }
        });
    ctx_menu_add(app, -1, "J.到对应窗口", "Ctrl+U", 0,
        [&app]() { switch_form_and_code_cmd(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "A.收缩", "", can_flag(ALGUI_CODE_ACT_FOLD_ENCLOSING),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_FOLD_ENCLOSING, 0, "已收缩当前块"); });
    ctx_menu_add(app, -1, "X.展开子程序", "", can_flag(ALGUI_CODE_ACT_UNFOLD_ENCLOSING),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_UNFOLD_ENCLOSING, 0, "已展开当前块"); });
    ctx_menu_add(app, -1, "D.展开所有子程序", "", 0,
        [&app, ce]() { algui_code_editor_fold_all(ce, 0); sync_status_and_title(app, "已展开全部子程序与流程块"); });
    ctx_menu_add(app, -1, "Q.收缩所有子程序", "", 0,
        [&app, ce]() { algui_code_editor_fold_all(ce, 1); sync_status_and_title(app, "已收缩全部子程序与流程块"); });
    ctx_menu_add(app, -1, "G.屏蔽", "Ctrl+K", can_flag(ALGUI_CODE_ACT_COMMENT_LINES),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_COMMENT_LINES, 0, "已屏蔽选中代码行"); });
    ctx_menu_add(app, -1, "B.解除屏蔽", "Ctrl+M", can_flag(ALGUI_CODE_ACT_UNCOMMENT_LINES),
        [exec_act]() { exec_act(ALGUI_CODE_ACT_UNCOMMENT_LINES, 0, "已解除选中代码行屏蔽"); });

    return algui_menu_popup(m, info.window_x, info.window_y);
}


bool handle_design_form_menubar_click(IdeApp& app, float click_x, float bar_left, float bar_bottom,
                                      bool open_editor_direct) {
    if (!app.project_doc.loaded || app.project_doc.raw.resource.forms.empty()) return false;
    const size_t fi = (app.active_form_index >= 0 &&
                       static_cast<size_t>(app.active_form_index) < app.project_doc.raw.resource.forms.size())
                          ? static_cast<size_t>(app.active_form_index)
                          : 0u;
    const auto& menus = app.project_doc.raw.resource.forms[fi].menus;
    auto clean_caption = [](const std::string& raw) -> std::string {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '&') {
                if (i + 1 < raw.size() && raw[i + 1] == '&') {
                    out.push_back('&');
                    ++i;
                }
                continue;
            }
            out.push_back(raw[i]);
        }
        return out;
    };
    auto approx_px = [](const std::string& s) -> float {
        float w = 0.0f;
        for (size_t i = 0; i < s.size();) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c < 0x80) { w += 7.0f; ++i; }
            else if ((c & 0xE0) == 0xC0) { w += 10.0f; i += 2; }
            else if ((c & 0xF0) == 0xE0) { w += 12.5f; i += 3; }
            else { w += 13.0f; i += 4; }
        }
        return std::max(24.0f, w);
    };

    struct TopSlot {
        size_t idx = 0;
        float x0 = 0.0f;
        float x1 = 0.0f;
    };
    std::vector<TopSlot> tops;
    float cur_x = bar_left + 7.0f;
    for (size_t i = 0; i < menus.size(); ++i) {
        if (menus[i].level == 0 && !menus[i].caption.empty() && menus[i].caption != "-") {
            const float tw = approx_px(clean_caption(menus[i].caption));
            tops.push_back(TopSlot{i, cur_x - 3.0f, cur_x + tw + 11.0f});
            cur_x += tw + 14.0f;
        }
    }
    if (tops.empty()) return false;
    if (open_editor_direct) {
        open_menu_editor_dialog(app, true);
        return true;
    }

    size_t picked_top = tops.size();
    for (size_t k = 0; k < tops.size(); ++k) {
        if (click_x >= tops[k].x0 && click_x <= tops[k].x1) {
            picked_top = k;
            break;
        }
    }
    if (picked_top >= tops.size()) {
        // 点击菜单栏右侧空白区域：直接打开菜单编辑器
        open_menu_editor_dialog(app, true);
        return true;
    }

    alg_widget m = prepare_context_menu(app);
    if (!m) return true;
    const size_t start_idx = tops[picked_top].idx;
    const auto& root_m = menus[start_idx];
    const std::string root_cap = clean_caption(root_m.caption);
    const bool root_hidden = (root_m.flags & 0x01u) != 0u;
    const std::string hdr = root_hidden ? (root_cap + "（运行期隐藏弹出菜单）") : root_cap;
    ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);

    size_t end_idx = start_idx + 1;
    while (end_idx < menus.size() && menus[end_idx].level > 0) ++end_idx;

    if (end_idx > start_idx + 1) {
        algui_menu_add_separator(m, -1);
        std::vector<std::pair<int32_t, int32_t>> stack;
        stack.push_back({0, -1});
        for (size_t i = start_idx + 1; i < end_idx; ++i) {
            const auto& cm = menus[i];
            while (stack.size() > 1 && stack.back().first >= cm.level) stack.pop_back();
            const int32_t parent_id = stack.back().second;
            const bool has_children = (i + 1 < end_idx && menus[i + 1].level > cm.level);
            if (cm.caption == "-") {
                algui_menu_add_separator(m, parent_id);
                continue;
            }
            const std::string lbl = clean_caption(cm.caption);
            if (has_children) {
                const int32_t sub_id = algui_menu_add_item(m, parent_id, lbl.c_str(), ALGUI_MENU_ITEM_SUB);
                if (sub_id >= 0) stack.push_back({cm.level, sub_id});
            } else {
                const std::string mname = cm.name;
                ctx_menu_add(app, parent_id, lbl.c_str(), "",
                             mname.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                             [&app, mname]() {
                                 defer_ui_task(app, [&app, mname]() {
                                     (void)open_or_create_menu_click_event(app, mname);
                                 });
                             });
            }
        }
    } else if (!root_m.name.empty()) {
        algui_menu_add_separator(m, -1);
        const std::string mname = root_m.name;
        ctx_menu_add(app, -1, ("转到「" + mname + "」被选择事件").c_str(), "", 0,
                     [&app, mname]() {
                         defer_ui_task(app, [&app, mname]() {
                             (void)open_or_create_menu_click_event(app, mname);
                         });
                     });
    }

    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "M.菜单编辑器...", "Ctrl+E", 0, [&app]() {
        defer_ui_task(app, [&app]() { open_menu_editor_dialog(app, true); });
    });
    algui_menu_popup(m, tops[picked_top].x0 + 2.0f, bar_bottom);
    return true;
}


void show_designer_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    const auto sel = current_designer_child_selection(app);
    const bool has_child_sel = !sel.empty();
    const bool multi_sel = sel.size() >= 2;
    const bool has_clip = using_universal(app) ? !app.universal.clipboard.empty() : !app.designer_clipboard.empty();
    const bool has_any_children = designer_units(app).size() > 1;

    if (has_child_sel) {
        const auto& u = designer_units(app)[sel.front()];
        const std::string hdr = (sel.size() == 1)
            ? ("当前组件: " + u.name)
            : ("已选中 " + std::to_string(sel.size()) + " 个组件（主: " + u.name + "）");
        ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);
        if (sel.size() == 1) {
            std::vector<FnePropertyItem> uprops;
            if (designer_properties(app, sel.front(), uprops)) {
                bool added_custom = false;
                for (const auto& up : uprops) {
                    if (!up.is_customize || up.index < 8) continue;
                    const std::string label = (up.name == "子夹管理")
                        ? "子夹管理..."
                        : ("设置" + up.name + "...");
                    const size_t uidx = sel.front();
                    const int32_t pidx = up.index;
                    const std::string pname = up.name;
                    ctx_menu_add(app, -1, label.c_str(), "", app.debug_readonly ? ALGUI_MENU_ITEM_DISABLED : 0, [&app, uidx, pidx, pname]() {
                        defer_ui_task(app, [&app, uidx, pidx, pname]() {
                            invoke_unit_customize_property(app, uidx, pidx, pname);
                        });
                    });
                    added_custom = true;
                }
                if (added_custom) algui_menu_add_separator(m, -1);
            }
        }
        ctx_menu_add(app, -1, "生成 / 转到默认事件", "双击", 0, [&app, uidx = sel.front()]() {
            (void)open_default_unit_event(app, uidx);
        });
        ctx_menu_add(app, -1, "查看组件属性表", "F4", 0, [&app]() {
            if (app.dock && app.slot_prop) {
                algui::DockPane(app.dock).set_pane_visible(app.slot_prop, true).select(app.slot_prop);
            }
        });
        ctx_menu_add(app, -1, "A.查看数据类型定义", "F1", 0, [&app, dt = u.data_type, tname = u.type_name]() {
            (void)locate_data_type_in_lib_tree(app, dt, tname);
        });
        algui_menu_add_separator(m, -1);
    } else if (!designer_units(app).empty()) {
        const auto& root_u = designer_units(app).front();
        const uint32_t root_dt = root_u.data_type;
        const std::string root_tname = !root_u.type_name.empty()
            ? root_u.type_name
            : (using_universal(app) ? std::string("页面") : std::string("窗口"));
        ctx_menu_add(app, -1, "A.查看数据类型定义", "F1", 0, [&app, root_dt, root_tname]() {
            (void)locate_data_type_in_lib_tree(app, root_dt, root_tname);
        });
        if (!using_universal(app) && app.fne_host.core_loaded()) {
            ctx_menu_add(app, -1, "转到窗口创建完毕事件", "双击", 0, [&app]() {
                (void)open_default_unit_event(app, 0);
            });
        }
        algui_menu_add_separator(m, -1);
    }

    const uint32_t cur_fid = active_designer_form_id(app);
    const auto undo_it = app.designer_undo.find(cur_fid);
    const bool can_undo = !app.debug_readonly && (undo_it != app.designer_undo.end() && undo_it->second.can_undo());
    const bool can_redo = !app.debug_readonly && (undo_it != app.designer_undo.end() && undo_it->second.can_redo());
    ctx_menu_add(app, -1, "撤销", "Ctrl+Z", can_undo ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)designer_undo_cmd(app); });
    ctx_menu_add(app, -1, "重做", "Ctrl+Y", can_redo ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)designer_redo_cmd(app); });
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "复制组件", "Ctrl+C", has_child_sel ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_designer_units(app, false); });
    ctx_menu_add(app, -1, "剪切组件", "Ctrl+X", has_child_sel && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)copy_selected_designer_units(app, true); });
    ctx_menu_add(app, -1, "粘贴组件", "Ctrl+V", has_clip && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)paste_designer_units(app); });
    ctx_menu_add(app, -1, "删除组件", "Del", has_child_sel && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)delete_selected_designer_units(app); });
    ctx_menu_add(app, -1, "全选组件", "Ctrl+A", has_any_children ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { edit_select_all(app); });
    if (using_universal(app)) {
        algui_menu_add_separator(m, -1);
        ctx_menu_add(app, -1, "收藏为组件模板...", "",
            (sel.size() == 1 && !app.debug_readonly) ? 0 : ALGUI_MENU_ITEM_DISABLED,
            [&app]() { (void)open_save_widget_preset_dialog(app, true); });
        ctx_menu_add(app, -1, "组件模板收藏箱...", "", app.debug_readonly ? ALGUI_MENU_ITEM_DISABLED : 0,
            [&app]() { (void)open_widget_preset_box_dialog(app, true); });
    }

    algui_menu_add_separator(m, -1);

    const int32_t align_sub = algui_menu_add_item(m, -1, "对齐与布局",
        has_child_sel && !app.debug_readonly ? ALGUI_MENU_ITEM_SUB : (ALGUI_MENU_ITEM_SUB | ALGUI_MENU_ITEM_DISABLED));
    if (align_sub >= 0) {
        using Op = core::DesignerAlignOp;
        const int32_t f2 = multi_sel ? 0 : ALGUI_MENU_ITEM_DISABLED;
        const int32_t f3 = (sel.size() >= 3) ? 0 : ALGUI_MENU_ITEM_DISABLED;
        ctx_menu_add(app, align_sub, "左对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignLeft); });
        ctx_menu_add(app, align_sub, "右对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignRight); });
        ctx_menu_add(app, align_sub, "顶对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignTop); });
        ctx_menu_add(app, align_sub, "底对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::AlignBottom); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "在窗口内水平居中", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::CenterInFormH); });
        ctx_menu_add(app, align_sub, "在窗口内垂直居中", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::CenterInFormV); });
        ctx_menu_add(app, align_sub, "水平中心对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::CenterAlignH); });
        ctx_menu_add(app, align_sub, "垂直中心对齐", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::CenterAlignV); });
        ctx_menu_add(app, align_sub, "水平等距", "", f3, [&app]() { (void)apply_designer_alignment(app, Op::DistributeH); });
        ctx_menu_add(app, align_sub, "垂直等距", "", f3, [&app]() { (void)apply_designer_alignment(app, Op::DistributeV); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "等宽", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameWidth); });
        ctx_menu_add(app, align_sub, "等高", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameHeight); });
        ctx_menu_add(app, align_sub, "等宽高", "", f2, [&app]() { (void)apply_designer_alignment(app, Op::SameSize); });
        algui_menu_add_separator(m, align_sub);
        ctx_menu_add(app, align_sub, "对齐到点阵网格 (8×8)", "", 0, [&app]() { (void)apply_designer_alignment(app, Op::SnapToGrid); });
    }

    ctx_menu_add(app, -1, "T.到最顶层", "Ctrl+T",
        has_child_sel && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)reorder_selected_designer_units_zorder(app, true); });
    ctx_menu_add(app, -1, "B.到最底层", "",
        has_child_sel && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)reorder_selected_designer_units_zorder(app, false); });

    bool any_unlocked = false, any_locked = false;
    for (size_t idx : sel) {
        if (is_designer_unit_locked(app, idx)) any_locked = true;
        else any_unlocked = true;
    }
    ctx_menu_add(app, -1, "锁定组件", "", any_unlocked ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { set_selected_units_locked(app, true); });
    ctx_menu_add(app, -1, "解除锁定", "", any_locked && !app.debug_readonly ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { set_selected_units_locked(app, false); });
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "M.菜单编辑器...", "Ctrl+E", app.debug_readonly ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_menu_editor_dialog(app, true); });

    const int32_t grid_id = ctx_menu_add(app, -1, "显示对齐点阵", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_design_grid_cmd(app);
    });
    if (grid_id >= 0) algui_menu_set_item_check(m, grid_id, app.show_grid ? 1 : 0);

    if (!using_universal(app)) {
        const int32_t tray_id = ctx_menu_add(app, -1, "不可视组件独立托盘", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
            toggle_nonvisual_tray_cmd(app);
        });
        if (tray_id >= 0) {
            algui_menu_set_item_check(m, tray_id, app.general_settings.nonvisual_component_tray ? 1 : 0);
        }
    }

    const int32_t ins_sub = algui_menu_add_item(m, -1, "插入常用组件", ALGUI_MENU_ITEM_SUB);
    if (ins_sub >= 0) {
        static constexpr const char* kQuickUnits[] = {
            "按钮", "编辑框", "标签", "选择框", "单选框",
            "组合框", "列表框", "选择夹", "分组框", "图片框", "进度条"
        };
        for (const char* nm : kQuickUnits) {
            ctx_menu_add(app, ins_sub, nm, "", 0, [&app, nm]() {
                place_component_from_toolbox(app, nm);
            });
        }
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "L.支持库配置...", "", 0,
        [&app]() { open_lib_config_dialog(app, true); });
    ctx_menu_add(app, -1, "J.到对应窗口程序集", "Ctrl+U", 0,
        [&app]() { switch_form_and_code_cmd(app); });

    algui_menu_popup(m, wx, wy);
}


int32_t show_prog_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const bool ro = app.safe_view_only || app.debug_readonly || !app.has_loaded_project;
    auto add_move_to_folder_submenu = [&](uint32_t member_id) {
        if (!app.has_loaded_project || member_id == 0u) return;
        const int32_t sub_id = ctx_menu_add(app, -1, "移动到文件夹", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0, nullptr);
        if (sub_id < 0 || ro) return;
        const uint32_t cur_folder = folder_index_of_member(app, member_id);
        const auto& groups = app.project_doc.raw.editFilter.groups;
        if (!groups.empty()) {
            std::unordered_set<uint32_t> valid_ids;
            for (const auto& g : groups) {
                if (g.index != 0u) valid_ids.insert(g.index);
            }
            auto norm_parent = [&](const eobjparse::sections::FolderGroup& g) -> uint32_t {
                return (g.parentIndex != 0u && g.parentIndex != g.index && valid_ids.contains(g.parentIndex))
                           ? g.parentIndex
                           : 0u;
            };
            std::unordered_set<uint32_t> visited;
            std::function<void(uint32_t, int)> add_level = [&](uint32_t p_idx, int depth) {
                for (const auto& g : groups) {
                    if (g.index == 0u || norm_parent(g) != p_idx) continue;
                    if (!visited.insert(g.index).second) continue;
                    std::string item_lbl;
                    for (int d = 0; d < depth; ++d) item_lbl += "  ";
                    if (g.index == cur_folder) item_lbl += "✓ ";
                    item_lbl += g.name.empty() ? ("文件夹" + std::to_string(g.index)) : g.name;
                    const uint32_t target_idx = g.index;
                    ctx_menu_add(app, sub_id, item_lbl.c_str(), "", 0, [&app, member_id, target_idx]() {
                        std::string err;
                        if (!apply_move_member_to_folder(app, member_id, target_idx, &err) && !err.empty()) {
                            log_out(app, ALG_CONSOLE_WARN, err);
                        }
                    });
                    add_level(g.index, depth + 1);
                }
            };
            add_level(0u, 0);
            if (cur_folder != 0u) {
                algui_menu_add_separator(m, sub_id);
                ctx_menu_add(app, sub_id, "移出文件夹（回到根级）", "", 0, [&app, member_id]() {
                    std::string err;
                    if (!apply_move_member_to_folder(app, member_id, 0u, &err) && !err.empty()) {
                        log_out(app, ALG_CONSOLE_WARN, err);
                    }
                });
            }
            algui_menu_add_separator(m, sub_id);
        }
        ctx_menu_add(app, sub_id, "新建文件夹并移入...", "", 0, [&app, member_id]() {
            create_folder_cmd(app, 0u, member_id);
        });
    };

    if (app.prog_tree && node_id >= 0) algui_tree_set_selected(app.prog_tree, node_id);
    if (node_id >= 0 && static_cast<size_t>(node_id) < app.prog_model.nodes.size()) {
        const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
        bool added_node_ops = false;
        auto add_form_actions = [&](size_t fi) {
            const bool locked = app.safe_view_only || app.debug_readonly || (fi == 0 && using_universal(app));
            const auto& forms = app.project_doc.raw.resource.forms;
            const bool page = fi < forms.size() && eobjparse::universal::is_page(forms[fi]);
            ctx_menu_add(app, -1, page ? "重命名页面..." : "重命名窗口...", "F2", locked ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fi]() { rename_form_cmd(app, fi); });
            ctx_menu_add(app, -1, page ? "删除页面" : "删除窗口", "Del", locked ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fi]() { delete_form_cmd(app, fi); });
        };
        if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u && app.has_loaded_project) {
            const uint32_t fidx = nd.folder_index;
            ctx_menu_add(app, -1, "新建子文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { create_folder_cmd(app, fidx, 0u); });
            ctx_menu_add(app, -1, "重命名文件夹...", "F2", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { rename_folder_cmd(app, fidx); });
            ctx_menu_add(app, -1, "删除文件夹", "Del", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, fidx]() { delete_folder_cmd(app, fidx); });
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0 && app.has_loaded_project) {
            const size_t fi = static_cast<size_t>(nd.form_index);
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, fi]() { open_or_focus_form_tab(app, fi); });
            add_form_actions(fi);
            if (fi < app.project_doc.raw.resource.forms.size()) {
                add_move_to_folder_submenu(app.project_doc.raw.resource.forms[fi].id);
            }
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 && app.has_loaded_project &&
                   static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
            const size_t ai = static_cast<size_t>(nd.asm_index);
            const auto& asm_ref = app.project_doc.raw.program.assemblies[ai];
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, nd]() {
                if (!nd.doc_key.empty()) open_doc_by_key(app, nd.doc_key, nd.asm_index);
                else if (nd.doc_tab >= 0) select_doc_tab(app, nd.doc_tab);
            });
            if (asm_ref.IsWindow()) {
                const auto fi = core::form_index_for_assembly(app.project_doc.raw, asm_ref);
                if (fi != std::string::npos) add_form_actions(fi);
            } else {
                if (asm_ref.IsClass()) {
                    ctx_menu_add(app, -1, "为类成员一键生成 取/置 访问方法", "",
                        (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                        [&app, ai]() { generate_class_accessors_cmd(app, ai, {}, true, true); });
                }
                const char* rename_lbl = asm_ref.IsClass() ? "重命名类模块..." : "重命名程序集...";
                const char* delete_lbl = asm_ref.IsClass() ? "删除类模块" : "删除程序集";
                ctx_menu_add(app, -1, rename_lbl, "F2", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, ai]() { rename_assembly_cmd(app, ai); });
                ctx_menu_add(app, -1, delete_lbl, "Del", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, ai]() { delete_assembly_cmd(app, ai); });
            }
            add_move_to_folder_submenu(asm_ref.id);
            added_node_ops = true;
        } else if ((nd.node_kind == TreeNodeKind::PicResource || nd.node_kind == TreeNodeKind::SoundResource) &&
                   nd.res_id != 0u) {
            const uint32_t rid = nd.res_id;
            const bool is_pic = (nd.node_kind == TreeNodeKind::PicResource);
            const std::string lbl = nd.label;
            ctx_menu_add(app, -1, "编辑资源属性...", "Enter", 0, [&app, rid, is_pic]() {
                if (is_pic) open_image_res_prop_dialog(app, true, nullptr, rid);
                else open_sound_res_prop_dialog(app, true, nullptr, rid);
            });
            ctx_menu_add(app, -1, "导入资源...", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app]() { (void)open_batch_import_resources_dialog(app, true); });
            ctx_menu_add(app, -1, "删除资源", "Del", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app, rid, lbl]() { delete_binary_resource_cmd(app, rid, lbl); });
            add_move_to_folder_submenu(rid);
            added_node_ops = true;
        } else if (nd.node_kind == TreeNodeKind::ModuleRef || nd.node_kind == TreeNodeKind::ModuleSymbol ||
                   nd.doc_key == "dialog:module_manager") {
            const bool is_mod_item =
                ((nd.node_kind == TreeNodeKind::ModuleRef || nd.node_kind == TreeNodeKind::ModuleSymbol) &&
                 nd.mod_index >= 0);
            if (nd.node_kind == TreeNodeKind::ModuleSymbol && !nd.insert_text.empty()) {
                ctx_menu_add(app, -1, "复制符号到剪贴板", "Ctrl+C", 0, [&app, nd]() {
                    if (app.window) {
                        alg_clipboard_set_text(app.window, nd.insert_text.c_str());
                        sync_status_and_title(app, ("已复制易模块符号: " + nd.insert_text).c_str());
                    }
                });
            }
            if (is_mod_item && (!nd.detail_text.empty() || nd.hint_kind >= 10)) {
                ctx_menu_add(app, -1, "在底部「提示」栏查看完整说明", "", 0, [&app, nd]() {
                    core::HintTableDoc doc;
                    if (build_prog_module_node_doc(app, nd, &doc)) {
                        show_ide_hint_doc(app, !nd.detail_text.empty() ? nd.detail_text : nd.label,
                                          std::move(doc), true);
                    } else if (!nd.detail_text.empty()) {
                        show_ide_hint(app, nd.detail_text, true);
                    }
                });
                algui_menu_add_separator(m, -1);
            }
            if (is_mod_item) {
                const int32_t mod_idx = nd.mod_index;
                const size_t mi = static_cast<size_t>(nd.mod_index);
                std::string resolved_ec;
                std::string mod_disp = nd.label;
                if (app.has_loaded_project && mi < app.project_doc.raw.moduleRecords.modules.size()) {
                    const auto& mr = app.project_doc.raw.moduleRecords.modules[mi];
                    if (!mr.name.empty()) mod_disp = mr.name;
                    resolved_ec = core::resolve_module_reference_path(
                        mr.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
                }
                ctx_menu_add(app, -1, "查看模块公开符号树...", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { open_module_builtin_dialog(app, mod_idx, true); });
                ctx_menu_add(app, -1, "查看模块详细信息...", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { open_module_builtin_dialog(app, mod_idx, false); });
                ctx_menu_add(app, -1, "在模块查看器中查看 (EasyLibView)", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mod_idx]() { (void)open_module_in_easy_lib_view(app, mod_idx); });
                ctx_menu_add(app, -1, "打开模块所在目录", "",
                    resolved_ec.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, resolved_ec]() {
                        const std::filesystem::path ep = core::utf8_to_fs_path(resolved_ec);
                        const std::filesystem::path dir = ep.has_parent_path() ? ep.parent_path() : ep;
                        const std::string dir_u8 = core::fs_path_to_utf8(dir);
                        if (!dir_u8.empty()) (void)ec_open_in_file_manager(dir_u8.c_str());
                    });
                algui_menu_add_separator(m, -1);
                ctx_menu_add(app, -1, "添加模块引用...", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app]() { pick_and_reference_ec_modules(app); });
                ctx_menu_add(app, -1, "删除此模块引用", "Del", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mi, mod_disp]() {
                        if (app.safe_view_only || app.debug_readonly || !app.has_loaded_project) return;
                        if (mi >= app.project_doc.raw.moduleRecords.modules.size()) return;
                        const std::string removed_path = app.project_doc.raw.moduleRecords.modules[mi].path;
                        const std::string disp = !app.project_doc.raw.moduleRecords.modules[mi].name.empty()
                            ? app.project_doc.raw.moduleRecords.modules[mi].name : mod_disp;
                        std::string err;
                        if (core::remove_module_reference(app.project_doc.raw, mi, err)) {
                            core::remember_module_password(app.project_doc, removed_path, "");
                            app.project_doc.dirty = true;
                            populate_program_tree(app);
                            refresh_all_code_editor_syntax_words(app);
                            const std::string msg = "已移除易模块引用: " + disp;
                            log_out(app, ALG_CONSOLE_INFO, msg);
                            sync_status_and_title(app, msg.c_str());
                            show_ide_toast(app, msg);
                        } else {
                            const std::string msg = "移除易模块失败: " + err;
                            log_out(app, ALG_CONSOLE_WARN, msg);
                            show_ide_toast(app, msg, 2);
                        }
                    });
                ctx_menu_add(app, -1, "一键更新此模块引用", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app, mi]() { reload_project_module_cmd(app, mi); });
            } else {
                ctx_menu_add(app, -1, "添加模块引用...", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                    [&app]() { pick_and_reference_ec_modules(app); });
            }
            ctx_menu_add(app, -1, "一键更新全部模块引用", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                [&app]() { reload_all_project_modules_cmd(app); });
            algui_menu_add_separator(m, -1);
            ctx_menu_add(app, -1, "管理易模块...", is_mod_item ? "" : "Enter", 0,
                [&app]() { open_module_manager_dialog(app, true); });
            ctx_menu_add(app, -1, "缺失模块重定位...", "", 0, [&app]() { open_missing_module_dialog(app, true); });
            added_node_ops = true;
        } else if (!nd.doc_key.empty() || nd.doc_tab >= 0) {
            ctx_menu_add(app, -1, "打开", "Enter", 0, [&app, nd]() {
                if (!nd.doc_key.empty()) open_doc_by_key(app, nd.doc_key, nd.asm_index);
                else if (nd.doc_tab >= 0) select_doc_tab(app, nd.doc_tab);
            });
            added_node_ops = true;
        }
        if (added_node_ops) algui_menu_add_separator(m, -1);
    }

    ctx_menu_add(app, -1, "新建文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { create_folder_cmd(app, 0u, 0u); });
    ctx_menu_add(app, -1, "整理文件夹...", "", ro ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_folder_organize_dialog(app, true); });
    algui_menu_add_separator(m, -1);

    if (!win32_design_inactive(app) && !using_mobile_native(app))
        ctx_menu_add(app, -1, "插入新窗口", "", 0, [&app]() { insert_new_form_cmd(app); });
    if (using_universal(app) || using_mobile_native(app))
        ctx_menu_add(app, -1, "新建页面", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
                     [&app]() { insert_new_form_cmd(app, true); });
    ctx_menu_add(app, -1, "插入新程序集", "", 0, [&app]() { insert_assembly_cmd(app, false); });
    ctx_menu_add(app, -1, "插入新类模块", "", 0, [&app]() { insert_assembly_cmd(app, true); });
    ctx_menu_add(app, -1, "插入新子程序", "Ctrl+N", 0, [&app]() { insert_subprogram_cmd(app); });
    ctx_menu_add(app, -1, "插入新全局变量", "Ctrl+G", 0, [&app]() { insert_global_var_cmd(app); });
    ctx_menu_add(app, -1, "导入资源...", "", (app.safe_view_only || app.debug_readonly) ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { (void)open_batch_import_resources_dialog(app, true); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "打开全局变量表", "", 0, [&app]() { open_doc_by_key(app, "code:globals"); });
    ctx_menu_add(app, -1, "打开常量表", "", 0, [&app]() { open_doc_by_key(app, "code:constants"); });
    ctx_menu_add(app, -1, "打开自定义数据类型", "", 0, [&app]() { open_doc_by_key(app, "code:datatypes"); });
    ctx_menu_add(app, -1, "打开动态库命令表", "", 0, [&app]() { open_doc_by_key(app, "code:dll"); });

    // 支持库 Tier-2 插件工具（location == "projectTree" 或通用），挂载到程序树右键菜单
    {
        const auto enabled_stems = core::collect_enabled_library_stems(
            app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
        const auto tool_groups = core::collect_enabled_tool_contributions(
            app.meta_catalog, enabled_stems, &app.sdk_meta, "projectTree");
        if (!tool_groups.empty()) {
            algui_menu_add_separator(m, -1);
            const int32_t plugins_sub = algui_menu_add_item(
                m, -1, "支持库插件", ALGUI_MENU_ITEM_SUB);
            if (plugins_sub >= 0) {
                for (const auto& grp : tool_groups) {
                    const int32_t lib_sub = algui_menu_add_item(
                        m, plugins_sub, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
                    if (lib_sub < 0) continue;
                    for (const auto& entry : grp.tools) {
                        ctx_menu_add(app, lib_sub, entry.tool.label.c_str(), "", 0, [&app, entry]() {
                            run_plugin_tool_cmd(app, entry);
                        });
                    }
                }
            }
        }
    }

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "展开全部", "", 0, [&app]() {
        if (app.prog_tree) algui::Tree(app.prog_tree).expand_all();
    });
    ctx_menu_add(app, -1, "全部折叠", "", 0, [&app]() {
        if (app.prog_tree) algui::Tree(app.prog_tree).collapse_all();
    });
    ctx_menu_add(app, -1, "打开项目所在目录", "", app.empty_workspace ? ALGUI_MENU_ITEM_DISABLED : 0,
        [&app]() { open_project_folder_cmd(app); });
    ctx_menu_add(app, -1, "程序配置...", "", 0, [&app]() { open_program_config_dialog(app, true); });

    return algui_menu_popup(m, wx, wy);
}


static std::filesystem::path find_easy_lib_view_exe() {
    namespace fs = std::filesystem;
    const std::string exe_dir_u8 = ec::platform::executable_dir();
    if (exe_dir_u8.empty()) return {};
    const fs::path exe_dir = core::utf8_to_fs_path(exe_dir_u8);
#ifdef _WIN32
    constexpr const char* kBinName = "EasyLibView.exe";
#else
    constexpr const char* kBinName = "EasyLibView";
#endif
    const fs::path candidates[] = {
        exe_dir / kBinName,
        exe_dir.parent_path() / "bin" / kBinName,
        exe_dir.parent_path().parent_path() / "bin" / kBinName,
    };
    std::error_code ec;
    for (const auto& cand : candidates) {
        if (fs::is_regular_file(cand, ec)) return cand;
    }
    return {};
}


bool open_in_easy_lib_view(IdeApp& app, const std::string& target_path_utf8, const std::string& display_name) {
    namespace fs = std::filesystem;
    if (target_path_utf8.empty()) {
        show_ide_toast(app, "未找到对应的本地文件路径，无法打开查看器。", 1);
        return false;
    }
    std::error_code ec;
    const fs::path target_p = core::utf8_to_fs_path(target_path_utf8);
    if (!fs::exists(target_p, ec)) {
        show_ide_toast(app, "文件不存在: " + target_path_utf8, 1);
        return false;
    }
    const fs::path viewer = find_easy_lib_view_exe();
    if (viewer.empty()) {
        show_ide_toast(app, "未找到 EasyLibView.exe，请检查运行目录。", 2);
        return false;
    }
    const std::string label = display_name.empty() ? target_path_utf8 : display_name;
#ifdef _WIN32
    std::wstring cmd = L"\"" + viewer.wstring() + L"\" \"" + target_p.wstring() + L"\"";
    if (app.light_theme) cmd += L" --light";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring cwd = viewer.parent_path().wstring();
    if (!::CreateProcessW(viewer.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                          cwd.empty() ? nullptr : cwd.c_str(), &si, &pi)) {
        show_ide_toast(app, "无法启动 EasyLibView.exe。", 2);
        return false;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
#else
    const std::string viewer_s = viewer.string();
    const std::string target_s = target_p.string();
    const pid_t pid = ::fork();
    if (pid == 0) {
        if (app.light_theme) {
            ::execl(viewer_s.c_str(), viewer_s.c_str(), target_s.c_str(), "--light", static_cast<char*>(nullptr));
        } else {
            ::execl(viewer_s.c_str(), viewer_s.c_str(), target_s.c_str(), static_cast<char*>(nullptr));
        }
        ::_exit(127);
    }
    if (pid < 0) {
        show_ide_toast(app, "无法启动 EasyLibView。", 2);
        return false;
    }
#endif
    const std::string msg = "已在 EasyLibView 中打开: " + label;
    sync_status_and_title(app, msg.c_str());
    log_out(app, ALG_CONSOLE_INFO, msg + " (" + target_path_utf8 + ")");
    return true;
}


bool open_module_in_easy_lib_view(IdeApp& app, int32_t mod_index) {
    if (!app.has_loaded_project || mod_index < 0) return false;
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    if (static_cast<size_t>(mod_index) >= mods.size()) return false;
    const auto& m = mods[static_cast<size_t>(mod_index)];
    const std::string resolved = core::resolve_module_reference_path(
        m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    if (resolved.empty()) {
        show_ide_toast(app, "模块文件缺失，请先在模块管理器中重定位: " + m.name, 1);
        return false;
    }
    return open_in_easy_lib_view(app, resolved, m.name.empty() ? resolved : m.name);
}

namespace {

void try_open_module_builtin_dialog_impl(IdeApp& app, const std::string& ec_path,
                                         const std::string& fallback_name,
                                         const std::string& password,
                                         bool open_tree_directly, int attempt) {
    core::EcModuleSummary sum;
    std::string err;
    const bool ok = core::inspect_ec_module_file(ec_path, password, sum, err);
    if (sum.name.empty() && !fallback_name.empty()) sum.name = fallback_name;
    if (!ok && (sum.needs_password || sum.wrong_password) && attempt < 3) {
        std::string hint = "该易模块已加密，请输入查看密码。";
        if (!sum.password_hint.empty()) hint += "（提示：" + sum.password_hint + "）";
        if (attempt > 0) hint = "密码不正确，请重试。" + hint;
        open_password_input_dialog(
            app, true, nullptr, hint,
            [&app, ec_path, fallback_name, sum, open_tree_directly, attempt](const std::string& pw, bool) {
                if (pw.empty()) {
                    if (open_tree_directly) open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
                    else open_module_info_dialog(app, true, nullptr, app.window, &sum);
                    return;
                }
                try_open_module_builtin_dialog_impl(app, ec_path, fallback_name, pw, open_tree_directly, attempt + 1);
            },
            app.window);
        return;
    }
    if (ok && !password.empty()) {
        core::remember_module_password(app.project_doc, ec_path, password);
        populate_program_tree(app);
    }
    if (open_tree_directly) open_module_tree_info_dialog(app, true, nullptr, app.window, &sum);
    else open_module_info_dialog(app, true, nullptr, app.window, &sum);
}

} // namespace

void open_module_builtin_dialog(IdeApp& app, int32_t mod_index, bool open_tree_directly) {
    if (!app.has_loaded_project || mod_index < 0 ||
        static_cast<size_t>(mod_index) >= app.project_doc.raw.moduleRecords.modules.size()) {
        return;
    }
    const auto& m = app.project_doc.raw.moduleRecords.modules[static_cast<size_t>(mod_index)];
    const std::string resolved = core::resolve_module_reference_path(
        m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
    if (resolved.empty()) {
        show_ide_toast(app, "模块文件缺失，请先在模块管理器中重定位: " + m.name, 1);
        return;
    }
    const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
    try_open_module_builtin_dialog_impl(app, resolved, m.name, pw, open_tree_directly, 0);
}


int32_t show_lib_tree_context_menu(IdeApp& app, int32_t node_id, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    if (app.lib_tree && node_id >= 0) algui_tree_set_selected(app.lib_tree, node_id);
    if (node_id >= 0 && static_cast<size_t>(node_id) < app.lib_model.nodes.size()) {
        const auto nd = app.lib_model.nodes[static_cast<size_t>(node_id)];
        std::string owner_lib_path;
        std::string owner_lib_label;
        for (int32_t cur = node_id; cur >= 0 && static_cast<size_t>(cur) < app.lib_model.nodes.size();) {
            const auto& cnd = app.lib_model.nodes[static_cast<size_t>(cur)];
            if (!cnd.lib_path.empty()) {
                owner_lib_path = cnd.lib_path;
                owner_lib_label = cnd.label;
                break;
            }
            cur = cnd.parent;
        }
        bool added_top = false;
        if (!owner_lib_path.empty()) {
            ctx_menu_add(app, -1, "在支持库查看器中查看 (EasyLibView)", "", 0,
                [&app, owner_lib_path, owner_lib_label]() {
                    (void)open_in_easy_lib_view(app, owner_lib_path, owner_lib_label);
                });
            added_top = true;
        }
        if (!nd.detail_text.empty()) {
            ctx_menu_add(app, -1, "在底部「提示」栏查看完整说明",
                nd.kids.empty() ? "Enter" : "", 0,
                [&app, nd]() {
                    core::HintTableDoc doc;
                    if (build_lib_node_doc(app, nd, &doc)) {
                        show_ide_hint_doc(app, nd.detail_text, std::move(doc), true);
                    } else {
                        show_ide_hint(app, nd.detail_text, true);
                    }
                });
            ctx_menu_add(app, -1, "复制符号到剪贴板", "Ctrl+C", 0, [&app, nd]() {
                std::string sym = !nd.insert_text.empty() ? nd.insert_text : nd.label;
                if (!sym.empty() && app.window) {
                    alg_clipboard_set_text(app.window, sym.c_str());
                    sync_status_and_title(app, ("已复制支持库符号: " + sym).c_str());
                }
            });
            ctx_menu_add(app, -1, "复制完整说明文本", "", 0, [&app, nd]() {
                if (app.window) {
                    alg_clipboard_set_text(app.window, nd.detail_text.c_str());
                    sync_status_and_title(app, ("已复制「" + nd.label + "」完整参考说明到剪贴板").c_str());
                }
            });
            added_top = true;
        }
        if (added_top) algui_menu_add_separator(m, -1);
    }

    ctx_menu_add(app, -1, "L.支持库配置...", "", 0, [&app]() { open_lib_config_dialog(app, true); });
    ctx_menu_add(app, -1, "F.在模块及支持库中查找...", "Ctrl+Shift+F", 0,
        [&app]() { open_lib_module_search_dialog(app, true); });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "展开全部", "", 0, [&app]() {
        if (app.lib_tree) algui::Tree(app.lib_tree).expand_all();
    });
    ctx_menu_add(app, -1, "全部折叠", "", 0, [&app]() {
        if (app.lib_tree) algui::Tree(app.lib_tree).collapse_all();
    });

    return algui_menu_popup(m, wx, wy);
}


int32_t show_doc_tab_context_menu(IdeApp& app, int32_t tab_idx, float wx, float wy) {
    if (!app.doc_tabs || tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size()) return 0;
    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const DocTabInfo tab = app.doc_list[static_cast<size_t>(tab_idx)];
    bool has_other_closable = false;
    bool has_right_closable = false;
    bool has_any_closable = false;
    for (int32_t i = 0; i < static_cast<int32_t>(app.doc_list.size()); ++i) {
        if (is_doc_tab_hidden(app, i)) continue;
        has_any_closable = true;
        if (i != tab_idx) has_other_closable = true;
        if (i > tab_idx) has_right_closable = true;
    }

    const char* kind_tag = (tab.kind == DocTabInfo::Kind::Form) ? "  (设计窗)"
                         : (tab.kind == DocTabInfo::Kind::Diff) ? "  (差异对比)"
                                                                : "  (代码页)";
    const std::string hdr = tab.title + kind_tag + (tab.unsaved ? "  *" : "");
    ctx_menu_add(app, -1, hdr.c_str(), "", ALGUI_MENU_ITEM_DISABLED, nullptr);
    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "关闭", "Ctrl+W", 0,
        [&app, tab_idx]() { (void)close_doc_tab_at(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭其他标签页", "", has_other_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, tab_idx]() { (void)close_other_doc_tabs_except(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭右侧标签页", "", has_right_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app, tab_idx]() { (void)close_doc_tabs_to_right_cmd(app, tab_idx); });
    ctx_menu_add(app, -1, "关闭全部标签页", "", has_any_closable ? 0 : ALGUI_MENU_ITEM_DISABLED,
        [&app]() { (void)close_all_closable_doc_tabs_cmd(app); });

    algui_menu_add_separator(m, -1);

    ctx_menu_add(app, -1, "S.保存工程", "Ctrl+S", 0,
        [&app]() { (void)save_current_project(app, false); });
    if (tab.kind != DocTabInfo::Kind::Diff) {
        ctx_menu_add(app, -1,
            tab.kind == DocTabInfo::Kind::Form ? "切换到对应代码页" : "切换到设计窗", "Ctrl+U", 0,
            [&app, tab_idx]() {
                select_doc_tab(app, tab_idx);
                switch_form_and_code_cmd(app);
            });
        ctx_menu_add(app, -1, "在左侧程序树中定位", "", 0,
            [&app, tab_idx]() { (void)locate_doc_tab_in_prog_tree(app, tab_idx); });
    }

    algui_menu_add_separator(m, -1);

    const std::string copy_title = tab.title;
    ctx_menu_add(app, -1, "复制标签标题", "", 0, [&app, copy_title]() {
        if (app.window && !copy_title.empty()) {
            alg_clipboard_set_text(app.window, copy_title.c_str());
            sync_status_and_title(app, ("已复制标签标题: " + copy_title).c_str());
        }
    });
    ctx_menu_add(app, -1, "打开工程所在目录", "", 0, [&app]() {
        open_project_folder_cmd(app);
    });

    return algui_menu_popup(m, wx, wy);
}


namespace {

std::string read_window_clipboard_utf8(alg_window win) {
    if (!win) return {};
    const int32_t need = alg_clipboard_get_text(win, nullptr, 0);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    const int32_t got = alg_clipboard_get_text(win, out.data(), need + 1);
    if (got <= 0) return {};
    out.resize(static_cast<size_t>(got));
    return out;
}

std::string read_prop_grid_row_display(alg_widget grid, int32_t row) {
    if (!grid || row < 0) return {};
    const int32_t need = algui_prop_grid_get_value(grid, row, nullptr, 0);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    const int32_t got = algui_prop_grid_get_value(grid, row, out.data(), need + 1);
    if (got <= 0) return {};
    out.resize(static_cast<size_t>(got));
    return out;
}

alg_widget prepare_window_context_menu(
    IdeApp& app, alg_window win,
    std::unordered_map<int32_t, std::function<void()>>*& out_actions) {
    out_actions = nullptr;
    if (!win) return 0;
    if (win == app.window) {
        alg_widget m = prepare_context_menu(app);
        if (m) out_actions = &app.ctx_actions;
        return m;
    }

    // 清理已关闭对话框留下的旧句柄（AlGUI 句柄带世代号，失效后 alg_widget_window 返回 0）
    for (auto it = app.win_ctx_menus.begin(); it != app.win_ctx_menus.end();) {
        if (!it->second.menu || alg_widget_window(it->second.menu) != it->first) {
            it = app.win_ctx_menus.erase(it);
        } else {
            ++it;
        }
    }

    auto& slot = app.win_ctx_menus[win];
    if (!slot.menu || alg_widget_window(slot.menu) != win) {
        alg_widget root = alg_window_root(win);
        if (!root) return 0;
        slot.menu = alg_widget_create_ex(root, ALGUI_CLASS_MENU, &kZeroRect);
        if (!slot.menu) return 0;
        alg_widget_set_font_size(slot.menu, 13.0f);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_ITEM_H, 22.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_SEP_H, 7.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_LEFT_W, 24.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(slot.menu, ALGUI_STYLE_MENU_PAD, 4.0f, ALG_STYLE_ANY_STATE);
        algui_menu_on_pick(slot.menu, [](alg_widget m, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            alg_window mw = alg_widget_window(m);
            auto wit = a.win_ctx_menus.find(mw);
            if (wit == a.win_ctx_menus.end()) return;
            auto ait = wit->second.actions.find(id);
            if (ait != wit->second.actions.end() && ait->second) {
                auto fn = std::move(ait->second);
                wit->second.actions.clear();
                fn();
            }
        }, &app);
    }

    algui_menu_close(slot.menu);
    algui_menu_clear(slot.menu);
    slot.actions.clear();
    style_ide_popup_menu(slot.menu, app.light_theme);
    out_actions = &slot.actions;
    return slot.menu;
}

int32_t add_window_menu_item(
    alg_widget menu, std::unordered_map<int32_t, std::function<void()>>& actions,
    const char* label, const char* shortcut, int32_t flags, std::function<void()> fn) {
    if (!menu) return -1;
    const int32_t id = algui_menu_add_item(menu, -1, label, flags);
    if (id >= 0) {
        if (shortcut && shortcut[0]) algui_menu_set_item_shortcut(menu, id, shortcut);
        if ((flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            actions[id] = std::move(fn);
        }
    }
    return id;
}

void add_edit_box_standard_menu_items(
    alg_widget menu, std::unordered_map<int32_t, std::function<void()>>& actions,
    alg_widget ed, bool include_copy_all) {
    alg_window win = alg_widget_window(ed);
    const bool readonly =
        alg_widget_style_number(ed, ALGUI_STYLE_READONLY, 0.0f, ALG_STYLE_ANY_STATE) != 0.0f;
    const bool password =
        alg_widget_style_number(ed, ALGUI_STYLE_PASSWORD, 0.0f, ALG_STYLE_ANY_STATE) != 0.0f;
    int32_t sel_a = 0;
    int32_t sel_b = 0;
    algui_edit_box_selection(ed, &sel_a, &sel_b);
    const bool has_sel = (sel_a != sel_b);
    const char* raw_txt = alg_widget_get_text(ed);
    const bool has_text = (raw_txt != nullptr && raw_txt[0] != '\0');
    const bool can_undo = !readonly && (algui_edit_box_can_undo(ed) != 0);
    const bool can_redo = !readonly && (algui_edit_box_can_redo(ed) != 0);
    const bool has_clip = (win != 0) && (alg_clipboard_get_text(win, nullptr, 0) > 0);

    add_window_menu_item(menu, actions, "撤销", "Ctrl+Z",
                         can_undo ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_undo(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "重做", "Ctrl+Y",
                         can_redo ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_redo(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    algui_menu_add_separator(menu, -1);

    add_window_menu_item(menu, actions, "剪切", "Ctrl+X",
                         (!readonly && !password && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_cut(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "复制", "Ctrl+C",
                         (!password && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_copy(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "粘贴", "Ctrl+V",
                         (!readonly && has_clip) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_paste(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    add_window_menu_item(menu, actions, "删除", "Del",
                         (!readonly && has_sel) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_delete(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    algui_menu_add_separator(menu, -1);

    add_window_menu_item(menu, actions, "全选", "Ctrl+A",
                         has_text ? 0 : ALGUI_MENU_ITEM_DISABLED,
                         [ed]() {
                             if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                 (void)algui_edit_box_select_all(ed);
                                 algui_edit_box_focus(ed);
                             }
                         });
    if (include_copy_all) {
        add_window_menu_item(menu, actions, "复制全部", "",
                             (!password && has_text) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                             [ed]() {
                                 if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                                     if (alg_window w = alg_widget_window(ed)) {
                                         const char* t = alg_widget_get_text(ed);
                                         (void)alg_clipboard_set_text(w, t ? t : "");
                                     }
                                     algui_edit_box_focus(ed);
                                 }
                             });
    }
}

struct PropRowCtxInfo {
    std::string name;
    std::string value;
    bool read_only = false;
    bool multiline_ellipsis = false;
    bool has_action = false;
    bool inline_editable = false;
    bool can_paste_value = false;
};

bool resolve_prop_grid_row_info(const IdeApp& app, int32_t row, PropRowCtxInfo& out) {
    if (!app.prop_grid || row < 0 || row >= algui_prop_grid_row_count(app.prop_grid)) return false;
    const uint32_t flags = algui_prop_grid_get_flags(app.prop_grid, row);
    out.read_only = (flags & ALGUI_PROP_FLAG_READ_ONLY) != 0u || app.debug_readonly || app.safe_view_only;

    if (static_cast<size_t>(row) < app.live_props.size()) {
        const auto& p = app.live_props[static_cast<size_t>(row)];
        const bool has_bind = static_cast<size_t>(row) < app.live_prop_bindings.size();
        const bool mixed = has_bind && app.live_prop_bindings[static_cast<size_t>(row)].mixed;
        out.name = p.name;
        out.value = (!mixed && !p.value_utf8.empty())
            ? p.value_utf8
            : read_prop_grid_row_display(app.prop_grid, row);
        out.multiline_ellipsis = is_prop_multiline_text_ellipsis(p);
        namespace abi = edk::abi;
        out.has_action = out.multiline_ellipsis || p.is_customize ||
                         p.kind == abi::PropertyKind::Font ||
                         p.kind == abi::PropertyKind::FileName ||
                         EdkFneHost::is_property_kind_blob_editable(p.kind) ||
                         p.kind == abi::PropertyKind::Color ||
                         p.kind == abi::PropertyKind::ColorBack ||
                         p.kind == abi::PropertyKind::ColorTrans;
        const bool text_or_num =
            p.index < 0 || out.multiline_ellipsis ||
            p.kind == abi::PropertyKind::Text ||
            p.kind == abi::PropertyKind::Int ||
            p.kind == abi::PropertyKind::Double ||
            p.kind == abi::PropertyKind::DateTime ||
            p.kind == abi::PropertyKind::FileName ||
            (p.kind == abi::PropertyKind::EditPickText && p.choices.empty());
        out.inline_editable = !out.read_only && text_or_num;
        out.can_paste_value = out.inline_editable;
        return true;
    }

    const char* nm = algui_prop_grid_row_name(app.prop_grid, row);
    out.name = nm ? nm : "";
    out.value = read_prop_grid_row_display(app.prop_grid, row);
    out.inline_editable = !out.read_only;
    out.can_paste_value = false;
    return true;
}

} // namespace


int32_t show_edit_box_context_menu(IdeApp& app, alg_widget edit_box, float wx, float wy) {
    if (!edit_box || alg_widget_kind_of(edit_box) != ALG_WIDGET_EDIT_BOX) return 0;
    alg_window win = alg_widget_window(edit_box);
    if (!win) return 0;
    std::unordered_map<int32_t, std::function<void()>>* actions = nullptr;
    alg_widget m = prepare_window_context_menu(app, win, actions);
    if (!m || !actions) return 0;

    if (wx < 0.0f || wy < 0.0f) {
        const alg_rect body = alg_widget_get_bounds(edit_box);
        alg_rect cr{};
        if (algui_edit_box_caret_rect(edit_box, &cr) != 0) {
            wx = body.x + cr.x;
            wy = body.y + cr.y + cr.h;
        } else {
            wx = body.x + 8.0f;
            wy = body.y + 20.0f;
        }
    }

    // 文本框右键菜单：更宽、条目更高、去掉空图标槽，快捷键统一右对齐
    alg_widget_set_font_size(m, 13.0f);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_WIDTH, 176.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_ITEM_H, 27.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_SEP_H, 9.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_LEFT_W, 10.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_PAD, 6.0f, ALG_STYLE_ANY_STATE);
    add_edit_box_standard_menu_items(m, *actions, edit_box, /*include_copy_all=*/true);
    return algui_menu_popup(m, wx, wy);
}


void attach_edit_box_context_menu(IdeApp& app, alg_widget edit_box) {
    if (!edit_box || alg_widget_kind_of(edit_box) != ALG_WIDGET_EDIT_BOX) return;
    alg_widget_set_style_number(edit_box, ALGUI_STYLE_SELECTION_KEEP_ON_BLUR, 1.0f, ALG_STYLE_ANY_STATE);
    algui_edit_box_on_context_menu(
        edit_box,
        [](alg_widget w, float wx, float wy, void* u) -> int32_t {
            return show_edit_box_context_menu(*static_cast<IdeApp*>(u), w, wx, wy);
        },
        &app);
}


void attach_edit_box_context_menus_recursive(IdeApp& app, alg_widget root) {
    if (!root) return;
    if (alg_widget_kind_of(root) == ALG_WIDGET_EDIT_BOX) {
        attach_edit_box_context_menu(app, root);
    }
    const int32_t n = alg_widget_child_count(root);
    for (int32_t i = 0; i < n; ++i) {
        attach_edit_box_context_menus_recursive(app, alg_widget_child_at(root, i));
    }
}


bool copy_prop_grid_row_value(IdeApp& app, int32_t row) {
    if (!app.window || !app.prop_grid) return false;
    PropRowCtxInfo info{};
    if (!resolve_prop_grid_row_info(app, row, info)) return false;
    if (alg_clipboard_set_text(app.window, info.value.c_str()) == 0) return false;
    sync_status_and_title(app, ("已复制属性「" + info.name + "」的值").c_str());
    return true;
}


int32_t show_prop_grid_context_menu(IdeApp& app, int32_t row, float wx, float wy) {
    if (!app.prop_grid || !app.window) return 0;
    PropRowCtxInfo info{};
    if (!resolve_prop_grid_row_info(app, row, info)) return 0;

    alg_widget m = prepare_context_menu(app);
    if (!m) return 0;

    const int32_t editing_row = algui_prop_grid_editing_row(app.prop_grid);
    alg_widget ed = (editing_row >= 0 && editing_row == row)
        ? algui_prop_grid_edit_box(app.prop_grid)
        : 0;

    if (wx < 0.0f || wy < 0.0f) {
        alg_rect rr{};
        if (ed != 0) {
            const alg_rect eb = alg_widget_get_bounds(ed);
            alg_rect cr{};
            if (algui_edit_box_caret_rect(ed, &cr) != 0) {
                wx = eb.x + cr.x;
                wy = eb.y + cr.y + cr.h;
            } else {
                wx = eb.x + 8.0f;
                wy = eb.y + eb.h;
            }
        } else if (algui_prop_grid_row_rect(app.prop_grid, row, &rr) != 0) {
            wx = rr.x + algui_prop_grid_name_column_width(app.prop_grid) + 12.0f;
            wy = rr.y + rr.h;
        } else {
            const alg_rect gb = alg_widget_get_bounds(app.prop_grid);
            wx = gb.x + 48.0f;
            wy = gb.y + 24.0f;
        }
    }

    if (ed != 0) {
        // 正在行内编辑属性值：提供完整编辑框右键操作 + 整行属性快捷项
        add_edit_box_standard_menu_items(m, app.ctx_actions, ed, /*include_copy_all=*/false);
        algui_menu_add_separator(m, -1);

        const std::string copy_name = info.name;
        const std::string fallback_full = info.value;
        const bool is_long_prop = info.multiline_ellipsis;
        ctx_menu_add(app, -1, "复制属性值", "", 0, [&app, ed, copy_name, fallback_full, is_long_prop]() {
            std::string val;
            if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) {
                const char* cur = alg_widget_get_text(ed);
                val = cur ? cur : "";
                // 若未修改且属于长文本属性，优先复制完整未截断值
                if (is_long_prop && !fallback_full.empty() &&
                    val == format_prop_single_line_preview(fallback_full)) {
                    val = fallback_full;
                }
            } else {
                val = fallback_full;
            }
            if (app.window) {
                (void)alg_clipboard_set_text(app.window, val.c_str());
                sync_status_and_title(app, ("已复制属性「" + copy_name + "」的值").c_str());
            }
            if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) algui_edit_box_focus(ed);
        });
        ctx_menu_add(app, -1, "复制属性名", "",
                     copy_name.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                     [&app, ed, copy_name]() {
                         if (app.window && !copy_name.empty()) {
                             (void)alg_clipboard_set_text(app.window, copy_name.c_str());
                             sync_status_and_title(app, ("已复制属性名「" + copy_name + "」").c_str());
                         }
                         if (alg_widget_kind_of(ed) == ALG_WIDGET_EDIT_BOX) algui_edit_box_focus(ed);
                     });
        if (info.multiline_ellipsis && !info.read_only) {
            algui_menu_add_separator(m, -1);
            ctx_menu_add(app, -1, "编辑长文本 / 导入文本...", "", 0, [&app, row]() {
                if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
                handle_prop_grid_action(app, row);
            });
        }
        return algui_menu_popup(m, wx, wy);
    }

    // 非行内编辑态：提供属性值/属性名复制、粘贴属性值与打开编辑器
    const std::string copy_name = info.name;
    const std::string copy_val = info.value;
    const bool has_clip = alg_clipboard_get_text(app.window, nullptr, 0) > 0;

    ctx_menu_add(app, -1, "复制属性值", "Ctrl+C",
                 copy_val.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                 [&app, copy_name, copy_val]() {
                     if (app.window) {
                         (void)alg_clipboard_set_text(app.window, copy_val.c_str());
                         sync_status_and_title(app, ("已复制属性「" + copy_name + "」的值").c_str());
                     }
                 });
    ctx_menu_add(app, -1, "复制属性名", "",
                 copy_name.empty() ? ALGUI_MENU_ITEM_DISABLED : 0,
                 [&app, copy_name]() {
                     if (app.window && !copy_name.empty()) {
                         (void)alg_clipboard_set_text(app.window, copy_name.c_str());
                         sync_status_and_title(app, ("已复制属性名「" + copy_name + "」").c_str());
                     }
                 });
    ctx_menu_add(app, -1, "粘贴属性值", "",
                 (info.can_paste_value && has_clip) ? 0 : ALGUI_MENU_ITEM_DISABLED,
                 [&app, row, copy_name, is_multi = info.multiline_ellipsis]() {
                     std::string clip = read_window_clipboard_utf8(app.window);
                     if (clip.empty()) return;
                     if (is_multi) {
                         const bool win32_crlf = (active_designer(app).kind() == DesignerKind::Win32);
                         clip = normalize_prop_text_newlines(clip, win32_crlf);
                     } else {
                         const size_t nl = clip.find_first_of("\r\n");
                         if (nl != std::string::npos) clip.resize(nl);
                     }
                     if (apply_prop_grid_value_change(app, row, clip, ALGUI_PROP_COLOR_UNSET)) {
                         sync_status_and_title(app, ("已粘贴到属性「" + copy_name + "」").c_str());
                     }
                 });

    if (info.inline_editable || (info.has_action && !info.read_only)) {
        algui_menu_add_separator(m, -1);
    }
    if (info.inline_editable) {
        ctx_menu_add(app, -1, "编辑属性值", "F2", 0, [&app, row]() {
            if (app.prop_grid) (void)algui_prop_grid_begin_edit(app.prop_grid, row);
        });
    }
    if (info.has_action && !info.read_only) {
        const char* act_label = info.multiline_ellipsis ? "编辑长文本 / 导入文本..." : "打开属性设置...";
        ctx_menu_add(app, -1, act_label, "", 0, [&app, row]() {
            handle_prop_grid_action(app, row);
        });
    }

    return algui_menu_popup(m, wx, wy);
}


} // namespace easycore_ide
