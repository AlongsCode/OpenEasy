#include "ide_ai_panel.hpp"
#include "ide_commands_internal.hpp"
#include "ide_designer_provider.hpp"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace easycore_ide {

// ---- 文档页签管理 / 视图停靠布局 / 空工作区切换 / 程序树命令 -------------------

void switch_form_and_code_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.doc_list.empty() || app.empty_workspace) return;
    const int32_t sel = algui_tab_selected(app.doc_tabs);
    const bool on_form = is_active_tab_form(app);
    if (on_form) {
        auto& designer = active_designer(app);
        if (designer.kind() == DesignerKind::Universal && !designer.flush_to_doc(app)) return;
        if (!resolve_active_form_code_editor(app, true))
            sync_status_and_title(app, "当前窗口尚未创建对应窗口程序集（双击窗口或组件即可自动创建）");
    } else {
        if (sel >= 0 && !is_doc_tab_hidden(app, sel)) app.last_code_tab_index = sel;
        if (is_project_windowless(app)) {
            sync_status_and_title(app, "当前非窗口工程不含设计窗体");
            return;
        }
        if (app.project_doc.loaded && sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
            const int32_t ai = app.doc_list[static_cast<size_t>(sel)].asm_index;
            if (ai >= 0 && static_cast<size_t>(ai) < app.project_doc.raw.program.assemblies.size()) {
                const auto& raw = app.project_doc.raw;
                const auto& assembly = raw.program.assemblies[static_cast<size_t>(ai)];
                if (assembly.IsWindow()) {
                    const auto fi = core::form_index_for_assembly(raw, assembly);
                    if (fi != std::string::npos) open_or_focus_form_tab(app, fi);
                    else sync_status_and_title(app, "当前窗口程序集未关联窗口");
                    return;
                }
            }
        }
        int32_t form_tab = -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].kind == DocTabInfo::Kind::Form) {
                form_tab = static_cast<int32_t>(i);
                break;
            }
        }
        if (form_tab >= 0) {
            reveal_and_select_doc_tab(app, form_tab);
        } else {
            sync_status_and_title(app, "当前非窗口工程不含设计窗体");
        }
    }
}


void finalize_after_doc_tab_close(IdeApp& app, const std::string& status_msg) {
    sync_docs_empty_view(app);
    if (count_visible_doc_tabs(app) > 0) {
        int32_t now_sel = algui_tab_selected(app.doc_tabs);
        if (now_sel < 0 || is_doc_tab_hidden(app, now_sel)) {
            const int32_t n = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
            for (int32_t i = 0; i < n; ++i) {
                if (!is_doc_tab_hidden(app, i)) { now_sel = i; break; }
            }
            if (now_sel >= 0) algui_tab_set_selected(app.doc_tabs, now_sel);
        }
        if (now_sel >= 0) sync_context_for_active_tab(app, now_sel);
    } else {
        app.intellisense.hide();
        app.sig_help.hide();
        app.hover_tip.hide();
        // 已浮动成独立窗口的面板不随空工作区隐藏，否则恢复的浮动布局会被关掉。
        const bool toolbox_floating =
            app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
        const bool align_tb_floating =
            app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
        if (app.dock && app.slot_toolbox && !toolbox_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
        }
        if (app.dock && app.slot_align_tb && !align_tb_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
        }
        if (app.native_host) alg_widget_set_visible(app.native_host, 0);
        if (app.window) alg_window_sync_native_hosts(app.window);
        sync_toolbar_state(app);
        refresh_locate_toolbar(app);
    }
    sync_status_and_title(app, status_msg.c_str());
    persist_ide_workspace_state(app);
}


