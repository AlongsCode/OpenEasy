#include "ide_ai_panel.hpp"
#include "ide_commands_internal.hpp"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_git_panel.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <cstdint>
#include <iterator>

namespace easycore_ide {

// ---- 原版易语言 / MFC & VS 2026 IDE 级快捷键注册与命令分发 ---------------------

int32_t execute_ide_accel_command(IdeApp& app, uint32_t command_id) {
    // 若当前存在打开的弹出菜单/组合框弹层，拒绝拦截，交给弹层优先处理
    if (algui_popup_top() != 0) return 0;

    app.hover_tip.hide();
    alg_widget active_ed = app.active_code_editor();
    if (app.universal.source && alg_window_focused_widget(app.window) == app.universal.source) {
        if (command_id == IDE_CMD_UNDO) return algui_edit_box_undo(app.universal.source);
        if (command_id == IDE_CMD_REDO) return algui_edit_box_redo(app.universal.source);
    }
    switch (command_id) {
        case IDE_CMD_TOGGLE_BP:
            toggle_breakpoint_cmd(app, active_ed);
            return 1;
        case IDE_CMD_COND_BP:
            app.intellisense.hide();
            app.sig_help.hide();
            open_cond_breakpoint_dialog(app, true);
            return 1;
        case IDE_CMD_EVAL_EXPR:
            app.intellisense.hide();
            app.sig_help.hide();
            open_eval_expr_dialog(app, true);
            return 1;
        case IDE_CMD_CLEAR_ALL_BP:
            clear_all_breakpoints_cmd(app, active_ed);
            return 1;
        case IDE_CMD_TOGGLE_BOOKMARK:
            toggle_bookmark_cmd(app, active_ed);
            return 1;
        case IDE_CMD_F2_SMART:
            if (app.window && app.prog_tree && alg_window_focused_widget(app.window) == app.prog_tree) {
                if (rename_selected_prog_tree_item_cmd(app)) return 1;
            }
            (void)jump_bookmark_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_NEXT_BOOKMARK:
            (void)jump_bookmark_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_PREV_BOOKMARK:
            (void)jump_bookmark_cmd(app, active_ed, false);
            return 1;
        case IDE_CMD_FIND_NEXT:
            (void)find_in_active_editor_cmd(app, active_ed, true);
            return 1;
        case IDE_CMD_FIND_PREV:
            (void)find_in_active_editor_cmd(app, active_ed, false);
            return 1;
        case IDE_CMD_FOCUS_PROP:
            if (app.dock && app.slot_prop) {
                app.dock_work_visible = true;
                algui::DockPane(app.dock).set_pane_visible(app.slot_prop, true).select(app.slot_prop);
                if (app.prop_grid) alg_widget_set_focus(app.prop_grid);
                sync_status_and_title(app, "已定位到属性面板 (F4)");
                return 1;
            }
            return 0;
        case IDE_CMD_RUN_START:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)run_current_project(app);
            return 1;
        case IDE_CMD_RUN_STOP:
            stop_running_project(app);
            return 1;
        case IDE_CMD_DEBUG_STEP_OVER:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_over_cmd(app);
            return 1;
        case IDE_CMD_DEBUG_STEP_INTO:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_into_cmd(app);
            return 1;
        case IDE_CMD_DEBUG_STEP_OUT:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_step_out_cmd(app);
            return 1;
        case IDE_CMD_DEBUG_RUN_TO_CURSOR:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)debug_run_to_cursor_cmd(app);
            return 1;
        case IDE_CMD_BUILD_DYNAMIC:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Dynamic);
            return 1;
        case IDE_CMD_BUILD_STATIC:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Static);
            return 1;
        case IDE_CMD_BUILD_STATIC_X64:
            app.intellisense.hide();
            app.sig_help.hide();
            prompt_and_build_project(app, core::BuildMode::Static, 1);
            return 1;
        case IDE_CMD_BOOKMARK_JUMP_DLG:
            app.intellisense.hide();
            app.sig_help.hide();
            open_bookmark_jump_dialog(app, true);
            return 1;
        case IDE_CMD_GOTO_DEF:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)jump_to_definition_cmd(app);
            return 1;
        case IDE_CMD_CONTEXT_HELP:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)show_context_help_cmd(app);
            return 1;
        case IDE_CMD_NEXT_ERROR:
            (void)jump_adjacent_error_cmd(app, 1);
            return 1;
        case IDE_CMD_PREV_ERROR:
            (void)jump_adjacent_error_cmd(app, -1);
            return 1;
        case IDE_CMD_PANEL_CONTEXT_MENU: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (!fw) return 0;
            if (fw == app.err_list || fw == app.sym_list) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                float px = wb.x + 28.0f, py = wb.y + 32.0f;
                const int32_t sel = algui_list_view_selected(fw);
                alg_rect rr{};
                if (sel >= 0 && algui_list_view_row_rect(fw, sel, &rr)) {
                    px = rr.x + 36.0f;
                    py = rr.y + rr.h;
                }
                return (fw == app.err_list) ? show_error_list_context_menu(app, px, py)
                                            : show_search_results_context_menu(app, px, py);
            }
            if (try_debug_panel_context_menu(app, fw)) return 1;
            if (fw == app.out_console) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                float px = wb.x + 28.0f, py = wb.y + 24.0f;
                const int32_t sel = algui_console_selected(fw);
                alg_rect lr{};
                if (sel >= 0 && algui_console_line_rect(fw, sel, &lr)) {
                    px = lr.x + 36.0f;
                    py = lr.y + lr.h;
                }
                return show_output_console_context_menu(app, px, py);
            }
            if (fw == app.hint_memo) {
                const alg_rect wb = alg_widget_get_bounds(fw);
                return show_hint_memo_context_menu(app, wb.x + 28.0f, wb.y + 24.0f);
            }
            return 0;
        }
        case IDE_CMD_PANEL_COPY: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw && fw == app.err_list) return copy_selected_error_diag_cmd(app, false) ? 1 : 0;
            if (fw && fw == app.sym_list) return copy_selected_search_hit_cmd(app, false) ? 1 : 0;
            if (fw && fw == app.out_console) return copy_output_console_cmd(app, false) ? 1 : 0;
            if (try_debug_panel_copy(app, fw)) return 1;
            return 0;
        }
        case IDE_CMD_PANEL_SELECT_ALL: {
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw && fw == app.out_console) {
                algui_console_select_all(app.out_console);
                return 1;
            }
            return 0;
        }
        case IDE_CMD_UNDO:
            if (is_active_tab_form(app)) return designer_undo_cmd(app) ? 1 : 0;
            if (active_ed) return algui_code_editor_undo(active_ed) ? 1 : 0;
            return 0;
        case IDE_CMD_REDO:
            if (is_active_tab_form(app)) return designer_redo_cmd(app) ? 1 : 0;
            if (active_ed) return algui_code_editor_redo(active_ed) ? 1 : 0;
            return 0;
        case IDE_CMD_NAV_BACK:
            (void)nav_go_back_cmd(app);
            return 1;
        case IDE_CMD_NAV_FORWARD:
            (void)nav_go_forward_cmd(app);
            return 1;
        case IDE_CMD_PREV_SUB:
        case IDE_CMD_NEXT_SUB: {
            if (is_active_tab_form(app) || !active_ed) return 0;
            const alg_widget fw = app.window ? alg_window_focused_widget(app.window) : 0;
            if (fw != 0 && fw != active_ed && alg_widget_parent(fw) != active_ed) return 0;
            const int32_t act = (command_id == IDE_CMD_PREV_SUB)
                ? ALGUI_CODE_ACT_PREV_SUB : ALGUI_CODE_ACT_NEXT_SUB;
            if (algui_code_editor_can_exec_action(active_ed, act, 0)) {
                app.nav_history.push_before_jump(capture_current_nav_location(app));
                if (algui_code_editor_exec_action(active_ed, act, 0)) {
                    sync_status_and_title(app, command_id == IDE_CMD_PREV_SUB
                        ? "已定位到上一子程序" : "已定位到下一子程序");
                }
            }
            return 1;
        }
        case IDE_CMD_COMMENT_LINES:
        case IDE_CMD_UNCOMMENT_LINES: {
            if (is_active_tab_form(app) || !active_ed) return 0;
            const int32_t act = (command_id == IDE_CMD_COMMENT_LINES)
                ? ALGUI_CODE_ACT_COMMENT_LINES : ALGUI_CODE_ACT_UNCOMMENT_LINES;
            if (algui_code_editor_can_exec_action(active_ed, act, 0) &&
                algui_code_editor_exec_action(active_ed, act, 0)) {
                mark_code_editor_unsaved(app, active_ed);
                sync_status_and_title(app, command_id == IDE_CMD_COMMENT_LINES
                    ? "已屏蔽选中代码行" : "已解除选中代码行屏蔽");
            }
            return 1;
        }
        case IDE_CMD_GOTO_EXEC_ROW:
            if (goto_debug_exec_location_cmd(app)) {
                return 1;
            }
            if (!is_active_tab_form(app) && active_ed) {
                if (algui_code_editor_can_exec_action(active_ed, ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0)) {
                    app.nav_history.push_before_jump(capture_current_nav_location(app));
                    if (algui_code_editor_exec_action(active_ed, ALGUI_CODE_ACT_GOTO_EXEC_ROW, 0)) {
                        sync_status_and_title(app, "已定位到现行执行位置");
                    }
                } else {
                    sync_status_and_title(app, "当前代码页未设置现行执行位置");
                }
                return 1;
            }
            return 0;
        case IDE_CMD_INSERT_GLOBAL:
            app.intellisense.hide();
            app.sig_help.hide();
            insert_global_var_cmd(app);
            return 1;
        case IDE_CMD_INSERT_UNIT:
            app.intellisense.hide();
            app.sig_help.hide();
            insert_current_unit_cmd(app);
            return 1;
        case IDE_CMD_FILE_NEW:
            app.intellisense.hide();
            app.sig_help.hide();
            request_new_project_page(app);
            return 1;
        case IDE_CMD_FIND:
            app.intellisense.hide();
            app.sig_help.hide();
            open_ide_find_bar(app, false);
            return 1;
        case IDE_CMD_REPLACE:
            app.intellisense.hide();
            app.sig_help.hide();
            open_ide_find_bar(app, true);
            return 1;
        case IDE_CMD_SWITCH_FORM_CODE:
            switch_form_and_code_cmd(app);
            return 1;
        case IDE_CMD_MENU_EDITOR:
            app.intellisense.hide();
            app.sig_help.hide();
            open_menu_editor_dialog(app, true);
            return 1;
        case IDE_CMD_BRING_TO_FRONT:
            if (!is_active_tab_form(app)) return 0;
            (void)reorder_selected_designer_units_zorder(app, true);
            return 1;
        case IDE_CMD_SEND_TO_BACK:
            if (!is_active_tab_form(app)) return 0;
            (void)reorder_selected_designer_units_zorder(app, false);
            return 1;
        case IDE_CMD_FILE_SAVE:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)save_current_project(app, false);
            return 1;
        case IDE_CMD_FILE_SAVE_AS:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)save_current_project(app, true);
            return 1;
        case IDE_CMD_FILE_OPEN:
            app.intellisense.hide();
            app.sig_help.hide();
            request_open_eproject_dialog(app);
            return 1;
        case IDE_CMD_TAB_CLOSE:
            (void)close_current_doc_tab_cmd(app);
            return 1;
        case IDE_CMD_TAB_NEXT:
            return cycle_doc_tab_cmd(app, 1) ? 1 : 0;
        case IDE_CMD_TAB_PREV:
            return cycle_doc_tab_cmd(app, -1) ? 1 : 0;
        case IDE_CMD_FILE_EXIT:
            app.intellisense.hide();
            app.sig_help.hide();
            request_exit_ide(app);
            return 1;
        case IDE_CMD_SEARCH_LIB_MODULE:
            app.intellisense.hide();
            app.sig_help.hide();
            open_lib_module_search_dialog(app, true);
            return 1;
        case IDE_CMD_SEARCH_GLOBAL:
            app.intellisense.hide();
            app.sig_help.hide();
            open_global_search_dialog(app, true);
            return 1;
        case IDE_CMD_GLOBAL_REPLACE:
            app.intellisense.hide();
            app.sig_help.hide();
            (void)open_global_replace_dialog(app, true);
            return 1;
        case IDE_CMD_MODULE_QUICK_DROPDOWN:
            app.intellisense.hide();
            app.sig_help.hide();
            toggle_module_quick_dropdown(app);
            return 1;
        case IDE_CMD_SCREEN_COLOR_PICK:
            (void)open_screen_color_picker_dialog(app, true);
            return 1;
        case IDE_CMD_TOGGLE_WORK_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                const alg_widget slot_git = git_panel_slot(app);
                const bool cur_shown = commands_detail::dock_slot_is_shown(app, app.slot_lib) ||
                                       commands_detail::dock_slot_is_shown(app, app.slot_prog) ||
                                       commands_detail::dock_slot_is_shown(app, app.slot_prop) ||
                                       commands_detail::dock_slot_is_shown(app, slot_git);
                app.dock_work_visible = !cur_shown;
                if (app.dock_work_visible) {
                    if (slot_git)      dk.set_pane_visible(slot_git, true);
                    if (app.slot_prop) dk.set_pane_visible(app.slot_prop, true);
                    if (app.slot_lib)  dk.set_pane_visible(app.slot_lib, true);
                    if (app.slot_prog) dk.set_pane_visible(app.slot_prog, true);
                    if (app.slot_prog) dk.select(app.slot_prog);
                } else {
                    if (app.slot_prog) dk.set_pane_visible(app.slot_prog, false);
                    if (app.slot_lib)  dk.set_pane_visible(app.slot_lib, false);
                    if (app.slot_prop) dk.set_pane_visible(app.slot_prop, false);
                    if (slot_git)      dk.set_pane_visible(slot_git, false);
                }
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_STATUS_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                const auto dbg_slots = debug_dock_slots(app);
                const bool cur_shown = commands_detail::dock_slot_is_shown(app, app.slot_hint) ||
                                       commands_detail::dock_slot_is_shown(app, app.slot_errors) ||
                                       commands_detail::dock_slot_is_shown(app, app.slot_output) ||
                                       commands_detail::dock_slot_is_shown(app, app.slot_sym) ||
                                       commands_detail::dock_slot_is_shown(app, dbg_slots.stk) ||
                                       commands_detail::dock_slot_is_shown(app, dbg_slots.var) ||
                                       commands_detail::dock_slot_is_shown(app, dbg_slots.wat) ||
                                       commands_detail::dock_slot_is_shown(app, dbg_slots.telemetry);
                app.dock_status_visible = !cur_shown;
                if (app.dock_status_visible) {
                    if (dbg_slots.telemetry) dk.set_pane_visible(dbg_slots.telemetry, true);
                    if (dbg_slots.wat)       dk.set_pane_visible(dbg_slots.wat, true);
                    if (dbg_slots.var)       dk.set_pane_visible(dbg_slots.var, true);
                    if (dbg_slots.stk)       dk.set_pane_visible(dbg_slots.stk, true);
                    if (app.slot_sym)        dk.set_pane_visible(app.slot_sym, true);
                    if (app.slot_errors)     dk.set_pane_visible(app.slot_errors, true);
                    if (app.slot_output)     dk.set_pane_visible(app.slot_output, true);
                    if (app.slot_hint)       dk.set_pane_visible(app.slot_hint, true);
                    if (app.slot_hint)       dk.select(app.slot_hint);
                } else {
                    if (app.slot_hint)       dk.set_pane_visible(app.slot_hint, false);
                    if (app.slot_output)     dk.set_pane_visible(app.slot_output, false);
                    if (app.slot_errors)     dk.set_pane_visible(app.slot_errors, false);
                    if (app.slot_sym)        dk.set_pane_visible(app.slot_sym, false);
                    if (dbg_slots.stk)       dk.set_pane_visible(dbg_slots.stk, false);
                    if (dbg_slots.var)       dk.set_pane_visible(dbg_slots.var, false);
                    if (dbg_slots.wat)       dk.set_pane_visible(dbg_slots.wat, false);
                    if (dbg_slots.telemetry) dk.set_pane_visible(dbg_slots.telemetry, false);
                }
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK:
            if (!app.dock) return 0;
            {
                sync_view_menu_checks(app);
                const bool show = !app.dock_work_visible || !app.dock_status_visible;
                if (app.dock_work_visible != show) (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
                if (app.dock_status_visible != show) (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
            }
            sync_toolbar_state(app);
            return 1;
        case IDE_CMD_TOGGLE_PROP_DOCK:
            if (!app.dock || !app.slot_prop) return 0;
            {
                algui::DockPane dk(app.dock);
                app.dock_work_visible = true;
                dk.set_pane_visible(app.slot_prop, true).select(app.slot_prop);
                if (app.prop_grid) alg_widget_set_focus(app.prop_grid);
            }
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_TOGGLE_TOOLBOX_DOCK:
            if (!app.dock) return 0;
            {
                algui::DockPane dk(app.dock);
                app.toolbox_visible_pref = !app.toolbox_visible_pref;
                if (app.slot_toolbox) {
                    dk.set_pane_visible(app.slot_toolbox, is_active_tab_form(app) && app.toolbox_visible_pref);
                }
            }
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_VIEW_AI:
            show_ai_panel(app, true);
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_VIEW_GIT:
            show_git_panel(app);
            sync_view_menu_checks(app);
            return 1;
        case IDE_CMD_TOOLS_AI_SETTINGS:
            (void)open_ai_settings_dialog(app, true);
            return 1;
        case IDE_CMD_MENU_BAR_0:
        case IDE_CMD_MENU_BAR_1:
        case IDE_CMD_MENU_BAR_2:
        case IDE_CMD_MENU_BAR_3:
        case IDE_CMD_MENU_BAR_4:
        case IDE_CMD_MENU_BAR_5:
        case IDE_CMD_MENU_BAR_6:
        case IDE_CMD_MENU_BAR_7:
        case IDE_CMD_MENU_BAR_8:
        case IDE_CMD_MENU_BAR_9:
            if (app.menu_bar) {
                const int32_t idx = static_cast<int32_t>(command_id - IDE_CMD_MENU_BAR_0);
                if (idx == 2) sync_view_menu_checks(app);
                app.intellisense.hide();
                app.sig_help.hide();
                algui_menu_bar_set_open(app.menu_bar, idx);
                return 1;
            }
            return 0;
        default:
            return 0;
    }
}


