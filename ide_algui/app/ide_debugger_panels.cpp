#include "ide_debugger_ui_internal.hpp"
#include "dialogs_debug.h"
#include "dialogs_ide.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide {

void sync_thread_selector(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->stk_thread) return;
    const bool paused = dbg->session.is_paused();
    int32_t index = -1;
    for (size_t i = 0; i < dbg->threads.size(); ++i)
        if (dbg->threads[i].tid == dbg->view_tid) index = static_cast<int32_t>(i);
    algui_combo_box_set_selected(dbg->stk_thread, index);
    alg_widget_set_enabled(dbg->stk_thread, paused && dbg->threads.size() > 1);
    alg_widget_set_enabled(dbg->stk_back, paused && !dbg->frames.empty());
    std::string hint = "暂停后可查看调用栈";
    if (paused && !dbg->threads.empty()) {
        hint = std::to_string(dbg->threads.size()) + " 个线程";
        if (dbg->viewing_other_thread())
            hint += "  ·  只读，F8 单步线程 " + std::to_string(dbg->stop_tid);
    }
    alg_widget_set_text(dbg->stk_hint, hint.c_str());
}

void select_debug_thread(IdeApp& app, uint32_t tid) {
    auto& dbg = ensure_debug_subsystem(app);
    if (tid == dbg.view_tid) return;
    if (dbg.session.is_paused()) {
        std::string error;
        if (dbg.session.select_thread(tid, error)) {
            // 收到 Stack 快照后再切换源码和变量。
            alg_widget_set_enabled(dbg.stk_thread, false);
            return;
        }
        show_ide_toast(app, error, 2);
    }
    sync_thread_selector(app);
}

void setup_debug_stack_panel(IdeApp& app, algui::DeclDoc& panel) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.stk_list = panel.find("stk_list");
    dbg.stk_thread = panel.find("stk_thread");
    dbg.stk_hint = panel.find("stk_hint");
    dbg.stk_back = panel.find("stk_back");
    panel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        if (cmd == "stack.back") execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
    });
    algui_combo_box_on_change(dbg.stk_thread, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto* d = find_debug_subsystem(a);
        if (d && row >= 0 && static_cast<size_t>(row) < d->threads.size())
            select_debug_thread(a, d->threads[static_cast<size_t>(row)].tid);
    }, &app);
    if (dbg.stk_list) {
        alg_list_column stk_cols[3]{
            {"帧",       88.0f,  64.0f,  ALG_ALIGN_CENTER, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"子程序（双击查看变量）", 240.0f, 120.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"源码位置", 0.0f,   120.0f, ALG_ALIGN_LEFT,   ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        };
        algui::ListView(dbg.stk_list).column_defs(stk_cols, 3);
        algui_list_view_on_select(dbg.stk_list, [](alg_widget, int32_t row, void* u) {
            if (row >= 0) select_debug_frame(*static_cast<IdeApp*>(u), static_cast<uint32_t>(row));
        }, &app);
        algui_list_view_on_activate(dbg.stk_list, [](alg_widget, int32_t row, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto* d = find_debug_subsystem(a);
            if (!d || !d->session.is_paused() || row < 0 || static_cast<size_t>(row) >= d->frames.size()) return;
            if (static_cast<uint32_t>(row) == d->view_frame) select_debug_frame(a, d->view_frame);
            algui::DockPane(a.dock).set_pane_visible(d->slot_var, true).select(d->slot_var);
        }, &app);
    }
    refresh_debug_stack_panel(app);
}