static bool close_doc_tab_page(IdeApp& app, int32_t idx) {
    const auto& tab = app.doc_list[static_cast<size_t>(idx)];
    const auto& key = tab.key;
    if (tab.kind == DocTabInfo::Kind::Diff) {
        release_diff_tab_state(tab.page);
        app.doc_list.erase(app.doc_list.begin() + idx);
        algui_tab_close_page(app.doc_tabs, idx);
        return true;
    }
    auto& designer = active_designer(app);
    if (designer.kind() == DesignerKind::Universal && key.starts_with("form:")) {
        if (app.doc_list[idx].canvas == app.universal.canvas) {
            if (!designer.flush_to_doc(app)) return false;
            if (key != "form:0") designer.reset(app);
        }
    } else if (using_mobile_native(app) && tab.kind == DocTabInfo::Kind::Form) {
        if (!mobile_designer::flush_to_doc(app)) return false;
        mobile_designer::reset(app);
    } else if (key == "form:0") {
        if (app.project_doc.loaded && !sync_active_form_to_doc(app)) return false;
    } else if (!sync_code_tab_to_doc(app, static_cast<size_t>(idx), CodeSync::Close)) {
        return false;
    }
    // 常驻主宿主页只隐藏。其他页销毁编辑器前必须已把正文写入工程文档。
    if (key == "form:0" || key == "code:main") {
        set_doc_tab_hidden(app, idx, true);
    } else {
        app.doc_list.erase(app.doc_list.begin() + idx);
        algui_tab_close_page(app.doc_tabs, idx);
    }
    return true;
}


bool close_doc_tab_at(IdeApp& app, int32_t idx) {
    if (!app.doc_tabs || app.empty_workspace ||
        idx < 0 || static_cast<size_t>(idx) >= app.doc_list.size() ||
        idx >= algui_tab_count(app.doc_tabs) || is_doc_tab_hidden(app, idx)) {
        return false;
    }
    const std::string title = app.doc_list[static_cast<size_t>(idx)].title;
    if (!close_doc_tab_page(app, idx)) return false;
    finalize_after_doc_tab_close(app, "已关闭文档页签: " + title);
    return true;
}


bool close_current_doc_tab_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return false;
    return close_doc_tab_at(app, algui_tab_selected(app.doc_tabs));
}


int32_t close_other_doc_tabs_except(IdeApp& app, int32_t keep_idx) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    const std::string keep_key = (keep_idx >= 0 && static_cast<size_t>(keep_idx) < app.doc_list.size())
        ? app.doc_list[static_cast<size_t>(keep_idx)].key : std::string{};
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i >= 0; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        const auto& key = app.doc_list[static_cast<size_t>(i)].key;
        if (key == keep_key) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭其他文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "没有其他可关闭的文档页签");
    }
    return closed;
}


int32_t close_other_doc_tabs_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    return close_other_doc_tabs_except(app, algui_tab_selected(app.doc_tabs));
}


int32_t close_doc_tabs_to_right_cmd(IdeApp& app, int32_t pivot_idx) {
    if (!app.doc_tabs || app.empty_workspace || pivot_idx < 0 ||
        static_cast<size_t>(pivot_idx) >= app.doc_list.size()) return 0;
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i > pivot_idx; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭右侧文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "右侧没有可关闭的文档页签");
    }
    return closed;
}


bool locate_doc_tab_in_prog_tree(IdeApp& app, int32_t tab_idx) {
    if (!app.prog_tree || tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size()) return false;
    const auto& tab = app.doc_list[static_cast<size_t>(tab_idx)];
    int32_t matched = -1;
    for (size_t i = 0; i < app.prog_model.nodes.size(); ++i) {
        const auto& nd = app.prog_model.nodes[i];
        if (!tab.key.empty() && nd.doc_key == tab.key) { matched = static_cast<int32_t>(i); break; }
        if (tab.kind == DocTabInfo::Kind::Form && nd.node_kind == TreeNodeKind::Form &&
            tab.form_index >= 0 && nd.form_index == tab.form_index) {
            matched = static_cast<int32_t>(i);
            break;
        }
        if (tab.kind == DocTabInfo::Kind::Code && nd.node_kind == TreeNodeKind::Assembly &&
            tab.asm_index >= 0 && nd.asm_index == tab.asm_index) {
            matched = static_cast<int32_t>(i);
            break;
        }
    }
    if (matched < 0) return false;
    if (app.dock && app.slot_prog) {
        app.dock_work_visible = true;
        algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
    }
    int32_t p = app.prog_model.nodes[static_cast<size_t>(matched)].parent;
    while (p >= 0 && static_cast<size_t>(p) < app.prog_model.nodes.size()) {
        algui_tree_expand(app.prog_tree, p, 1);
        p = app.prog_model.nodes[static_cast<size_t>(p)].parent;
    }
    algui_tree_set_selected(app.prog_tree, matched);
    alg_widget_set_focus(app.prog_tree);
    sync_status_and_title(app, ("已在程序树中定位: " + tab.title).c_str());
    return true;
}


