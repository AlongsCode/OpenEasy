#include "ide_commands_internal.hpp"
#include "ide_designer_provider.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace easycore_ide {

// ---- 断点 / 书签 / 导航历史 / 文档定位栏 / 整体搜寻命令 ------------------------

void toggle_breakpoint_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    if (r < 0 || r >= rc) r = 0;
    const uint32_t cur = algui_code_editor_row_flags(ed, r);
    const bool already_set = (cur & ALGUI_CODE_ROW_BREAKPOINT) != 0;
    if (!already_set) {
        const bool is_stmt = algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_NONE;
        const char* cell0 = algui_code_editor_cell_text(ed, r, 0);
        std::string_view sv = cell0 ? std::string_view(cell0) : std::string_view{};
        while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
        if (!is_stmt || sv.empty() || sv.front() == '\'') {
            sync_status_and_title(app, "只能在可执行语句行设置断点");
            return;
        }
    }
    const uint32_t next = cur ^ ALGUI_CODE_ROW_BREAKPOINT;
    algui_code_editor_set_row_flags(ed, r, next);
    const bool set = (next & ALGUI_CODE_ROW_BREAKPOINT) != 0;
    sync_live_breakpoint_for_row(app, ed, r, set);
    const std::string msg = std::string(set ? "已设置断点: 第 " : "已移除断点: 第 ") +
                            std::to_string(r + 1) + " 行";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void clear_all_breakpoints_cmd(IdeApp& app, alg_widget ed) {
    int32_t cleared = 0;
    auto clear_ed = [&](alg_widget w) {
        if (!w) return;
        const int32_t rc = algui_code_editor_row_count(w);
        for (int32_t r = 0; r < rc; ++r) {
            const uint32_t fl = algui_code_editor_row_flags(w, r);
            if (fl & ALGUI_CODE_ROW_BREAKPOINT) {
                algui_code_editor_set_row_flags(w, r, fl & ~ALGUI_CODE_ROW_BREAKPOINT);
                sync_live_breakpoint_for_row(app, w, r, false);
                ++cleared;
            }
        }
    };
    bool hit_ed = false;
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor) {
            clear_ed(d.editor);
            if (d.editor == ed) hit_ed = true;
        }
    }
    if (ed && !hit_ed) clear_ed(ed);
    clear_all_debug_breakpoint_conditions(app);
    const std::string msg = "已清除全部代码页断点（共 " + std::to_string(cleared) + " 处）";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void toggle_bookmark_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return;
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    if (r < 0 || r >= rc) r = 0;
    const uint32_t next = algui_code_editor_row_flags(ed, r) ^ ALGUI_CODE_ROW_BOOKMARK;
    algui_code_editor_set_row_flags(ed, r, next);
    const bool set = (next & ALGUI_CODE_ROW_BOOKMARK) != 0;
    const std::string msg = std::string(set ? "已设置书签: 第 " : "已取消书签: 第 ") +
                            std::to_string(r + 1) + " 行";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


core::IdeNavLocation capture_current_nav_location(const IdeApp& app) {
    core::IdeNavLocation loc{};
    if (!app.doc_tabs || app.doc_list.empty()) return loc;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    if (sel < 0 || static_cast<size_t>(sel) >= app.doc_list.size()) return loc;
    const auto& tab = app.doc_list[static_cast<size_t>(sel)];
    loc.tab_key = tab.key;
    loc.asm_index = tab.asm_index;
    if (tab.kind == DocTabInfo::Kind::Form) {
        loc.form_index = tab.form_index >= 0 ? tab.form_index : std::max<int32_t>(0, app.active_form_index);
        const auto& units = active_designer(app).units(app);
        if (app.selected_live_unit < units.size()) {
            loc.unit_id = units[app.selected_live_unit].id;
        }
    } else {
        loc.form_index = -1;
        alg_widget ce = tab.editor ? tab.editor : app.code_editor;
        if (ce) {
            int32_t r = -1, c = 0;
            if (algui_code_editor_active_cell(ce, &r, &c) && r >= 0) {
                loc.row = r;
                loc.col = std::max(0, c);
            } else if (app.last_caret_row >= 0) {
                loc.row = app.last_caret_row;
                loc.col = std::max(0, app.last_caret_col);
            } else {
                loc.row = 0;
                loc.col = 0;
            }
        }
    }
    return loc;
}