void refresh_debug_stack_panel(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    dbg->view_frame = 0;
    dbg->thread_labels.clear();
    for (const auto& t : dbg->threads) {
        auto name = std::to_string(t.tid);
        if (!t.frames) {
            name += "  ·  未暂停";
        } else {
            name += t.tid == dbg->stop_tid ? "  ·  暂停点" : "  ·  只读";
            if (!t.handler_name.empty()) name += "  ·  " + t.handler_name;
            name += "  ·  " + std::to_string(t.frames) + " 层";
        }
        dbg->thread_labels.push_back(std::move(name));
    }
    const auto model = make_string_vec_model(&dbg->thread_labels);
    algui_combo_box_set_model(dbg->stk_thread, &model);
    sync_thread_selector(app);
    if (!dbg->stk_list) return;
    algui::ListView lv(dbg->stk_list);
    lv.clear_rows();
    for (size_t i = 0; i < dbg->frames.size(); ++i) {
        const auto& f = dbg->frames[i];
        const auto idx_s = i == 0 && !dbg->viewing_other_thread() ? "#0 暂停" : "#" + std::to_string(i);
        std::string sub_s = f.handler_name.empty() ? ("子程序_" + std::to_string(f.handler_id & 0xFFFFu)) : f.handler_name;
        if (!f.assembly_name.empty()) sub_s += " (" + f.assembly_name + ")";
        char loc_buf[64]{};
        if (f.stmt_index >= 0) {
            std::snprintf(loc_buf, sizeof(loc_buf), "语句 #%d (+0x%X)",
                          f.stmt_index + 1, static_cast<unsigned>(f.stmt_offset));
        } else if (f.stmt_offset != 0xFFFFFFFFu) {
            std::snprintf(loc_buf, sizeof(loc_buf), "+0x%X", static_cast<unsigned>(f.stmt_offset));
        } else if (f.frame_ebp > 0xFFFFFFFFull) {
            std::snprintf(loc_buf, sizeof(loc_buf), "RBP=0x%016llX", static_cast<unsigned long long>(f.frame_ebp));
        } else {
            std::snprintf(loc_buf, sizeof(loc_buf), "EBP=0x%08X", static_cast<unsigned>(f.frame_ebp));
        }
        const char* cols[3] = {idx_s.c_str(), sub_s.c_str(), loc_buf};
        lv.add_row(cols, 3);
    }
    if (!dbg->frames.empty()) algui_list_view_set_selected(dbg->stk_list, 0);
}


void clear_debug_stack(IdeApp& app) {
    app.hover_tip.hide();
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    dbg->frames.clear();
    dbg->threads.clear();
    dbg->stop_tid = dbg->view_tid = 0;
    refresh_debug_stack_panel(app);
}

std::string debug_frame_label(const IdeApp& app) {
    const auto* dbg = find_debug_subsystem(app);
    if (!dbg || dbg->view_frame >= dbg->frames.size()) return {};
    const auto& frame = dbg->frames[dbg->view_frame];
    std::string label;
    if (dbg->threads.size() > 1)
        label = "线程 " + std::to_string(dbg->view_tid) + "  ·  ";
    label += "#" + std::to_string(dbg->view_frame) + " " + frame.handler_name;
    if (dbg->viewing_other_thread()) return label + "（只读）";
    return label + (dbg->view_frame ? "（调用方）" : "（暂停）");
}

void locate_view_frame(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || dbg->view_frame >= dbg->frames.size()) return;
    const auto& frame = dbg->frames[dbg->view_frame];
    const bool keep_focus = dbg->stk_list && alg_window_focused_widget(app.window) == dbg->stk_list;
    // 浏览调用方只移动光标，暂停箭头、单步和继续始终属于栈顶。
    if (frame.handler_id && frame.stmt_offset != 0xFFFFFFFFu)
        locate_debug_source(app, frame.handler_id, frame.stmt_offset, false);
    if (keep_focus) alg_widget_set_focus(dbg->stk_list);
    auto status = "查看 " + debug_frame_label(app);
    if (dbg->viewing_other_thread())
        status += "  ·  F8 单步线程 " + std::to_string(dbg->stop_tid) + "  ·  Ctrl+. 返回暂停处";
    else if (dbg->view_frame)
        status += "  ·  暂停在 #0 " + dbg->frames.front().handler_name + "  ·  Ctrl+. 返回暂停处";
    sync_status_and_title(app, status.c_str());
}