int32_t close_all_closable_doc_tabs_cmd(IdeApp& app) {
    if (!app.doc_tabs || app.empty_workspace) return 0;
    int32_t closed = 0;
    for (int32_t i = static_cast<int32_t>(app.doc_list.size()) - 1; i >= 0; --i) {
        if (is_doc_tab_hidden(app, i)) continue;
        if (close_doc_tab_page(app, i)) ++closed;
    }
    if (closed > 0) {
        finalize_after_doc_tab_close(app, "已关闭全部文档页签（共 " + std::to_string(closed) + " 个）");
    } else {
        sync_status_and_title(app, "当前没有打开的文档页签");
    }
    return closed;
}


bool cycle_doc_tab_cmd(IdeApp& app, int32_t delta) {
    if (!app.doc_tabs || app.empty_workspace) return false;
    const int32_t n = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
    if (n <= 1) return false;
    const int32_t cur = algui_tab_selected(app.doc_tabs);
    const int32_t base = (cur >= 0 && cur < n) ? cur : 0;
    const int32_t step = (delta >= 0) ? 1 : -1;
    for (int32_t k = 1; k < n; ++k) {
        const int32_t cand = ((base + k * step) % n + n) % n;
        if ((algui_tab_page_flags(app.doc_tabs, cand) & ALGUI_TAB_ITEM_HIDDEN) == 0u) {
            select_doc_tab(app, cand);
            return true;
        }
    }
    return false;
}

namespace commands_detail {

bool dock_slot_is_shown(const IdeApp& app, alg_widget slot) {
    if (!app.dock || !slot) return false;
    alg_rect rc{};
    if (algui_dock_pane_rect(app.dock, slot, &rc) != 0) return true;
    const alg_window host_win = alg_widget_window(app.dock);
    const alg_window slot_win = alg_widget_window(slot);
    return slot_win != 0 && host_win != 0 && slot_win != host_win &&
           alg_widget_is_visible(slot) != 0;
}

} // namespace commands_detail