void bind_active_locate_bar(IdeApp& app, int32_t tab_idx) {
    if (tab_idx < 0 && app.doc_tabs) tab_idx = algui_tab_selected(app.doc_tabs);
    if (tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size() &&
        app.doc_list[static_cast<size_t>(tab_idx)].nav_obj_cb != 0 &&
        app.doc_list[static_cast<size_t>(tab_idx)].nav_sub_cb != 0) {
        app.locate_obj_cb = app.doc_list[static_cast<size_t>(tab_idx)].nav_obj_cb;
        app.locate_sub_cb = app.doc_list[static_cast<size_t>(tab_idx)].nav_sub_cb;
        return;
    }
    for (const auto& d : app.doc_list) {
        if (d.nav_obj_cb != 0 && d.nav_sub_cb != 0) {
            app.locate_obj_cb = d.nav_obj_cb;
            app.locate_sub_cb = d.nav_sub_cb;
            return;
        }
    }
    app.locate_obj_cb = 0;
    app.locate_sub_cb = 0;
}


void mount_doc_nav_bar(IdeApp& app, alg_widget page, DocTabInfo& info) {
    if (!page || !app.engine) return;
    alg_widget host = algui::column(algui::Ui(page)).gap(0.0f).handle();
    algui::layout_item(host).height(20.0f);
    auto doc = std::make_shared<algui::DeclDoc>(mount_decl_panel(app.engine, host, kLocateBarJson));
    // 头栏底部 1px 细线：用 algui.row（自定义绘制背景）而不是空 label（Label 不画背景且空文本直接返回）
    alg_widget bline = algui::row(algui::Ui(page)).handle();
    alg_widget_set_style_number(bline, ALG_STYLE_PADDING_X, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bline, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bline, ALG_STYLE_BORDER_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(bline, ALG_STYLE_BACKGROUND,
        app.light_theme ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
    alg_widget_set_style_string(bline, ALGUI_STYLE_ALIGN_SELF, "stretch", ALG_STYLE_ANY_STATE);
    algui::layout_item(bline).height(1.0f);
    info.nav_bottom_line = bline;
    if (!doc->ok() || doc->warning_count() > 0) app.decl_zero_diag = false;
    alg_widget obj_cb = doc->find("loc_obj");
    alg_widget sub_cb = doc->find("loc_sub");
    if (obj_cb) {
        algui_combo_box_on_change(obj_cb, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.locate_syncing || a.empty_workspace || id < 0 ||
                static_cast<size_t>(id) >= a.locate_obj_keys.size()) return;
            const std::string& key = a.locate_obj_keys[static_cast<size_t>(id)];
            if (key.empty()) return;
            open_doc_by_key(a, key, a.locate_obj_asm_idx[static_cast<size_t>(id)]);
        }, &app);
    }
    if (sub_cb) {
        alg_widget_set_style_number(sub_cb, ALGUI_STYLE_COMBO_POPUP_ITEMS, 12.0f, ALG_STYLE_ANY_STATE);
        alg_widget_set_style_number(sub_cb, ALGUI_STYLE_COMBO_POPUP_H, 320.0f, ALG_STYLE_ANY_STATE);
        algui_combo_box_on_dropdown(sub_cb, [](alg_widget, void* u) -> int32_t {
            auto& a = *static_cast<IdeApp*>(u);
            if (!a.empty_workspace && a.locate_sub_is_events && is_active_tab_form(a)) {
                refresh_locate_toolbar(a);
            }
            return 0;
        }, &app);
        algui_combo_box_on_change(sub_cb, [](alg_widget w, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.locate_syncing || a.empty_workspace || id < 0) return;
            if (a.locate_sub_is_events) {
                if (id == 0) return;
                const size_t ev_i = static_cast<size_t>(id - 1);
                if (ev_i < a.locate_sub_events.size()) {
                    const auto ev = a.locate_sub_events[ev_i];
                    if (!ev.is_separator) {
                        a.nav_history.push_before_jump(capture_current_nav_location(a));
                        if (a.fne_host.core_loaded() &&
                            a.locate_sub_unit_idx < active_designer(a).units(a).size()) {
                            (void)open_or_create_unit_event(a, a.locate_sub_unit_idx, ev);
                        } else {
                            const std::string fname = a.form_title.empty() ? std::string("_启动窗口") : a.form_title;
                            const std::string hname = core::event_handler_name(fname, ev.name);
                            const std::string blk = core::build_event_handler_sub_source(fname, ev, a.sdk_meta);
                            (void)focus_or_append_event_handler(a, hname, blk);
                        }
                        return;
                    }
                }
                a.locate_syncing = true;
                algui_combo_box_set_selected(w, 0);
                a.locate_syncing = false;
                return;
            }
            if (static_cast<size_t>(id) >= a.locate_sub_rows.size()) return;
            const int32_t target_row = a.locate_sub_rows[static_cast<size_t>(id)];
            a.nav_history.push_before_jump(capture_current_nav_location(a));
            if (target_row < 0) {
                select_doc_tab(a, 1);
                return;
            }
            if (alg_widget ce = a.active_code_editor()) {
                algui_code_editor_scroll_to_row(ce, target_row);
                algui_code_editor_focus_cell(ce, target_row, 0, 0);
                alg_widget_set_focus(ce);
            }
        }, &app);
    }
    info.nav_host = host;
    info.nav_obj_cb = obj_cb;
    info.nav_sub_cb = sub_cb;
    info.nav_doc = std::move(doc);
}