void select_debug_frame(IdeApp& app, uint32_t index) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || index >= dbg->frames.size()) return;
    if (dbg->session.is_paused()) {
        if (index == dbg->view_frame) return locate_view_frame(app);
        std::string error;
        if (dbg->session.select_frame(index, error)) return;
        show_ide_toast(app, error, 2);
    }
    if (dbg->stk_list) algui_list_view_set_selected(dbg->stk_list, static_cast<int32_t>(dbg->view_frame));
}

const core::DebugVariableSnapshot* debug_row(const IdeApp& app, int32_t row) {
    const auto* dbg = find_debug_subsystem(app);
    return (dbg && row >= 0 && static_cast<size_t>(row) < dbg->variables.size())
        ? &dbg->variables[static_cast<size_t>(row)] : nullptr;
}

void sync_variable_actions(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    const auto* v = debug_row(app, algui_list_view_selected(dbg->var_list));
    const bool paused = dbg->session.is_paused();
    const bool branch = v && v->expandable;
    const bool editable = !dbg->viewing_other_thread() && v && v->editable;
    alg_widget_set_enabled(dbg->var_action, paused && (branch || editable));
    alg_widget_set_text(dbg->var_action, branch ? (v->expanded ? "收起" : "展开") : "修改值…");
    alg_widget_set_enabled(dbg->var_watch, paused && v && v->readable && !branch);
    std::string path = "程序暂停时可查看变量";
    if (paused) {
        path = debug_frame_label(app);
        if (!path.empty()) path += "  ·  ";
        if (v) {
            path += v->name;
            if (!branch && !editable && !dbg->viewing_other_thread()) path += "（只读）";
        } else {
            path += dbg->viewing_other_thread() ? "单击箭头展开成员" : "单击箭头展开成员，双击变量修改值";
        }
    }
    alg_widget_set_text(dbg->var_path, path.c_str());
}

namespace {
void activate_variable(IdeApp& app, int32_t row) {
    auto* dbg = find_debug_subsystem(app);
    const auto* v = debug_row(app, row);
    if (!dbg || !v || !dbg->session.is_paused()) return;
    if (v->expandable) {
        std::string error;
        if (!dbg->session.expand_variable(*v, !v->expanded, error))
            show_ide_toast(app, error, 2);
    } else if (v->editable && !dbg->viewing_other_thread()) {
        const bool text = v->type_id == edk::abi::sdt_text;
        const auto label = v->name + "  ·  " + v->type_name + (text ? "（无需引号，Shift+Enter 换行）" : "");
        const auto title = "修改变量值  ·  " + debug_frame_label(app);
        // 始终提交打开对话框时的快照，切换调用层或单步后不能改到同名变量。
        open_ide_text_input_dialog(app, title.c_str(), label.c_str(), text ? v->text_value : v->value_text,
            [&app, snapshot = *v, text](const std::string& value) {
                if (value == (text ? snapshot.text_value : snapshot.value_text)) return;
                auto* d = find_debug_subsystem(app);
                if (!d) return;
                std::string error;
                if (!d->session.set_variable(snapshot, value, error))
                    show_ide_toast(app, error, 2);
            }, true, app.window, /*multiline=*/text, /*variable_tools=*/true);
    } else {
        show_ide_toast(app, "当前变量只读", 0);
    }
}

bool hit_variable_arrow(const IdeApp& app, int32_t row) {
    const auto* dbg = find_debug_subsystem(app);
    const auto* v = debug_row(app, row);
    if (!dbg || !v || !v->expandable) return false;
    alg_rect cell{};
    float x = 0.0f, y = 0.0f;
    if (!algui_list_view_cell_rect(dbg->var_list, row, 0, &cell) ||
        !alg_window_pointer_pos(app.window, &x, &y)) return false;
    const float marker = cell.x + algui_list_view_row_indent(dbg->var_list, row);
    return y >= cell.y && y < cell.y + cell.h && x >= marker && x < marker + 16.0f;
}
} // namespace