void sync_view_menu_checks(IdeApp& app) {
    const auto dbg_slots = debug_dock_slots(app);
    const alg_widget slot_git = git_panel_slot(app);
    const bool work_shown = commands_detail::dock_slot_is_shown(app, app.slot_lib) ||
                            commands_detail::dock_slot_is_shown(app, app.slot_prog) ||
                            commands_detail::dock_slot_is_shown(app, app.slot_prop) ||
                            commands_detail::dock_slot_is_shown(app, slot_git);
    const bool status_shown = commands_detail::dock_slot_is_shown(app, app.slot_hint) ||
                              commands_detail::dock_slot_is_shown(app, app.slot_errors) ||
                              commands_detail::dock_slot_is_shown(app, app.slot_output) ||
                              commands_detail::dock_slot_is_shown(app, app.slot_sym) ||
                              commands_detail::dock_slot_is_shown(app, dbg_slots.stk) ||
                              commands_detail::dock_slot_is_shown(app, dbg_slots.var) ||
                              commands_detail::dock_slot_is_shown(app, dbg_slots.wat) ||
                              commands_detail::dock_slot_is_shown(app, dbg_slots.telemetry);
    if (app.dock) {
        app.dock_work_visible = work_shown;
        app.dock_status_visible = status_shown;
    }
    if (!app.view_menu) return;
    auto set_chk = [&](int32_t id, bool on) {
        if (id >= 0) algui_menu_set_item_check(app.view_menu, id, on ? 1 : 0);
    };
    set_chk(app.view_menu_checks.std_tb, commands_detail::dock_slot_is_shown(app, app.slot_std_tb));
    set_chk(app.view_menu_checks.build_tb, commands_detail::dock_slot_is_shown(app, app.slot_build_tb));
    set_chk(app.view_menu_checks.align_tb, commands_detail::dock_slot_is_shown(app, app.slot_align_tb));
    set_chk(app.view_menu_checks.statusbar, app.statusbar && alg_widget_is_visible(app.statusbar) != 0);
    set_chk(app.view_menu_checks.work_dock, work_shown);
    set_chk(app.view_menu_checks.status_dock, status_shown);
    set_chk(app.view_menu_checks.work_and_status, work_shown && status_shown);
    set_chk(app.view_menu_checks.toolbox, commands_detail::dock_slot_is_shown(app, app.slot_toolbox));
    set_chk(app.view_menu_checks.ai, commands_detail::dock_slot_is_shown(app, ai_panel_slot(app)));
    set_chk(app.view_menu_checks.git, commands_detail::dock_slot_is_shown(app, slot_git));
    set_chk(app.view_menu_grid_id, app.show_grid);
    set_chk(app.view_menu_tray_id, app.general_settings.nonvisual_component_tray);
}


void reset_dock_layout_cmd(IdeApp& app) {
    if (!app.dock) return;
    algui::DockPane dk(app.dock);
    const auto dbg_slots = debug_dock_slots(app);
    const alg_widget slot_git = git_panel_slot(app);
    const bool on_form = !app.empty_workspace && is_active_tab_form(app);
    // 优先使用启动时捕获的出厂默认停靠快照，真正还原拖乱的位置、分割比例、浮动窗与侧边自动隐藏状态
    if (!app.default_dock_layout_json.empty()) {
        (void)algui_dock_import_layout(app.dock, app.default_dock_layout_json.c_str());
    }
    app.dock_work_visible = true;
    app.dock_status_visible = true;
    app.toolbox_visible_pref = true;
    if (app.statusbar) {
        alg_widget_set_visible(app.statusbar, 1);
        if (app.root_col) algui_layout_apply(app.root_col);
    }
    if (app.slot_std_tb)       dk.set_pane_visible(app.slot_std_tb, true);
    if (app.slot_build_tb)     dk.set_pane_visible(app.slot_build_tb, true);
    if (app.slot_align_tb)     dk.set_pane_visible(app.slot_align_tb, on_form);
    if (dbg_slots.telemetry)   dk.set_pane_visible(dbg_slots.telemetry, true);
    if (dbg_slots.wat)         dk.set_pane_visible(dbg_slots.wat, true);
    if (dbg_slots.var)         dk.set_pane_visible(dbg_slots.var, true);
    if (dbg_slots.stk)         dk.set_pane_visible(dbg_slots.stk, true);
    if (app.slot_sym)          dk.set_pane_visible(app.slot_sym, true);
    if (app.slot_errors)       dk.set_pane_visible(app.slot_errors, true);
    if (app.slot_output)       dk.set_pane_visible(app.slot_output, true);
    if (app.slot_hint)         dk.set_pane_visible(app.slot_hint, true);
    if (app.slot_prop)         dk.set_pane_visible(app.slot_prop, true);
    if (slot_git)              dk.set_pane_visible(slot_git, true);
    if (app.slot_lib)       dk.set_pane_visible(app.slot_lib, true);
    if (app.slot_prog)      dk.set_pane_visible(app.slot_prog, true);
    const alg_widget slot_ai = ai_panel_slot(app);
    if (slot_ai)            dk.set_pane_visible(slot_ai, true);
    if (app.slot_toolbox)   dk.set_pane_visible(app.slot_toolbox, on_form);
    if (on_form && app.slot_toolbox) dk.select(app.slot_toolbox);
    else if (slot_ai) dk.select(slot_ai);
    if (app.slot_prog)      dk.select(app.slot_prog);
    if (on_form && app.slot_hint) dk.select(app.slot_hint);
    else if (!on_form && app.slot_errors) dk.select(app.slot_errors);
    if (!app.suppress_mru_persist) {
        app.general_settings.dock_layout.clear();
        app.general_settings.right_dock_share = 0.165;
        (void)core::save_ide_general_settings(app.general_settings);
    }
    sync_toolbar_state(app);
    sync_view_menu_checks(app);
    log_out(app, ALG_CONSOLE_INFO, "已恢复默认界面布局（停靠位置、分割比例、工具条与状态条均已还原）");
    sync_status_and_title(app, "已恢复默认界面布局");
}