bool apply_nav_location(IdeApp& app, const core::IdeNavLocation& loc) {
    if (!loc.valid()) return false;
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    if (nav_location_is_form(loc)) {
        if (loc.form_index >= 0 && app.has_loaded_project &&
            static_cast<size_t>(loc.form_index) < app.project_doc.raw.resource.forms.size()) {
            open_or_focus_form_tab(app, static_cast<size_t>(loc.form_index));
        } else {
            select_doc_tab(app, 0);
        }
        const auto& designer = active_designer(app);
        if (designer.is_ready(app)) {
            const auto& units = designer.units(app);
            size_t found = 0;
            if (loc.unit_id != 0u) {
                for (size_t i = 0; i < units.size(); ++i) {
                    if (units[i].id == loc.unit_id) { found = i; break; }
                }
            }
            if (found > 0) select_designer_units(app, {found}, found);
            else select_designer_units(app, {}, 0);
        }
        return true;
    }
    if (!loc.tab_key.empty()) {
        open_doc_by_key(app, loc.tab_key, loc.asm_index);
    }
    if (is_active_tab_form(app)) return false;
    if (alg_widget ce = app.active_code_editor()) {
        const int32_t rc = algui_code_editor_row_count(ce);
        if (rc > 0) {
            const int32_t r = std::clamp(loc.row, 0, rc - 1);
            const int32_t c = std::clamp(loc.col, 0, 4);
            algui_code_editor_scroll_to_row(ce, r);
            algui_code_editor_focus_cell(ce, r, c, 0);
            alg_widget_set_focus(ce);
        }
        return true;
    }
    return false;
}


bool nav_go_back_cmd(IdeApp& app) {
    core::IdeNavLocation target;
    if (!app.nav_history.go_back(capture_current_nav_location(app), target)) {
        sync_status_and_title(app, "已到达导航历史起点");
        return false;
    }
    if (apply_nav_location(app, target)) {
        const std::string msg = nav_location_is_form(target)
            ? "已向后导航到设计窗"
            : ("已向后导航: 第 " + std::to_string(target.row + 1) + " 行");
        sync_status_and_title(app, msg.c_str());
        return true;
    }
    return false;
}