void setup_debug_variables_panel(IdeApp& app, algui::DeclDoc& panel) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.var_list = panel.find("var_list");
    dbg.var_action = panel.find("var_action");
    dbg.var_watch = panel.find("var_watch");
    dbg.var_path = panel.find("var_path");
    if (!dbg.var_list) return;
    alg_list_column columns[]{
        {"名称",   212.0f, 88.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"当前值", 0.0f,   140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"类型",   112.0f, 76.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        {"作用域", 84.0f,  64.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
    };
    algui::ListView(dbg.var_list).column_defs(columns, 4);
    panel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        auto* d = find_debug_subsystem(app);
        if (!d) return;
        const int32_t row = algui_list_view_selected(d->var_list);
        if (cmd == "var.action") activate_variable(app, row);
        if (cmd == "var.watch") {
            if (const auto* v = debug_row(app, row)) add_debug_watch_expr(app, v->name);
        }
    });
    algui_list_view_on_select(dbg.var_list, [](alg_widget, int32_t, void* u) {
        sync_variable_actions(*static_cast<IdeApp*>(u));
    }, &app);
    alg_widget_on_click(dbg.var_list, [](alg_widget list, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t row = algui_list_view_selected(list);
        if (hit_variable_arrow(a, row)) activate_variable(a, row);
    }, &app);
    algui_list_view_on_activate(dbg.var_list, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!hit_variable_arrow(a, row)) activate_variable(a, row);
    }, &app);
    alg_widget_on_key(dbg.var_list, [](alg_widget list, int32_t key, int32_t shift,
                                       int32_t ctrl, int32_t alt, void* u) -> int32_t {
        if (shift || ctrl || alt) return 0;
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t row = algui_list_view_selected(list);
        const auto* v = debug_row(a, row);
        if (!v) return 0;
        if (key == ALG_KEY_ENTER || (v->expandable && key == (v->expanded ? ALG_KEY_LEFT : ALG_KEY_RIGHT))) {
            activate_variable(a, row);
            return 1;
        }
        return 0;
    }, &app);
    sync_variable_actions(app);
}