void toggle_design_grid_cmd(IdeApp& app) {
    app.show_grid = !app.show_grid;
    app.general_settings.show_design_grid = app.show_grid;
    if (app.view_menu && app.view_menu_grid_id >= 0) {
        algui_menu_set_item_check(app.view_menu, app.view_menu_grid_id, app.show_grid ? 1 : 0);
    }
    if (app.fne_host.is_bridged() && app.fne_host.core_loaded()) {
        app.fne_host.set_grid_options(app.show_grid, 8, 8);
    }
    sync_native_form(app);
    if (app.designer_canvas) alg_widget_invalidate(app.designer_canvas);
    sync_status_and_title(app, app.show_grid ? "已开启设计窗对齐点阵" : "已隐藏设计窗对齐点阵");
}


void toggle_nonvisual_tray_cmd(IdeApp& app) {
    app.general_settings.nonvisual_component_tray = !app.general_settings.nonvisual_component_tray;
    if (!app.suppress_mru_persist) {
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (app.view_menu && app.view_menu_tray_id >= 0) {
        algui_menu_set_item_check(app.view_menu, app.view_menu_tray_id,
                                  app.general_settings.nonvisual_component_tray ? 1 : 0);
    }
    refresh_designer_frame(app);
    if (alg_widget c = active_designer_canvas(app)) {
        sync_designer_scrollbars(c);
        alg_widget_invalidate(c);
    }
    sync_status_and_title(app, app.general_settings.nonvisual_component_tray
                                   ? "不可视组件已切入底部独立托盘（类似 WinForms，不影响 .e 坐标）"
                                   : "不可视组件已切回传统窗体画布摆放");
}


void open_project_folder_cmd(IdeApp& app) {
    if (app.empty_workspace) {
        constexpr const char* kMsg = "当前未打开工程";
        sync_status_and_title(app, kMsg);
        show_ide_toast(app, kMsg, 1);
        return;
    }
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) {
        constexpr const char* kMsg = "当前为内存工程，暂未保存到本地磁盘（按 Ctrl+S 保存后可打开目录）";
        log_out(app, ALG_CONSOLE_INFO, kMsg);
        sync_status_and_title(app, kMsg);
        show_ide_toast(app, kMsg, 1);
        return;
    }
    const std::string target = app.project_doc.path_utf8;
    if (ec_open_in_file_manager(target.c_str()) != 0) {
        log_out(app, ALG_CONSOLE_INFO, "已在系统文件管理器中打开: " + target);
        sync_status_and_title(app, ("已打开目录: " + target).c_str());
    } else {
        log_out(app, ALG_CONSOLE_WARN, "无法在文件管理器中打开路径: " + target);
        sync_status_and_title(app, "打开目录失败：目标路径不存在或不可访问");
        show_ide_toast(app, "打开目录失败：目标路径不存在或不可访问", 2);
    }
}