bool nav_go_forward_cmd(IdeApp& app) {
    core::IdeNavLocation target;
    if (!app.nav_history.go_forward(capture_current_nav_location(app), target)) {
        sync_status_and_title(app, "已到达导航历史终点");
        return false;
    }
    if (apply_nav_location(app, target)) {
        const std::string msg = nav_location_is_form(target)
            ? "已向前导航到设计窗"
            : ("已向前导航: 第 " + std::to_string(target.row + 1) + " 行");
        sync_status_and_title(app, msg.c_str());
        return true;
    }
    return false;
}


bool jump_to_definition_cmd(IdeApp& app) {
    if (is_active_tab_form(app)) {
        sync_status_and_title(app, "请在代码页中按 Ctrl+B 跳转到符号定义");
        return false;
    }
    alg_widget ce = app.active_code_editor();
    if (!ce) return false;
    int32_t r = -1, c = 0;
    if (!algui_code_editor_active_cell(ce, &r, &c) || r < 0) {
        r = app.last_caret_row;
        c = std::max(0, app.last_caret_col);
    }
    if (r < 0) {
        sync_status_and_title(app, "当前位置没有可跳转的符号");
        return false;
    }
    return jump_to_definition_at_row(app, ce, r, c);
}


bool jump_bookmark_cmd(IdeApp& app, alg_widget ed, bool forward) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return false;
    const int32_t rc = algui_code_editor_row_count(ed);
    if (rc <= 0) return false;
    int32_t cur = 0, c = 0;
    if (!algui_code_editor_active_cell(ed, &cur, &c) || cur < 0 || cur >= rc) {
        cur = forward ? -1 : 0;
    }
    const int32_t step = forward ? 1 : -1;
    for (int32_t k = 1; k <= rc; ++k) {
        const int32_t r = ((cur + step * k) % rc + rc) % rc;
        if ((algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_BOOKMARK) != 0) {
            if (r != cur) {
                app.nav_history.push_before_jump(capture_current_nav_location(app));
            }
            algui_code_editor_scroll_to_row(ed, r);
            algui_code_editor_focus_cell(ed, r, 0, 0);
            const std::string msg = std::string(forward ? "已跳转到后书签: 第 " : "已跳转到前书签: 第 ") +
                                    std::to_string(r + 1) + " 行";
            log_out(app, ALG_CONSOLE_INFO, msg);
            sync_status_and_title(app, msg.c_str());
            return true;
        }
    }
    sync_status_and_title(app, "当前代码页尚未设置书签 (Ctrl+F2 / Ctrl+F6)");
    return false;
}


void clear_all_bookmarks_cmd(IdeApp& app, alg_widget ed) {
    if (!ed) ed = app.active_code_editor();
    if (!ed) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t cleared = 0;
    for (int32_t r = 0; r < rc; ++r) {
        const uint32_t fl = algui_code_editor_row_flags(ed, r);
        if (fl & ALGUI_CODE_ROW_BOOKMARK) {
            algui_code_editor_set_row_flags(ed, r, fl & ~ALGUI_CODE_ROW_BOOKMARK);
            ++cleared;
        }
    }
    const std::string msg = "已清除当前代码页全部书签（共 " + std::to_string(cleared) + " 处）";
    log_out(app, ALG_CONSOLE_INFO, msg);
    sync_status_and_title(app, msg.c_str());
}