void setup_debug_watches_panel(IdeApp& app, algui::DeclDoc& panel) {
    auto& dbg = ensure_debug_subsystem(app);
    dbg.wat_list = panel.find("watch_list");
    dbg.wat_summary_lbl = panel.find("wat_summary");
    panel.on_command([&app](alg_widget, std::string_view cmd, std::string_view) {
        auto* d = find_debug_subsystem(app);
        if (!d) return;
        if (cmd == "wat.add") {
            open_eval_expr_dialog(app, true);
        } else if (cmd == "wat.del" && d->wat_list) {
            const int32_t sel = algui_list_view_selected(d->wat_list);
            if (sel >= 0 && static_cast<size_t>(sel) < d->watches.size()) {
                d->watches.erase(d->watches.begin() + sel);
                refresh_debug_watches_panel(app);
            }
        } else if (cmd == "wat.clear") {
            d->watches.clear();
            refresh_debug_watches_panel(app);
        }
    });
    if (dbg.wat_list) {
        alg_list_column wat_cols[3]{
            {"表达式", 168.0f, 96.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"当前值", 0.0f,   140.0f, ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
            {"类型",   112.0f, 76.0f,  ALG_ALIGN_LEFT, ALG_LIST_COL_RESIZABLE, ALG_LIST_CELL_TEXT},
        };
        algui::ListView(dbg.wat_list).column_defs(wat_cols, 3);
        algui_list_view_on_activate(dbg.wat_list, [](alg_widget, int32_t row, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            auto* d = find_debug_subsystem(a);
            if (d && row >= 0 && static_cast<size_t>(row) < d->watches.size()) {
                open_eval_expr_dialog(a, true, nullptr, d->watches[static_cast<size_t>(row)].expr);
            } else {
                open_eval_expr_dialog(a, true);
            }
        }, &app);
    }
    refresh_debug_watches_panel(app);
}

int32_t show_debug_watch_context_menu(IdeApp& app, float wx, float wy) {
    alg_widget m = prepare_context_menu(app);
    auto* dbg = find_debug_subsystem(app);
    if (!m || !dbg || !dbg->wat_list) return 0;
    const int32_t sel = algui_list_view_selected(dbg->wat_list);
    const bool has_row = (sel >= 0 && static_cast<size_t>(sel) < dbg->watches.size());
    ctx_menu_add(app, -1, "添加新的监视表达式...", "Shift+F9", 0, [&app]() {
        open_eval_expr_dialog(app, true);
    });
    ctx_menu_add(app, -1, "查看/修改所选表达式...", "Enter", has_row ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app, sel]() {
        auto* d = find_debug_subsystem(app);
        if (d && sel >= 0 && static_cast<size_t>(sel) < d->watches.size()) {
            open_eval_expr_dialog(app, true, nullptr, d->watches[static_cast<size_t>(sel)].expr);
        }
    });
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, "删除所选监视项", "", has_row ? 0 : ALGUI_MENU_ITEM_DISABLED, [&app, sel]() {
        auto* d = find_debug_subsystem(app);
        if (d && sel >= 0 && static_cast<size_t>(sel) < d->watches.size()) {
            d->watches.erase(d->watches.begin() + sel);
            refresh_debug_watches_panel(app);
        }
    });
    ctx_menu_add(app, -1, "清空监视表", "", dbg->watches.empty() ? ALGUI_MENU_ITEM_DISABLED : 0, [&app]() {
        if (auto* d = find_debug_subsystem(app)) {
            d->watches.clear();
            refresh_debug_watches_panel(app);
        }
    });
    algui_menu_popup(m, wx, wy);
    return 1;
}

void refresh_debug_variables_panel(IdeApp& app, const core::DebugVariableSnapshot* selected) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->var_list) return;
    const float y = algui_list_view_scroll(dbg->var_list);
    const float x = algui_list_view_scroll_x(dbg->var_list);
    algui::ListView lv(dbg->var_list);
    lv.clear_rows();
    int32_t restore = -1;
    for (const auto& v : dbg->variables) {
        const char* scope =
            (v.group == 1u) ? "参数" :
            (v.group == 2u) ? (v.is_static ? "静态局部" : "局部变量") :
            (v.group == 3u) ? "程序集变量" :
            (v.group == 4u) ? "全局变量" : "其他";
        const auto name = (v.expandable ? (v.expanded ? "▾ " : "▸ ") : "   ") +
                          (v.display_name.empty() ? v.name : v.display_name);
        const char* cols[] = {name.c_str(), v.value_text.c_str(), v.type_name.c_str(), scope};
        const auto row = lv.add_row(cols, 4);
        if (v.depth) algui_list_view_set_row_depth(dbg->var_list, row, static_cast<int32_t>(v.depth));
        if (selected && selected->group == v.group && selected->name == v.name &&
            selected->handler_id == v.handler_id && selected->depth == v.depth &&
            selected->display_name == v.display_name) restore = row;
    }
    if (restore >= 0) {
        lv.set_selected(restore);
        algui_list_view_set_scroll(dbg->var_list, y);
        algui_list_view_set_scroll_x(dbg->var_list, x);
    }
    sync_variable_actions(app);
}