void refresh_welcome_recent_list(IdeApp& app) {
    if (!app.welcome_recent_list) return;
    app.welcome_recent_paths.clear();
    algui::ListView lv(app.welcome_recent_list);
    lv.clear_rows();
    if (app.recent_files.empty()) {
        const char* cells[2] = {"(暂无最近打开的工程)", "点击上方“新建工程”或“打开工程”开始"};
        lv.add_row(cells, 2);
        return;
    }
    const size_t n = std::min<size_t>(app.recent_files.size(), 10u);
    for (size_t i = 0; i < n; ++i) {
        const std::string& path = app.recent_files[i];
        const auto p = core::utf8_to_fs_path(path);
        const std::string fname = core::fs_path_to_utf8(p.filename());
        const std::string& name = fname.empty() ? path : fname;
        const char* cells[2] = {name.c_str(), path.c_str()};
        lv.add_row(cells, 2);
        app.welcome_recent_paths.push_back(path);
    }
}


void exit_empty_workspace(IdeApp& app) {
    if (!app.empty_workspace) return;
    app.empty_workspace = false;
    sync_docs_empty_view(app);
}


bool focus_datatype_decl(IdeApp& app, int32_t data_type_index) {
    if (!app.has_loaded_project) return false;
    const auto& dts = app.project_doc.raw.program.dataTypes;
    if (data_type_index < 0 || static_cast<size_t>(data_type_index) >= dts.size()) return false;
    const auto& dt = dts[static_cast<size_t>(data_type_index)];
    if (dt.flags & 0x02u) return false;
    open_doc_by_key(app, "code:datatypes");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;
    int32_t visible_ordinal = -1;
    int32_t seen_visible = 0;
    for (size_t i = 0; i < dts.size(); ++i) {
        if (dts[i].flags & 0x02u) continue;
        if (static_cast<int32_t>(i) == data_type_index) { visible_ordinal = seen_visible; break; }
        ++seen_visible;
    }
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_DATA_TYPE) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!dt.name.empty() && cell == dt.name) { target_row = r; break; }
        if (target_row < 0 && row_ordinal == visible_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在数据类型页找到: " + dt.name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到数据类型: " + dt.name).c_str());
    return true;
}


bool focus_subroutine_decl(IdeApp& app, int32_t asm_index, uint32_t handler_id, const std::string& sub_name) {
    if (!app.has_loaded_project) return false;
    const auto& asms = app.project_doc.raw.program.assemblies;
    if (asm_index < 0 || static_cast<size_t>(asm_index) >= asms.size()) return false;
    const std::string key = (asm_index == 0) ? "code:main" : ("code:asm:" + std::to_string(asm_index));
    open_doc_by_key(app, key, asm_index);
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;

    int32_t expected_ordinal = -1;
    if (handler_id != 0u) {
        const uint32_t asm_id = asms[static_cast<size_t>(asm_index)].id;
        int32_t seen = 0;
        for (const auto& h : app.project_doc.raw.program.handlers) {
            if (h.assembly != asm_id) continue;
            if (h.id == handler_id) { expected_ordinal = seen; break; }
            ++seen;
        }
    }

    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_SUB) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!sub_name.empty() && cell == sub_name) { target_row = r; break; }
        if (target_row < 0 && expected_ordinal >= 0 && row_ordinal == expected_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在当前程序集找到子程序: " + sub_name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到子程序: " + sub_name).c_str());
    return true;
}