void jump_to_search_hit(IdeApp& app, size_t hit_index) {
    if (hit_index >= app.global_search_hits.size()) return;
    app.nav_history.push_before_jump(capture_current_nav_location(app));
    const SearchHit hit = app.global_search_hits[hit_index];
    if (hit.form_index >= 0) {
        open_or_focus_form_tab(app, static_cast<size_t>(hit.form_index));
        if (hit.unit_id != 0u && app.fne_host.core_loaded()) {
            const auto& units = active_designer(app).units(app);
            for (size_t i = 0; i < units.size(); ++i) {
                if (units[i].id == hit.unit_id) {
                    select_designer_units(app, {i}, i);
                    break;
                }
            }
        }
        sync_status_and_title(app, ("已定位搜寻结果: " + hit.location).c_str());
        return;
    }
    if (!hit.tab_key.empty()) {
        open_doc_by_key(app, hit.tab_key, hit.asm_index);
        if (alg_widget ce = app.active_code_editor()) {
            const int32_t rc = algui_code_editor_row_count(ce);
            int32_t target_r = hit.row;
            int32_t target_c = std::clamp(hit.col, 0, 4);
            if (target_r < 0 || target_r >= rc) {
                // 未打开页签首次定位：按命中内容/关键词在刚载入的编辑器行中精确匹配
                const std::string needle = !app.last_find_query.empty() ? app.last_find_query : hit.line_text;
                int32_t best_r = -1;
                for (int32_t r = 0; r < rc; ++r) {
                    const std::string sum = format_code_editor_row_summary(ce, r);
                    if (!hit.line_text.empty() && sum.find(hit.line_text) != std::string::npos) {
                        best_r = r;
                        break;
                    }
                    if (best_r < 0 && !needle.empty()) {
                        for (int32_t col = 0; col < 5; ++col) {
                            const char* txt = algui_code_editor_cell_text(ce, r, col);
                            int32_t s = 0, e = 0;
                            if (txt && txt[0] &&
                                algui_find_text_utf8(txt, 0, needle.c_str(), ALG_FR_DOWN, &s, &e)) {
                                best_r = r;
                                target_c = col;
                                break;
                            }
                        }
                    }
                }
                target_r = best_r >= 0 ? best_r : 0;
            }
            if (target_r >= 0 && target_r < rc) {
                algui_code_editor_fold_all(ce, 0);
                algui_code_editor_scroll_to_row(ce, target_r);
                algui_code_editor_focus_cell(ce, target_r, target_c, 0);
                alg_widget_set_focus(ce);
            }
        }
        sync_status_and_title(app, ("已定位搜寻结果: " + hit.location).c_str());
    }
}