void install_ide_accelerators(IdeApp& app) {
    if (!app.window) return;
    static constexpr alg_accel_entry kIdeAccelerators[] = {
        // 功能键 F1：上下文命令/组件/符号完整说明 -> 底部「提示」页
        {IDE_CMD_CONTEXT_HELP,       ALG_KEY_NONE, 0x70, 0u},
        // 功能键 F9：断点与调试
        {IDE_CMD_TOGGLE_BP,          ALG_KEY_NONE, 0x78, 0u},
        {IDE_CMD_COND_BP,            ALG_KEY_NONE, 0x78, ALG_ACCEL_CTRL},
        {IDE_CMD_EVAL_EXPR,          ALG_KEY_NONE, 0x78, ALG_ACCEL_SHIFT},
        {IDE_CMD_CLEAR_ALL_BP,       ALG_KEY_NONE, 0x78, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        // 功能键 F8：单步跟踪 / 步入 / 返回 / 执行到光标处（Alt+F8 保留给错误列表定位）
        {IDE_CMD_DEBUG_STEP_OVER,    ALG_KEY_NONE, 0x77, 0u},
        {IDE_CMD_DEBUG_STEP_INTO,    ALG_KEY_NONE, 0x77, ALG_ACCEL_SHIFT},
        {IDE_CMD_DEBUG_RUN_TO_CURSOR,ALG_KEY_NONE, 0x77, ALG_ACCEL_CTRL},
        {IDE_CMD_DEBUG_STEP_OUT,     ALG_KEY_NONE, 0x77, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_NEXT_ERROR,         ALG_KEY_NONE, 0x77, ALG_ACCEL_ALT},
        {IDE_CMD_PREV_ERROR,         ALG_KEY_NONE, 0x77, ALG_ACCEL_ALT | ALG_ACCEL_SHIFT},
        // 底部面板聚焦快捷（仅作用于 err_list / sym_list / out_console / hint_memo 的 FALLBACK）
        {IDE_CMD_PANEL_CONTEXT_MENU, ALG_KEY_NONE, 0x79, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PANEL_COPY,         ALG_KEY_NONE, 'C',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PANEL_SELECT_ALL,   ALG_KEY_NONE, 'A',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        // 撤销 / 重做 FALLBACK：确保焦点暂时停留在错误列表/工具栏/停靠标签页时，Ctrl+Z / Ctrl+Y 仍能操作当前代码页/设计器
        {IDE_CMD_UNDO,               ALG_KEY_NONE, 'Z',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_REDO,               ALG_KEY_NONE, 'Y',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_REDO,               ALG_KEY_NONE, 'Z',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        // 功能键 F2 / F6：书签切换与前后跳转（F2 走智能 FALLBACK：属性框就地编辑 > 程序树重命名 > 跳转后书签）
        {IDE_CMD_TOGGLE_BOOKMARK,    ALG_KEY_NONE, 0x71, ALG_ACCEL_CTRL},
        {IDE_CMD_TOGGLE_BOOKMARK,    ALG_KEY_NONE, 0x75, ALG_ACCEL_CTRL},
        {IDE_CMD_F2_SMART,           ALG_KEY_NONE, 0x71, ALG_ACCEL_FALLBACK},
        {IDE_CMD_NEXT_BOOKMARK,      ALG_KEY_NONE, 0x75, ALG_ACCEL_FALLBACK},
        {IDE_CMD_PREV_BOOKMARK,      ALG_KEY_NONE, 0x71, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_PREV_BOOKMARK,      ALG_KEY_NONE, 0x75, ALG_ACCEL_SHIFT | ALG_ACCEL_FALLBACK},
        // 功能键 F3 / F4 / F5 / F7
        {IDE_CMD_FIND_NEXT,          ALG_KEY_NONE, 0x72, 0u},
        {IDE_CMD_FIND_PREV,          ALG_KEY_NONE, 0x72, ALG_ACCEL_SHIFT},
        {IDE_CMD_FOCUS_PROP,         ALG_KEY_NONE, 0x73, 0u},
        {IDE_CMD_RUN_START,          ALG_KEY_NONE, 0x74, 0u},
        {IDE_CMD_RUN_STOP,           ALG_KEY_NONE, 0x74, ALG_ACCEL_CTRL},
        {IDE_CMD_BUILD_DYNAMIC,      ALG_KEY_NONE, 0x76, 0u},
        {IDE_CMD_BUILD_STATIC,       ALG_KEY_NONE, 0x76, ALG_ACCEL_SHIFT},
        {IDE_CMD_BUILD_STATIC_X64,   ALG_KEY_NONE, 0x76, ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_BOOKMARK_JUMP_DLG,  ALG_KEY_NONE, 0x76, ALG_ACCEL_CTRL},
        // 跨页符号跳转、导航历史栈与代码段快捷操作（严格对齐原版易语言：Ctrl+J 跳回先前位置，Alt+←/→ 留给代码编辑器折叠/参数展开）
        {IDE_CMD_GOTO_DEF,           ALG_KEY_NONE,  'B',  ALG_ACCEL_CTRL},
        {IDE_CMD_NAV_BACK,           ALG_KEY_NONE,  'J',  ALG_ACCEL_CTRL},
        {IDE_CMD_NAV_FORWARD,        ALG_KEY_NONE,  'J',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_PREV_SUB,           ALG_KEY_UP,    0,    ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_NEXT_SUB,           ALG_KEY_DOWN,  0,    ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_COMMENT_LINES,      ALG_KEY_NONE,  'K',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_UNCOMMENT_LINES,    ALG_KEY_NONE,  'M',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_GOTO_EXEC_ROW,      ALG_KEY_NONE,  0xBE, ALG_ACCEL_CTRL}, // Win32 VK_OEM_PERIOD
        {IDE_CMD_GOTO_EXEC_ROW,      ALG_KEY_NONE,  '.',  ALG_ACCEL_CTRL}, // X11 XK_period
        // Ctrl+<Letter> / Ctrl+Tab 全局 IDE 快捷键
        {IDE_CMD_INSERT_GLOBAL,      ALG_KEY_NONE, 'G',  ALG_ACCEL_CTRL},
        {IDE_CMD_INSERT_UNIT,        ALG_KEY_NONE, 'N',  ALG_ACCEL_CTRL},
        {IDE_CMD_FILE_NEW,           ALG_KEY_NONE, 'N',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FIND,               ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL},
        {IDE_CMD_REPLACE,            ALG_KEY_NONE, 'H',  ALG_ACCEL_CTRL},
        {IDE_CMD_SWITCH_FORM_CODE,   ALG_KEY_NONE, 'U',  ALG_ACCEL_CTRL},
        {IDE_CMD_MENU_EDITOR,        ALG_KEY_NONE, 'E',  ALG_ACCEL_CTRL},
        {IDE_CMD_BRING_TO_FRONT,     ALG_KEY_NONE, 'T',  ALG_ACCEL_CTRL | ALG_ACCEL_FALLBACK},
        {IDE_CMD_FILE_SAVE,          ALG_KEY_NONE, 'S',  ALG_ACCEL_CTRL},
        {IDE_CMD_FILE_SAVE_AS,       ALG_KEY_NONE, 'S',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FILE_OPEN,          ALG_KEY_NONE, 'O',  ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_CLOSE,          ALG_KEY_NONE, 'W',  ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_NEXT,           ALG_KEY_TAB,  0,    ALG_ACCEL_CTRL},
        {IDE_CMD_TAB_PREV,           ALG_KEY_TAB,  0,    ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_FILE_EXIT,          ALG_KEY_NONE, 0x73, ALG_ACCEL_ALT},
        {IDE_CMD_SEARCH_LIB_MODULE,  ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_SEARCH_GLOBAL,      ALG_KEY_NONE, 'F',  ALG_ACCEL_CTRL | ALG_ACCEL_ALT},
        {IDE_CMD_GLOBAL_REPLACE,        ALG_KEY_NONE, 'H',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_MODULE_QUICK_DROPDOWN, ALG_KEY_NONE, 'M',  ALG_ACCEL_ALT},
        {IDE_CMD_SCREEN_COLOR_PICK,  ALG_KEY_NONE, 'C',  ALG_ACCEL_CTRL | ALG_ACCEL_ALT},
        // Alt+1 / Alt+2 / Alt+3 / Alt+4：切换工作夹 / 状态夹 / 工作夹与状态夹 / 窗口组件箱
        {IDE_CMD_TOGGLE_WORK_DOCK,            ALG_KEY_NONE, '1',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_STATUS_DOCK,          ALG_KEY_NONE, '2',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK, ALG_KEY_NONE, '3',  ALG_ACCEL_ALT},
        {IDE_CMD_TOGGLE_TOOLBOX_DOCK,         ALG_KEY_NONE, '4',  ALG_ACCEL_ALT},
        {IDE_CMD_VIEW_AI,            ALG_KEY_NONE, 'A',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        {IDE_CMD_VIEW_GIT,           ALG_KEY_NONE, 'G',  ALG_ACCEL_CTRL | ALG_ACCEL_SHIFT},
        // Alt+F/E/V/I/R/C/T/W/H：顶部菜单栏标准助记键展开
        {IDE_CMD_MENU_BAR_0,         ALG_KEY_NONE, 'F',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_1,         ALG_KEY_NONE, 'E',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_2,         ALG_KEY_NONE, 'V',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_3,         ALG_KEY_NONE, 'I',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_4,         ALG_KEY_NONE, 'R',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_5,         ALG_KEY_NONE, 'C',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_6,         ALG_KEY_NONE, 'T',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_7,         ALG_KEY_NONE, 'W',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
        {IDE_CMD_MENU_BAR_8,         ALG_KEY_NONE, 'H',  ALG_ACCEL_ALT | ALG_ACCEL_FALLBACK},
    };
    alg_window_set_accelerators(app.window, kIdeAccelerators,
                                static_cast<int32_t>(std::size(kIdeAccelerators)));
    alg_window_on_command(app.window, [](alg_window, uint32_t cmd_id, void* u) -> int32_t {
        return execute_ide_accel_command(*static_cast<IdeApp*>(u), cmd_id);
    }, &app);
}

} // namespace easycore_ide