bool focus_dll_command_decl(IdeApp& app, int32_t dll_cmd_index) {
    if (!app.has_loaded_project) return false;
    const auto& dlls = app.project_doc.raw.program.dllCommands;
    if (dll_cmd_index < 0 || static_cast<size_t>(dll_cmd_index) >= dlls.size()) return false;
    const auto& d = dlls[static_cast<size_t>(dll_cmd_index)];
    if (d.flags & 0x04u) return false;
    open_doc_by_key(app, "code:dll");
    alg_widget ed = app.active_code_editor();
    if (!ed) return false;

    int32_t visible_ordinal = -1;
    int32_t seen_visible = 0;
    for (size_t i = 0; i < dlls.size(); ++i) {
        if (dlls[i].flags & 0x04u) continue;
        if (static_cast<int32_t>(i) == dll_cmd_index) { visible_ordinal = seen_visible; break; }
        ++seen_visible;
    }
    const int32_t rc = algui_code_editor_row_count(ed);
    int32_t target_row = -1;
    int32_t row_ordinal = 0;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_DLL_CMD) continue;
        const char* nm = algui_code_editor_cell_text(ed, r, 0);
        const std::string cell = nm ? std::string(core::trim_ascii_sv(nm)) : std::string();
        if (!d.name.empty() && cell == d.name) { target_row = r; break; }
        if (target_row < 0 && row_ordinal == visible_ordinal) target_row = r;
        ++row_ordinal;
    }
    if (target_row < 0) {
        sync_status_and_title(app, ("未在动态库命令表找到: " + d.name).c_str());
        return false;
    }
    algui_code_editor_scroll_to_row(ed, target_row);
    algui_code_editor_focus_cell(ed, target_row, 0, 0);
    algui_code_editor_select_row(ed, target_row);
    sync_status_and_title(app, ("已定位到动态库命令: " + d.name).c_str());
    return true;
}


void enter_empty_workspace(IdeApp& app, const char* status_msg) {
    persist_ide_workspace_state(app);
    app.prog_tree_expanded.clear();
    reset_ai_panel_for_project_change(app);
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    stop_running_project(app);
    universal::reset(app);
    mobile_designer::reset(app);

    while (app.doc_tabs && algui_tab_count(app.doc_tabs) > 2) {
        const int32_t last = algui_tab_count(app.doc_tabs) - 1;
        if (static_cast<size_t>(last) < app.doc_list.size()) {
            if (app.doc_list[static_cast<size_t>(last)].kind == DocTabInfo::Kind::Diff) {
                release_diff_tab_state(app.doc_list[static_cast<size_t>(last)].page);
            }
            app.doc_list.erase(app.doc_list.begin() + last);
        }
        algui_tab_close_page(app.doc_tabs, last);
    }

    app.android_signing = {};
    app.project_doc = core::IdeProjectDoc{};
    app.has_loaded_project = false;
    app.safe_view_only = false;
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, 0);
    app.empty_workspace = true;
    sync_win32_dsl_panel(app);
    app.active_form_index = -1;
    app.toolbox_drop_seq = 0;
    app.locked_unit_ids.clear();
    app.designer_undo.clear();
    app.nav_history.clear();
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    app.build_diagnostics.clear();
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);

    stop_async_live_check(app);
    stop_async_desktop_build(app);
    stop_async_probe_libraries(app);
    app.fne_host.destroy_all_forms();
    const bool had_project_lib_dir = !app.fne_host.project_lib_dir_utf8().empty();
    app.fne_host.set_project_library_directory({});
    if (had_project_lib_dir) {
        app.sdk_meta.clear_extra_libraries();
        if (app.fne_host.core_loaded()) {
            (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, eobjparse::text::Charset::Gbk);
        }
        rebuild_toolbox(app);
    }
    populate_library_tree(app);
    if (app.designer_frame_img) {
        alg_image_destroy(app.designer_frame_img);
        app.designer_frame_img = 0;
    }
    if (app.native_host) alg_widget_set_visible(app.native_host, 0);
    if (app.window) alg_window_sync_native_hosts(app.window);

    app.live_props.clear();
    app.prop_target_labels = {"(未打开工程)"};
    if (app.prop_target) {
        app.prop_target_syncing = true;
        const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
        algui_combo_box_set_model(app.prop_target, &empty_m);
        algui_combo_box_set_selected(app.prop_target, 0);
        app.prop_target_syncing = false;
    }
    if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
    refresh_prop_event_combo(app);

    if (app.code_editor) {
        int32_t err_ln = 0;
        algui_code_editor_load_source(app.code_editor, "", &err_ln);
    }
    for (auto& d : app.doc_list) {
        d.dirty = false;
        d.unsaved = false;
    }
    clear_all_doc_tabs_unsaved(app);

    if (app.doc_tabs) alg_widget_set_visible(app.doc_tabs, 0);
    if (app.no_doc_panel) alg_widget_set_visible(app.no_doc_panel, 0);
    if (app.welcome_panel) alg_widget_set_visible(app.welcome_panel, 1);
    refresh_welcome_recent_list(app);
    const bool toolbox_floating =
        app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
    const bool align_tb_floating =
        app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
    if (app.dock && app.slot_toolbox && !toolbox_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
    }
    if (app.dock && app.slot_align_tb && !align_tb_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
    }
    if (app.dock && app.slot_prog) {
        algui::DockPane(app.dock).select(app.slot_prog);
    }

    rebuild_error_list(app);
    populate_program_tree(app);
    refresh_locate_toolbar(app);
    sync_toolbar_state(app);
    refresh_git_panel_status(app, true);
    sync_status_and_title(app, status_msg);
    if (app.docs_host) algui_layout_apply(app.docs_host);
    if (app.window) {
        if (auto r = alg_window_root(app.window)) {
            algui_layout_apply(r);
            alg_widget_invalidate(r);
        }
    }
}