size_t run_project_global_search(IdeApp& app, const std::string& query, int32_t scope,
                                 bool match_case, bool auto_expand, bool to_out2) {
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    if (query.empty()) {
        update_search_results_summary(app);
        return 0u;
    }

    app.last_find_query = query;
    app.last_find_flags = ALG_FR_DOWN | (match_case ? ALG_FR_MATCHCASE : 0u);
    {
        auto it = std::find(app.recent_search_queries.begin(), app.recent_search_queries.end(), query);
        if (it != app.recent_search_queries.end()) app.recent_search_queries.erase(it);
        app.recent_search_queries.insert(app.recent_search_queries.begin(), query);
        if (app.recent_search_queries.size() > 16u) app.recent_search_queries.resize(16u);
    }

    const uint32_t flags = ALG_FR_DOWN | (match_case ? ALG_FR_MATCHCASE : 0u);
    auto text_matches = [&](const std::string& hay) -> bool {
        if (hay.empty()) return false;
        int32_t s = 0, e = 0;
        return algui_find_text_utf8(hay.c_str(), 0, query.c_str(), flags, &s, &e) != 0;
    };

    auto push_hit = [&](SearchHit h) {
        if (app.global_search_hits.size() >= 1000u) return;
        app.global_search_hits.push_back(std::move(h));
    };

    auto scan_open_code_tab = [&](const DocTabInfo& tab, int32_t row_begin, int32_t row_end,
                                  const char* kind_label) {
        if (!tab.editor) return;
        if (auto_expand) algui_code_editor_fold_all(tab.editor, 0);
        const int32_t rc = algui_code_editor_row_count(tab.editor);
        const int32_t r0 = std::max<int32_t>(0, row_begin);
        const int32_t r1 = (row_end < 0 || row_end > rc) ? rc : row_end;
        for (int32_t r = r0; r < r1; ++r) {
            int32_t hit_col = -1;
            for (int32_t col = 0; col < 5; ++col) {
                const char* txt = algui_code_editor_cell_text(tab.editor, r, col);
                int32_t s = 0, e = 0;
                if (txt && txt[0] && algui_find_text_utf8(txt, 0, query.c_str(), flags, &s, &e)) {
                    hit_col = col;
                    break;
                }
            }
            if (hit_col >= 0) {
                SearchHit h;
                h.tab_key = tab.key;
                h.asm_index = tab.asm_index;
                h.row = r;
                h.col = hit_col;
                h.location = tab.title + "(" + std::to_string(r + 1) + ")";
                h.line_text = format_code_editor_row_summary(tab.editor, r);
                h.kind = kind_label;
                push_hit(std::move(h));
            }
        }
    };

    auto scan_formatted_source = [&](const std::string& tab_key, int32_t asm_idx,
                                     const std::string& title, const std::string& src,
                                     const char* kind_label) {
        std::istringstream iss(src);
        std::string line;
        int32_t line_no = 0;
        while (std::getline(iss, line)) {
            ++line_no;
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
            if (!text_matches(line)) continue;
            std::string trimmed = line;
            size_t lead = 0;
            while (lead < trimmed.size() && (trimmed[lead] == ' ' || trimmed[lead] == '\t')) ++lead;
            if (lead > 0) trimmed.erase(0, lead);
            SearchHit h;
            h.tab_key = tab_key;
            h.asm_index = asm_idx;
            h.row = -1;
            h.location = title + "(第 " + std::to_string(line_no) + " 行)";
            h.line_text = std::move(trimmed);
            h.kind = kind_label;
            push_hit(std::move(h));
        }
    };

    auto find_open_tab = [&](const std::string& key) -> const DocTabInfo* {
        for (const auto& d : app.doc_list) {
            if (d.kind == DocTabInfo::Kind::Code && d.key == key && d.editor != 0) return &d;
        }
        return nullptr;
    };

    // scope: 0=整个程序, 1=仅当前程序集, 2=仅当前子程序, 3=所有窗口与组件属性, 4=全局变量与常量表
    if (scope == 1 || scope == 2) {
        alg_widget ce = commands_detail::ensure_code_editor_for_find(app, 0);
        const DocTabInfo* cur_tab = nullptr;
        for (const auto& d : app.doc_list) {
            if (d.editor == ce) { cur_tab = &d; break; }
        }
        if (cur_tab && cur_tab->editor) {
            int32_t r0 = 0, r1 = -1;
            if (scope == 2) {
                int32_t ar = 0, ac = 0;
                (void)algui_code_editor_active_cell(cur_tab->editor, &ar, &ac);
                const int32_t rc = algui_code_editor_row_count(cur_tab->editor);
                ar = std::clamp(ar, 0, std::max(0, rc - 1));
                int32_t sub_start = 0;
                for (int32_t r = ar; r >= 0; --r) {
                    if (algui_code_editor_row_decl_kind(cur_tab->editor, r) == ALGUI_CODE_DECL_SUB) {
                        sub_start = r;
                        break;
                    }
                }
                int32_t sub_end = rc;
                for (int32_t r = sub_start + 1; r < rc; ++r) {
                    const int32_t dk = algui_code_editor_row_decl_kind(cur_tab->editor, r);
                    if (dk == ALGUI_CODE_DECL_SUB || dk == ALGUI_CODE_DECL_ASSEMBLY || dk == ALGUI_CODE_DECL_CLASS) {
                        sub_end = r;
                        break;
                    }
                }
                r0 = sub_start;
                r1 = sub_end;
            }
            scan_open_code_tab(*cur_tab, r0, r1, scope == 2 ? "当前子程序" : "当前代码页");
        }
    } else {
        if (scope == 0) {
            if (app.has_loaded_project) {
                const auto& asms = app.project_doc.raw.program.assemblies;
                for (size_t i = 0; i < asms.size(); ++i) {
                    const std::string key = (i == 0) ? "code:main" : ("code:asm:" + std::to_string(i));
                    const std::string title = asms[i].name.empty() ? ("程序集" + std::to_string(i + 1)) : asms[i].name;
                    if (const auto* tab = find_open_tab(key)) {
                        scan_open_code_tab(*tab, 0, -1, asms[i].IsClass() ? "类模块" : "程序集");
                    } else {
                        const std::string src = ec::core::format_assembly_source(app.project_doc.raw, i, &app.sdk_meta);
                        scan_formatted_source(key, static_cast<int32_t>(i), title, src,
                                              asms[i].IsClass() ? "类模块" : "程序集");
                    }
                }
            } else if (app.doc_list.size() > 1 && app.doc_list[1].editor) {
                scan_open_code_tab(app.doc_list[1], 0, -1, "程序集");
            }
        }
        if ((scope == 0 || scope == 4) && app.has_loaded_project) {
            auto scan_table = [&](const char* key, const char* title, const char* kind_lbl,
                                  const std::string& formatted) {
                if (const auto* tab = find_open_tab(key)) {
                    scan_open_code_tab(*tab, 0, -1, kind_lbl);
                } else if (!formatted.empty()) {
                    scan_formatted_source(key, -1, title, formatted, kind_lbl);
                }
            };
            if (!app.project_doc.raw.program.globals.empty() || find_open_tab("code:globals")) {
                scan_table("code:globals", "全局变量表", "全局变量",
                           ec::core::format_globals_source(app.project_doc.raw, &app.sdk_meta));
            }
            if (!app.project_doc.raw.resource.constants.empty() || find_open_tab("code:constants")) {
                const size_t before_hits = app.global_search_hits.size();
                scan_table("code:constants", "常量表", "常量",
                           ec::core::format_constants_source(app.project_doc.raw, edk::ids::ResourceKind::Constant));
                // 长文本常量以 <文本长度: N> 折叠显示，额外检索其原始多行文本内容
                const auto* open_ctab = find_open_tab("code:constants");
                std::unordered_set<std::string> matched_const_names;
                for (size_t hi = before_hits; hi < app.global_search_hits.size(); ++hi) {
                    if (open_ctab && app.global_search_hits[hi].row >= 0) {
                        if (const char* cn = algui_code_editor_cell_text(open_ctab->editor, app.global_search_hits[hi].row, 0)) {
                            matched_const_names.insert(cn);
                        }
                    }
                }
                int32_t const_row = 0;
                for (const auto& rc : app.project_doc.raw.resource.constants) {
                    if (rc.hidden || rc.kind != edk::ids::ResourceKind::Constant) continue;
                    const int32_t cur_r = const_row++;
                    if (rc.decodedValue.kind != eobjparse::sections::ConstantValue::Kind::Text) continue;
                    const std::string full = ec::core::strip_nul(rc.decodedValue.text);
                    if (!core::constant_text_uses_length_placeholder(full)) continue;
                    if (matched_const_names.count(rc.name) || !text_matches(full)) continue;
                    SearchHit h;
                    h.tab_key = "code:constants";
                    h.asm_index = -1;
                    h.row = open_ctab ? cur_r : -1;
                    h.col = 1;
                    h.location = "常量表(#" + rc.name + ")";
                    h.line_text = ".常量 " + rc.name + ", <文本长度: " + std::to_string(full.size()) + ">";
                    h.kind = "常量";
                    push_hit(std::move(h));
                }
            }
            if (!app.project_doc.raw.program.dataTypes.empty() || find_open_tab("code:datatypes")) {
                scan_table("code:datatypes", "自定义数据类型", "数据类型",
                           ec::core::format_datatypes_source(app.project_doc.raw, &app.sdk_meta));
            }
            if (!app.project_doc.raw.program.dllCommands.empty() || find_open_tab("code:dll")) {
                scan_table("code:dll", "动态库命令表", "动态库命令",
                           ec::core::format_dll_commands_source(app.project_doc.raw, &app.sdk_meta));
            }
        }
        if ((scope == 0 || scope == 3) && app.has_loaded_project) {
            (void)sync_all_forms_to_doc(app);
            const auto& forms = app.project_doc.raw.resource.forms;
            for (size_t fi = 0; fi < forms.size(); ++fi) {
                const auto& f = forms[fi];
                const std::string fname = f.name.empty() ? ("窗口" + std::to_string(fi)) : f.name;
                if (text_matches(fname) || text_matches(f.remark)) {
                    SearchHit h;
                    h.form_index = static_cast<int32_t>(fi);
                    h.location = fname + ":1";
                    h.line_text = f.remark.empty() ? ("窗口 " + fname) : (fname + " — " + f.remark);
                    h.kind = "窗口";
                    push_hit(std::move(h));
                }
                for (const auto& u : f.units) {
                    if (text_matches(u.name) || text_matches(u.remark) || text_matches(u.tag)) {
                        SearchHit h;
                        h.form_index = static_cast<int32_t>(fi);
                        h.unit_id = u.id;
                        h.location = fname + "." + u.name;
                        h.line_text = u.name + "  [" + std::to_string(u.left) + "," + std::to_string(u.top) + " " +
                                      std::to_string(u.width) + "×" + std::to_string(u.height) + "]" +
                                      (u.remark.empty() ? "" : ("  " + u.remark));
                        h.kind = "窗口组件";
                        push_hit(std::move(h));
                    }
                }
                for (const auto& m : f.menus) {
                    if (text_matches(m.caption) || text_matches(m.name) || text_matches(m.remark)) {
                        SearchHit h;
                        h.form_index = static_cast<int32_t>(fi);
                        h.location = fname + ".菜单." + (m.name.empty() ? m.caption : m.name);
                        h.line_text = m.caption + (m.name.empty() ? "" : (" (" + m.name + ")"));
                        h.kind = "窗口菜单";
                        push_hit(std::move(h));
                    }
                }
            }
        }
    }

    if (app.sym_list) {
        algui::ListView lv(app.sym_list);
        for (const auto& h : app.global_search_hits) {
            const char* cells[3] = {h.location.c_str(), h.line_text.c_str(), h.kind.c_str()};
            lv.add_row(cells, 3);
        }
        if (!app.global_search_hits.empty()) algui_list_view_set_selected(app.sym_list, 0);
    }
    update_search_results_summary(app);

    const char* bucket = to_out2 ? "搜寻2" : "搜寻1";
    log_out(app, ALG_CONSOLE_INFO,
            std::string("[") + bucket + "] 整体搜寻 “" + query + "”，共找到 " +
                std::to_string(app.global_search_hits.size()) + " 处匹配：");
    const size_t log_cap = std::min<size_t>(app.global_search_hits.size(), 80u);
    for (size_t i = 0; i < log_cap; ++i) {
        const auto& h = app.global_search_hits[i];
        log_out(app, ALG_CONSOLE_INFO, "  [" + h.kind + "] " + h.location + ": " + h.line_text);
    }
    if (app.global_search_hits.size() > log_cap) {
        log_out(app, ALG_CONSOLE_INFO,
                "  ...其余 " + std::to_string(app.global_search_hits.size() - log_cap) +
                    " 处请直接在「查找符号结果」面板查看并双击跳转");
    }

    if (app.dock && app.slot_sym) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_sym, true).select(app.slot_sym);
    }
    sync_status_and_title(app,
        ("整体搜寻 “" + query + "”: 共 " + std::to_string(app.global_search_hits.size()) +
         " 处匹配（双击结果可跳转）").c_str());
    return app.global_search_hits.size();
}

} // namespace easycore_ide