void refresh_debug_watches_panel(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    if (dbg->wat_summary_lbl) {
        const std::string sum = "监视表达式: " + std::to_string(dbg->watches.size()) + " 项" +
                                (dbg->session.is_paused() ? "  ·  " + debug_frame_label(app) :
                                 dbg->session.is_active() ? " (目标运行中)" : "");
        alg_widget_set_text(dbg->wat_summary_lbl, sum.c_str());
    }
    if (!dbg->wat_list) return;
    algui::ListView lv(dbg->wat_list);
    lv.clear_rows();
    const bool paused = dbg->session.is_paused();
    for (const auto& w : dbg->watches) {
        std::string val_s = paused ? "" : "(未暂停)";
        std::string typ_s = "";
        if (paused) {
            const auto r = core::evaluate_debug_expression(w.expr, dbg->variables, dbg->session.selected_handler());
            if (r.ok) {
                val_s = r.value_text;
                typ_s = r.type_name;
            } else {
                val_s = "<" + r.error + ">";
            }
        }
        const char* cols[3] = {w.expr.c_str(), val_s.c_str(), typ_s.c_str()};
        lv.add_row(cols, 3);
    }
}


void add_debug_watch_expr(IdeApp& app, const std::string& expr_utf8) {
    std::string trimmed = expr_utf8;
    while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
    while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
    if (trimmed.empty()) return;
    auto& dbg = ensure_debug_subsystem(app);
    for (const auto& w : dbg.watches) {
        if (w.expr == trimmed) {
            refresh_debug_watches_panel(app);
            if (app.dock && dbg.slot_wat) {
                algui::DockPane(app.dock).set_pane_visible(dbg.slot_wat, true).select(dbg.slot_wat);
            }
            return;
        }
    }
    std::string sub_nm;
    if (const auto handler = dbg.session.selected_handler(); app.has_loaded_project && handler != 0u) {
        if (const auto* h = app.project_doc.raw.program.FindHandler(handler)) sub_nm = h->name;
    }
    dbg.watches.push_back({trimmed, sub_nm});
    refresh_debug_watches_panel(app);
    if (app.dock && dbg.slot_wat) {
        algui::DockPane(app.dock).set_pane_visible(dbg.slot_wat, true).select(dbg.slot_wat);
    }
    log_out(app, ALG_CONSOLE_INFO, "已加入监视表: " + trimmed);
}


std::string suggest_debug_expr_seed(const IdeApp& app) {
    if (alg_widget ce = app.active_code_editor()) {
        int32_t r = -1, c = -1;
        if (algui_code_editor_active_cell(ce, &r, &c) && r >= 0) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            if (dk == ALGUI_CODE_DECL_PARAM || dk == ALGUI_CODE_DECL_LOCAL ||
                dk == ALGUI_CODE_DECL_ASSEMBLY_VAR || dk == ALGUI_CODE_DECL_GLOBAL) {
                if (const char* nm = algui_code_editor_cell_text(ce, r, 0); nm && nm[0]) return nm;
            }
        }
    }
    if (const auto* dbg = find_debug_subsystem(app); dbg && !dbg->variables.empty()) {
        return dbg->variables.front().name;
    }
    return "标题文本";
}


bool evaluate_live_debug_expr(const IdeApp& app, const std::string& expr_utf8,
                              std::string& out_type, std::string& out_value) {
    if (expr_utf8.empty()) {
        out_type.clear();
        out_value = "请输入变量名或表达式。";
        return false;
    }
    const auto* dbg = find_debug_subsystem(app);
    if (dbg && dbg->session.is_paused()) {
        const auto res = core::evaluate_debug_expression(expr_utf8, dbg->variables, dbg->session.selected_handler());
        if (res.ok) {
            out_type = res.type_name;
            out_value = res.value_text;
            return true;
        }
        out_type = "求值失败";
        out_value = res.error;
        return false;
    }
    // 未暂停时也支持纯字面量常量表达式求值（方便无调试会话下校验语法）
    const auto res = core::evaluate_debug_expression(expr_utf8, {}, 0u);
    if (res.ok) {
        out_type = res.type_name + " (静态常量)";
        out_value = res.value_text;
        return true;
    }
    out_type = "未暂停";
    out_value = (dbg && dbg->session.is_active())
        ? "被调试程序正在运行中，命中源码断点后即可读取实时变量值。"
        : "当前没有暂停在源码位置（请设断点并按 F5 启动调试）。";
    return false;
}


} // namespace easycore_ide