void close_current_project_cmd(IdeApp& app) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开任何工程");
        return;
    }
    confirm_project_change(app, "关闭工程", [&app]() {
        enter_empty_workspace(app, "已关闭工程");
        log_out(app, ALG_CONSOLE_INFO, "已关闭当前工程并回到空工作区");
    });
}


bool rename_selected_prog_tree_item_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return false;
    if (!app.prog_tree || !app.has_loaded_project || app.safe_view_only) return false;
    const int32_t node_id = algui_tree_selected(app.prog_tree);
    if (node_id < 0 || static_cast<size_t>(node_id) >= app.prog_model.nodes.size()) return false;
    const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
    if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u) {
        rename_folder_cmd(app, nd.folder_index);
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0) {
        rename_form_cmd(app, static_cast<size_t>(nd.form_index));
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 &&
        static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        const size_t ai = static_cast<size_t>(nd.asm_index);
        rename_assembly_cmd(app, ai);
        return true;
    }
    return false;
}


bool delete_selected_prog_tree_item_cmd(IdeApp& app) {
    if (is_debug_readonly(app)) return false;
    if (!app.prog_tree || !app.has_loaded_project || app.safe_view_only) return false;
    const int32_t node_id = algui_tree_selected(app.prog_tree);
    if (node_id < 0 || static_cast<size_t>(node_id) >= app.prog_model.nodes.size()) return false;
    const auto nd = app.prog_model.nodes[static_cast<size_t>(node_id)];
    if (nd.node_kind == TreeNodeKind::Folder && nd.folder_index != 0u) {
        delete_folder_cmd(app, nd.folder_index);
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Form && nd.form_index >= 0) {
        delete_form_cmd(app, static_cast<size_t>(nd.form_index));
        return true;
    }
    if (nd.node_kind == TreeNodeKind::Assembly && nd.asm_index >= 0 &&
        static_cast<size_t>(nd.asm_index) < app.project_doc.raw.program.assemblies.size()) {
        delete_assembly_cmd(app, static_cast<size_t>(nd.asm_index));
        return true;
    }
    if ((nd.node_kind == TreeNodeKind::PicResource || nd.node_kind == TreeNodeKind::SoundResource) &&
        nd.res_id != 0u) {
        delete_binary_resource_cmd(app, nd.res_id, nd.label);
        return true;
    }
    return false;
}

} // namespace easycore_ide
