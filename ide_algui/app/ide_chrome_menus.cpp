#include "../../branding/product.h"
#include "ide_ai_panel.hpp"
#include "ide_chrome_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>

namespace easycore_ide {

// ---- 顶部合并标题栏菜单（F.程序 … H.帮助） ---------------------------------

alg_widget make_popup_menu(IdeApp& app) {
    auto m = alg_widget_create_ex(alg_window_root(app.window), ALGUI_CLASS_MENU, &kZeroRect);
    if (!m) return 0;
    alg_widget_set_font_size(m, 12.0f);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_WIDTH, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_ITEM_H, 24.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(m, ALGUI_STYLE_MENU_LEFT_W, 22.0f, ALG_STYLE_ANY_STATE);
    style_ide_popup_menu(m, app.light_theme);
    app.popup_menus.push_back(m);
    return m;
}

namespace chrome_detail {

void bind_top_menu_dispatch(IdeApp& app, alg_widget m) {
    algui_menu_on_pick(m, [](alg_widget mw, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto mit = a.top_menu_actions.find(mw);
        if (mit != a.top_menu_actions.end()) {
            auto ait = mit->second.find(id);
            if (ait != mit->second.end() && ait->second) {
                auto fn = ait->second;
                fn();
                return;
            }
        }
        const char* txt = algui_menu_item_text(mw, id);
        log_out(a, ALG_CONSOLE_INFO, std::string("菜单命令: ") + (txt ? txt : ""));
    }, &app);
}

int32_t add_top_menu_item(IdeApp& app, alg_widget m, int32_t parent_id,
                          const char* text, const char* shortcut,
                          int32_t flags, std::function<void()> fn) {
    const int32_t id = algui_menu_add_item(m, parent_id, text, flags);
    if (id >= 0 && shortcut && shortcut[0]) {
        algui_menu_set_item_shortcut(m, id, shortcut);
    }
    if (id >= 0 && (flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
        app.top_menu_actions[m][id] = std::move(fn);
    }
    return id;
}

int32_t add_edit_menu_item(IdeApp& app, alg_widget m, int32_t parent_id,
                           const char* text, const char* shortcut,
                           int32_t flags, std::function<void()> fn) {
    const int32_t id = add_top_menu_item(app, m, parent_id, text, shortcut, flags, std::move(fn));
    if (id >= 0 && !(flags & ALGUI_MENU_ITEM_DISABLED)) {
        app.edit_menu_items.emplace_back(m, id);
        if (is_debug_readonly(app)) algui_menu_set_item_flags(m, id, flags | ALGUI_MENU_ITEM_DISABLED);
    }
    return id;
}

} // namespace chrome_detail

void rebuild_recent_files_menu(IdeApp& app) {
    if (!app.recent_menu) return;
    algui_menu_close(app.recent_menu);
    algui_menu_clear(app.recent_menu);
    app.prog_menu_actions.clear();

    auto add_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                        int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(app.recent_menu, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(app.recent_menu, id, shortcut);
        }
        if (id >= 0 && (flags & ALGUI_MENU_ITEM_DISABLED) == 0 && fn) {
            app.prog_menu_actions[id] = std::move(fn);
        }
        return id;
    };

    add_item(-1, "N.新建工程（起始页）...", "Ctrl+Shift+N", 0, [&app]() { request_new_project_page(app); });
    add_item(-1, "O.打开工程...", "Ctrl+O", 0, [&app]() { request_open_eproject_dialog(app); });
    add_item(-1, "打开文本目录工程 (.eproj)...", "", 0, [&app]() { request_open_ez_project_dir_dialog(app); });
    add_item(-1, "S.保存", "Ctrl+S", 0, [&app]() { (void)save_current_project(app, false); });
    add_item(-1, "A.另存为...", "Ctrl+Shift+S", 0, [&app]() { (void)save_current_project(app, true); });
    add_item(-1, "导出为文本目录工程 (.eproj)...", "", 0, [&app]() { request_export_ez_project_dialog(app); });
    add_item(-1, "导出为旧版二进制 .e...", "", 0, [&app]() { request_export_legacy_e_dialog(app); });
    add_item(-1, "B.历史备份与恢复...", "", 0, [&app]() { (void)open_backup_history_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "从 GitHub / Gitee 克隆工程...", "", 0, [&app]() { (void)open_git_clone_dialog(app, true); });
    add_item(-1, "发布工程到 GitHub / Gitee...", "", 0, [&app]() { (void)open_git_publish_dialog(app, true); });
    add_item(-1, "Git 账号与身份配置...", "", 0, [&app]() { (void)open_git_accounts_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "C.关闭工程", "", 0, [&app]() { close_current_project_cmd(app); });
    add_item(-1, "D.打开工程所在目录", "", 0, [&app]() { open_project_folder_cmd(app); });
    const int32_t recent_sub = algui_menu_add_item(app.recent_menu, -1, "R.最近打开的工程", ALGUI_MENU_ITEM_SUB);
    if (recent_sub >= 0) {
        if (app.recent_files.empty()) {
            algui_menu_add_item(app.recent_menu, recent_sub, "(无最近打开的工程)", ALGUI_MENU_ITEM_DISABLED);
        } else {
            const size_t n = std::min<size_t>(app.recent_files.size(), 10u);
            for (size_t i = 0; i < n; ++i) {
                const std::string path = app.recent_files[i];
                const auto fpath = core::utf8_to_fs_path(path);
                const std::string fname = core::fs_path_to_utf8(fpath.filename());
                std::string disp = std::to_string(i + 1) + ". ";
                if (easy_lang::is_eproj_path(fpath)) {
                    const std::string stem = core::fs_path_to_utf8(fpath.stem());
                    disp += (stem.empty() ? fname : stem) + " [Easy]  (" +
                            core::fs_path_to_utf8(fpath.parent_path()) + ")";
                } else if (core::is_ez_project_path(fpath)) {
                    const auto manifest = core::resolve_ez_manifest_path(fpath);
                    const auto root = core::resolve_ez_project_root(fpath);
                    const std::string label = !manifest.empty()
                        ? core::fs_path_to_utf8(manifest.stem())
                        : core::fs_path_to_utf8(root.filename());
                    disp += (label.empty() ? fname : label) + " [Easy]  (" +
                            core::fs_path_to_utf8(root) + ")";
                } else if (path.size() <= 54u) {
                    disp += path;
                } else {
                    disp += (fname.empty() ? path : fname) + "  (" +
                            core::fs_path_to_utf8(fpath.parent_path().filename()) + ")";
                }
                add_item(recent_sub, disp.c_str(), "", 0, [&app, path]() {
                    confirm_project_change(app, "打开最近工程", [&app, path]() {
                        request_open_eproject(app, path, true);
                    });
                });
            }
            algui_menu_add_separator(app.recent_menu, recent_sub);
            add_item(recent_sub, "清空最近记录", "", 0, [&app]() {
                app.recent_files.clear();
                if (!app.suppress_mru_persist) {
                    (void)core::save_ide_recent_files({});
                }
                rebuild_recent_files_menu(app);
                log_out(app, ALG_CONSOLE_INFO, "已清空最近打开的文件记录");
                sync_status_and_title(app, "已清空最近打开的文件记录");
            });
        }
    }
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "U.程序配置...", "", 0, [&app]() { open_program_config_dialog(app, true); });
    algui_menu_add_separator(app.recent_menu, -1);
    add_item(-1, "X.退出", "Alt+F4", 0, [&app]() { request_exit_ide(app); });
    refresh_welcome_recent_list(app);
}

void rebuild_insert_menu(IdeApp& app) {
    alg_widget m_insert = app.insert_menu;
    if (!m_insert) return;
    algui_menu_close(m_insert);
    algui_menu_clear(m_insert);
    app.top_menu_actions[m_insert].clear();
    std::erase_if(app.edit_menu_items, [&](const auto& p) { return p.first == m_insert; });

    auto add_top_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                            int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = algui_menu_add_item(m_insert, parent_id, text, flags);
        if (id >= 0 && shortcut && shortcut[0]) {
            algui_menu_set_item_shortcut(m_insert, id, shortcut);
        }
        if (id >= 0 && fn) {
            app.top_menu_actions[m_insert][id] = std::move(fn);
        }
        return id;
    };
    auto add_edit_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                             int32_t flags, std::function<void()> fn) -> int32_t {
        const int32_t id = add_top_item(parent_id, text, shortcut, flags, std::move(fn));
        if (id >= 0 && !(flags & ALGUI_MENU_ITEM_DISABLED)) {
            app.edit_menu_items.emplace_back(m_insert, id);
            if (is_debug_readonly(app)) algui_menu_set_item_flags(m_insert, id, flags | ALGUI_MENU_ITEM_DISABLED);
        }
        return id;
    };

    app.insert_form_id = add_edit_item(-1, "W.新窗口", "", 0, [&app]() { insert_new_form_cmd(app); });
    const bool page_enabled = app.has_loaded_project && !app.empty_workspace && !is_debug_readonly(app) &&
                              !app.safe_view_only && active_designer(app).supports_pages();
    app.insert_page_id = add_top_item(-1, "P.新建页面", "",
                                      page_enabled ? 0 : ALGUI_MENU_ITEM_DISABLED,
                                      [&app]() { insert_new_form_cmd(app, true); });
    add_edit_item(-1, "N.新子程序", "Ctrl+N", 0, [&app]() { insert_subprogram_cmd(app); });
    add_edit_item(-1, "A.程序集", "", 0, [&app]() { insert_assembly_cmd(app, false); });
    add_edit_item(-1, "C.类模块", "", 0, [&app]() { insert_assembly_cmd(app, true); });
    algui_menu_add_separator(m_insert, -1);
    add_edit_item(-1, "G.全局变量", "Ctrl+G", 0, [&app]() { insert_global_var_cmd(app); });
    add_edit_item(-1, "K.常量", "", 0, [&app]() { insert_constant_cmd(app); });
    add_edit_item(-1, "D.自定义数据类型", "", 0, [&app]() { insert_datatype_cmd(app); });
    add_edit_item(-1, "L.动态库命令", "", 0, [&app]() { insert_dll_cmd(app); });
    algui_menu_add_separator(m_insert, -1);
    add_edit_item(-1, "导入资源...", "", 0, [&app]() { (void)open_batch_import_resources_dialog(app, true); });
    add_top_item(-1, "长文本输入...", "", 0, [&app]() { open_long_text_dialog(app, true); });
    algui_menu_add_separator(m_insert, -1);
    add_top_item(-1, "新建文件夹...", "", 0, [&app]() { create_folder_cmd(app, 0, 0); });
    add_top_item(-1, "T.整理文件夹...", "", 0, [&app]() { open_folder_organize_dialog(app, true); });

    // 支持库插件插入菜单项（按当前启用支持库过滤）
    const auto enabled_stems = core::collect_enabled_library_stems(
        app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
    const auto plugin_groups = core::collect_enabled_insert_contributions(
        app.meta_catalog, enabled_stems, &app.sdk_meta);
    if (!plugin_groups.empty()) {
        algui_menu_add_separator(m_insert, -1);
        for (const auto& grp : plugin_groups) {
            const int32_t sub_id = algui_menu_add_item(
                m_insert, -1, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
            if (sub_id < 0) continue;
            for (const auto& entry : grp.items) {
                add_edit_item(sub_id, entry.item.label.c_str(), "", 0, [&app, entry]() {
                    (void)open_plugin_insert_template_dialog(app, entry, true);
                });
            }
        }
    }
}

namespace {

using chrome_detail::add_edit_menu_item;
using chrome_detail::add_top_menu_item;
using chrome_detail::bind_top_menu_dispatch;

alg_widget build_edit_popup_menu(IdeApp& app) {
    auto m_edit = make_popup_menu(app);
    bind_top_menu_dispatch(app, m_edit);
    add_edit_menu_item(app, m_edit, -1, "U.撤销", "Ctrl+Z", 0, [&app]() {
        if (is_active_tab_form(app)) (void)designer_undo_cmd(app);
        else if (auto ce = app.active_code_editor()) algui_code_editor_undo(ce);
        sync_toolbar_state(app);
    });
    add_edit_menu_item(app, m_edit, -1, "R.重复", "Ctrl+Y", 0, [&app]() {
        if (is_active_tab_form(app)) (void)designer_redo_cmd(app);
        else if (auto ce = app.active_code_editor()) algui_code_editor_redo(ce);
        sync_toolbar_state(app);
    });
    algui_menu_add_separator(m_edit, -1);
    add_edit_menu_item(app, m_edit, -1, "T.剪切", "Ctrl+X", 0, [&app]() { edit_clipboard_cut(app); sync_toolbar_state(app); });
    add_top_menu_item(app, m_edit, -1, "C.复制", "Ctrl+C", 0, [&app]() { edit_clipboard_copy(app); sync_toolbar_state(app); });
    add_edit_menu_item(app, m_edit, -1, "P.粘贴", "Ctrl+V", 0, [&app]() { edit_clipboard_paste(app); sync_toolbar_state(app); });
    add_edit_menu_item(app, m_edit, -1, "D.删除", "Delete", 0, [&app]() { edit_delete_selection(app); sync_toolbar_state(app); });
    add_top_menu_item(app, m_edit, -1, "A.全选", "Ctrl+A", 0, [&app]() { edit_select_all(app); sync_toolbar_state(app); });
    algui_menu_add_separator(m_edit, -1);
    add_top_menu_item(app, m_edit, -1, "F.开始寻找...", "Ctrl+F", 0, [&app]() { open_ide_find_bar(app, false); });
    add_top_menu_item(app, m_edit, -1, "N.查找下一个", "F3", 0, [&app]() { (void)find_in_active_editor_cmd(app, app.active_code_editor(), true); });
    add_top_menu_item(app, m_edit, -1, "L.查找上一个", "Shift+F3", 0, [&app]() { (void)find_in_active_editor_cmd(app, app.active_code_editor(), false); });
    add_edit_menu_item(app, m_edit, -1, "H.寻找替换...", "Ctrl+H", 0, [&app]() { open_ide_find_bar(app, true); });
    add_top_menu_item(app, m_edit, -1, "E.整体搜寻...", "Ctrl+Alt+F", 0, [&app]() { open_global_search_dialog(app, true); });
    add_edit_menu_item(app, m_edit, -1, "整体搜寻替换...", "Ctrl+Shift+H", 0, [&app]() { (void)open_global_replace_dialog(app, true); });
    algui_menu_add_separator(m_edit, -1);
    add_top_menu_item(app, m_edit, -1, "G.转到定义", "Ctrl+B", 0, [&app]() { (void)jump_to_definition_cmd(app); });
    add_top_menu_item(app, m_edit, -1, "J.跳回先前位置", "Ctrl+J", 0, [&app]() { (void)nav_go_back_cmd(app); });
    add_top_menu_item(app, m_edit, -1, "向前导航", "Ctrl+Shift+J", 0, [&app]() { (void)nav_go_forward_cmd(app); });
    add_top_menu_item(app, m_edit, -1, "下一条错误", "Alt+F8", 0, [&app]() { (void)jump_adjacent_error_cmd(app, 1); });
    add_top_menu_item(app, m_edit, -1, "上一条错误", "Alt+Shift+F8", 0, [&app]() { (void)jump_adjacent_error_cmd(app, -1); });
    algui_menu_add_separator(m_edit, -1);
    add_edit_menu_item(app, m_edit, -1, "K.屏蔽代码行", "Ctrl+K", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_COMMENT_LINES);
    });
    add_edit_menu_item(app, m_edit, -1, "M.解除屏蔽", "Ctrl+M", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_UNCOMMENT_LINES);
    });
    const int32_t bm_sub = algui_menu_add_item(m_edit, -1, "B.书签", ALGUI_MENU_ITEM_SUB);
    if (bm_sub >= 0) {
        add_top_menu_item(app, m_edit, bm_sub, "设置或取消书签", "Ctrl+F6", 0, [&app]() {
            toggle_bookmark_cmd(app, app.active_code_editor());
        });
        add_top_menu_item(app, m_edit, bm_sub, "到后书签", "F6", 0, [&app]() {
            (void)jump_bookmark_cmd(app, app.active_code_editor(), true);
        });
        add_top_menu_item(app, m_edit, bm_sub, "到前书签", "Shift+F6", 0, [&app]() {
            (void)jump_bookmark_cmd(app, app.active_code_editor(), false);
        });
        algui_menu_add_separator(m_edit, bm_sub);
        add_top_menu_item(app, m_edit, bm_sub, "书签跳转...", "Ctrl+F7", 0, [&app]() {
            open_bookmark_jump_dialog(app, true);
        });
        add_top_menu_item(app, m_edit, bm_sub, "清除当前页全部书签", "", 0, [&app]() {
            clear_all_bookmarks_cmd(app, app.active_code_editor());
        });
    }
    return m_edit;
}

alg_widget build_view_popup_menu(IdeApp& app) {
    auto m_view = make_popup_menu(app);
    app.view_menu = m_view;
    bind_top_menu_dispatch(app, m_view);
    app.view_menu_checks = {};

    const auto tb_menu = algui_menu_add_item(m_view, -1, "工具条", ALGUI_MENU_ITEM_SUB);
    auto toggle_dock_slot = [&app](alg_widget slot) {
        if (!app.dock || !slot) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, slot, &rc) != 0;
        algui::DockPane(app.dock).set_pane_visible(slot, !shown);
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    };
    app.view_menu_checks.std_tb = add_top_menu_item(app, m_view, tb_menu, "标准工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_std_tb);
    });
    app.view_menu_checks.build_tb = add_top_menu_item(app, m_view, tb_menu, "快速编译工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_build_tb);
    });
    app.view_menu_checks.align_tb = add_top_menu_item(app, m_view, tb_menu, "对齐工具条", "", ALGUI_MENU_ITEM_CHECK, [&app, toggle_dock_slot]() {
        toggle_dock_slot(app.slot_align_tb);
    });
    app.view_menu_checks.statusbar = add_top_menu_item(app, m_view, tb_menu, "状态条", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.statusbar) return;
        const bool shown = alg_widget_is_visible(app.statusbar) != 0;
        alg_widget_set_visible(app.statusbar, shown ? 0 : 1);
        if (app.root_col) algui_layout_apply(app.root_col);
        if (app.window) alg_widget_invalidate(alg_window_root(app.window));
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, tb_menu);
    app.view_menu_checks.work_dock = add_top_menu_item(app, m_view, tb_menu, "工作夹", "Alt+1", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.status_dock = add_top_menu_item(app, m_view, tb_menu, "状态夹", "Alt+2", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.work_and_status = add_top_menu_item(app, m_view, tb_menu, "工作夹与状态夹", "Alt+3", ALGUI_MENU_ITEM_CHECK, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.toolbox = add_top_menu_item(app, m_view, tb_menu, "窗口组件箱", "Alt+4", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!app.dock || !app.slot_toolbox) return;
        alg_rect rc{};
        const bool shown = algui_dock_pane_rect(app.dock, app.slot_toolbox, &rc) != 0;
        app.toolbox_visible_pref = !shown;
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, !shown);
        if (!shown) algui::DockPane(app.dock).select(app.slot_toolbox);
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.ai = add_top_menu_item(app, m_view, tb_menu, "AI 助手", "Ctrl+Shift+A", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!toggle_ai_panel(app)) return;
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    app.view_menu_checks.git = add_top_menu_item(app, m_view, tb_menu, "版本控制 (Git)", "Ctrl+Shift+G", ALGUI_MENU_ITEM_CHECK, [&app]() {
        if (!toggle_git_panel(app)) return;
        sync_toolbar_state(app);
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, tb_menu);
    add_top_menu_item(app, m_view, tb_menu, "恢复默认界面布局", "", 0, [&app]() {
        reset_dock_layout_cmd(app);
    });

    const auto pane_menu = algui_menu_add_item(m_view, -1, "切换面板", ALGUI_MENU_ITEM_SUB);
    add_top_menu_item(app, m_view, pane_menu, "支持库", "", 0, [&app]() {
        if (app.dock && app.slot_lib) {
            app.dock_work_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_lib, true).select(app.slot_lib);
            sync_view_menu_checks(app);
        }
    });
    add_top_menu_item(app, m_view, pane_menu, "程序树", "", 0, [&app]() {
        if (app.dock && app.slot_prog) {
            app.dock_work_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
            sync_view_menu_checks(app);
        }
    });
    add_top_menu_item(app, m_view, pane_menu, "属性", "F4", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_FOCUS_PROP);
        sync_view_menu_checks(app);
    });
    add_top_menu_item(app, m_view, pane_menu, "版本控制 (Git)", "Ctrl+Shift+G", 0, [&app]() {
        show_git_panel(app);
        sync_view_menu_checks(app);
    });
    algui_menu_add_separator(m_view, pane_menu);
    add_top_menu_item(app, m_view, pane_menu, "提示", "", 0, [&app]() {
        if (app.dock && app.slot_hint) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
            sync_view_menu_checks(app);
        }
    });
    add_top_menu_item(app, m_view, pane_menu, "错误列表", "", 0, [&app]() {
        if (app.dock && app.slot_errors) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
            sync_view_menu_checks(app);
        }
    });
    add_top_menu_item(app, m_view, pane_menu, "输出", "", 0, [&app]() {
        if (app.dock && app.slot_output) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
            sync_view_menu_checks(app);
        }
    });
    add_top_menu_item(app, m_view, pane_menu, "查找符号结果", "", 0, [&app]() {
        if (app.dock && app.slot_sym) {
            app.dock_status_visible = true;
            algui::DockPane(app.dock).set_pane_visible(app.slot_sym, true).select(app.slot_sym);
            sync_view_menu_checks(app);
        }
    });

    const auto ui_menu = algui_menu_add_item(m_view, -1, "全平台界面", ALGUI_MENU_ITEM_SUB);
    add_top_menu_item(app, m_view, ui_menu, "返回设计页", "", 0, [&app]() { open_universal_designer(app); });
    add_top_menu_item(app, m_view, ui_menu, "桌面预览", "", 0, [&app]() { universal::preview(app, 1); });
    add_top_menu_item(app, m_view, ui_menu, "手机竖屏预览", "", 0, [&app]() { universal::preview(app, 2); });
    add_top_menu_item(app, m_view, ui_menu, "手机横屏预览", "", 0, [&app]() { universal::preview(app, 3); });
    add_top_menu_item(app, m_view, ui_menu, "平板预览", "", 0, [&app]() { universal::preview(app, 4); });
    add_top_menu_item(app, m_view, ui_menu, "切换触屏模拟", "", 0, [&app]() {
        if (active_designer(app).supports_touch_sim()) universal::toggle_touch_sim(app);
        else show_ide_toast(app, "请先打开全平台程序");
    });
    add_top_menu_item(app, m_view, ui_menu, "切换自由 / 纵向 / 横向 / 网格布局", "", 0, [&app]() {
        if (active_designer(app).supports_layout_modes()) universal::arrange(app);
    });
    add_top_menu_item(app, m_view, ui_menu, "布局和样式常量", "", 0, [&app]() {
        if (active_designer(app).kind() == DesignerKind::Universal) open_doc_by_key(app, "code:constants");
    });
    algui_menu_add_separator(m_view, -1);
    app.view_menu_grid_id = add_top_menu_item(app, m_view, -1, "显示对齐点阵", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_design_grid_cmd(app);
    });
    if (app.view_menu_grid_id >= 0) {
        algui_menu_set_item_check(m_view, app.view_menu_grid_id, app.show_grid ? 1 : 0);
    }
    app.view_menu_tray_id = add_top_menu_item(app, m_view, -1, "不可视组件独立托盘", "", ALGUI_MENU_ITEM_CHECK, [&app]() {
        toggle_nonvisual_tray_cmd(app);
    });
    if (app.view_menu_tray_id >= 0) {
        algui_menu_set_item_check(m_view, app.view_menu_tray_id, app.general_settings.nonvisual_component_tray ? 1 : 0);
    }
    add_top_menu_item(app, m_view, -1, "切换组件箱视图 (列表/图标/平铺)", "", 0, [&app]() { cycle_toolbox_mode(app); });
    add_top_menu_item(app, m_view, -1, "全部折叠子程序与流程块", "", 0, [&app]() {
        if (auto ce = app.active_code_editor()) algui_code_editor_fold_all(ce, 1);
    });
    add_top_menu_item(app, m_view, -1, "全部展开代码", "", 0, [&app]() {
        if (auto ce = app.active_code_editor()) algui_code_editor_fold_all(ce, 0);
    });
    algui_menu_add_separator(m_view, -1);
    add_top_menu_item(app, m_view, -1, "切换暗色 / 亮色主题 (VS 2026)", "", 0, [&app]() { toggle_ide_theme(app); });
    return m_view;
}

alg_widget build_run_popup_menu(IdeApp& app) {
    auto m_run = make_popup_menu(app);
    app.run_menu = m_run;
    bind_top_menu_dispatch(app, m_run);
    app.run_menu_start_id = add_top_menu_item(app, m_run, -1, "S.运行 / 继续", "F5", 0, [&app]() { (void)run_current_project(app); });
    add_top_menu_item(app, m_run, -1, "O.单步跟踪", "F8", 0, [&app]() { (void)debug_step_over_cmd(app); });
    add_top_menu_item(app, m_run, -1, "I.单步跟踪进入", "Shift+F8", 0, [&app]() { (void)debug_step_into_cmd(app); });
    add_top_menu_item(app, m_run, -1, "U.跟踪返回", "Ctrl+Shift+F8", 0, [&app]() { (void)debug_step_out_cmd(app); });
    add_top_menu_item(app, m_run, -1, "K.执行到光标处", "Ctrl+F8", 0, [&app]() { (void)debug_run_to_cursor_cmd(app); });
    add_top_menu_item(app, m_run, -1, "E.终止", "Ctrl+F5", 0, [&app]() { stop_running_project(app); });
    algui_menu_add_separator(m_run, -1);
    add_top_menu_item(app, m_run, -1, "T.设置或清除断点", "F9", 0, [&app]() { toggle_breakpoint_cmd(app, app.active_code_editor()); });
    add_top_menu_item(app, m_run, -1, "V.查看表达式/变量...", "Shift+F9", 0, [&app]() { open_eval_expr_dialog(app, true); });
    add_top_menu_item(app, m_run, -1, "A.条件断点...", "Ctrl+F9", 0, [&app]() { open_cond_breakpoint_dialog(app, true); });
    add_top_menu_item(app, m_run, -1, "C.清除所有断点", "Ctrl+Shift+F9", 0, [&app]() { clear_all_breakpoints_cmd(app, app.active_code_editor()); });
    algui_menu_add_separator(m_run, -1);
    add_top_menu_item(app, m_run, -1, "G.到现行执行位置", "Ctrl+.", 0, [&app]() {
        (void)execute_ide_accel_command(app, IDE_CMD_GOTO_EXEC_ROW);
    });
    add_top_menu_item(app, m_run, -1, "N.到运行时错误位置", "", 0, [&app]() {
        if (!debug_goto_error_location_cmd(app)) {
            open_runtime_error_loc_dialog(app, true);
        }
    });
    add_top_menu_item(app, m_run, -1, "M.跳到指定的运行时错误位置...", "", 0, [&app]() {
        open_runtime_error_loc_dialog(app, true);
    });
    return m_run;
}

alg_widget build_compile_popup_menu(IdeApp& app) {
    auto m_build = make_popup_menu(app);
    app.build_menu = m_build;
    bind_top_menu_dispatch(app, m_build);
    add_edit_menu_item(app, m_build, -1, "C.编译...", "F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Dynamic); });
    add_edit_menu_item(app, m_build, -1, "S.静态编译...", "Shift+F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static); });
    add_edit_menu_item(app, m_build, -1, "X.静态编译 (x64)...", "Ctrl+Shift+F7", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static, 1); });
    app.build_menu_epk_id = add_edit_menu_item(app, m_build, -1, "P.编译为易包 (.epk)...", "", 0, [&app]() {
        prompt_and_build_project(app, core::BuildMode::Package);
    });
    add_edit_menu_item(app, m_build, -1, "L.交叉编译 (Linux x64 ELF)...", "", 0, [&app]() { prompt_and_build_project(app, core::BuildMode::Static, 2); });
    add_top_menu_item(app, m_build, -1, "A.切换默认编译架构 (Windows / Linux / Android)", "", 0, [&app]() { toggle_default_build_arch(app); });
    app.build_menu_android_id = add_edit_menu_item(app, m_build, -1, "Android 打包设置...", "", 0, [&app]() {
        open_android_settings(app);
    });
    return m_build;
}

alg_widget build_window_popup_menu(IdeApp& app) {
    auto m_win = make_popup_menu(app);
    bind_top_menu_dispatch(app, m_win);
    add_top_menu_item(app, m_win, -1, "切换设计窗 / 代码页", "Ctrl+U", 0, [&app]() { switch_form_and_code_cmd(app); });
    add_top_menu_item(app, m_win, -1, "切换到设计窗", "", 0, [&app]() { open_doc_by_key(app, "form:0"); });
    add_top_menu_item(app, m_win, -1, "切换到代码页", "", 0, [&app]() { open_doc_by_key(app, "code:main"); });
    algui_menu_add_separator(m_win, -1);
    add_top_menu_item(app, m_win, -1, "下一文档标签页", "Ctrl+Tab", 0, [&app]() { (void)cycle_doc_tab_cmd(app, 1); });
    add_top_menu_item(app, m_win, -1, "上一文档标签页", "Ctrl+Shift+Tab", 0, [&app]() { (void)cycle_doc_tab_cmd(app, -1); });
    algui_menu_add_separator(m_win, -1);
    add_top_menu_item(app, m_win, -1, "关闭当前标签页", "Ctrl+W", 0, [&app]() { (void)close_current_doc_tab_cmd(app); });
    add_top_menu_item(app, m_win, -1, "关闭其他标签页", "", 0, [&app]() { (void)close_other_doc_tabs_cmd(app); });
    add_top_menu_item(app, m_win, -1, "关闭全部标签页", "", 0, [&app]() { (void)close_all_closable_doc_tabs_cmd(app); });
    algui_menu_add_separator(m_win, -1);
    add_top_menu_item(app, m_win, -1, "恢复默认界面布局", "", 0, [&app]() { reset_dock_layout_cmd(app); });
    return m_win;
}

alg_widget build_help_popup_menu(IdeApp& app) {
    auto m_help = make_popup_menu(app);
    bind_top_menu_dispatch(app, m_help);
    add_top_menu_item(app, m_help, -1, "查看命令/符号文档", "F1", 0, [&app]() { (void)show_context_help_cmd(app); });
    algui_menu_add_separator(m_help, -1);
    add_top_menu_item(app, m_help, -1, "检查更新...", "", 0, [&app]() { open_update_dialog(app, true); });
    add_top_menu_item(app, m_help, -1, "更新日志...", "", 0, [&app]() { open_changelog_dialog(app, true); });
    add_top_menu_item(app, m_help, -1, "A.关于" OE_IDE "...", "", 0, [&app]() { open_about_dialog(app, true); });
    return m_help;
}

} // namespace

void setup_title_menu(IdeApp& app) {
    auto slot = alg_window_title_custom_slot(app.window, 560.0f);
    if (!slot) return;
    const alg_rect b = alg_widget_get_bounds(slot);
    app.menu_bar = alg_widget_create_ex(slot, ALGUI_CLASS_MENU_BAR, &b);
    alg_widget_set_font_size(app.menu_bar, 12.0f);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_PAD, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_GAP, 0.0f, ALG_STYLE_ANY_STATE);
    // 仅顶栏已展开时，移入其他标题立即切换；未激活时仍只高亮。
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER_MS, 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.menu_bar, ALGUI_STYLE_MENU_BAR_INSET_Y, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_LINE, {0, 0, 0, 0});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_TEXT, {236, 236, 236, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_FG, {255, 255, 255, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER, {54, 54, 54, 255});
    alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_BG, {64, 64, 64, 255});

    app.top_menu_actions.clear();
    app.edit_menu_items.clear();

    // F.程序
    auto m_prog = make_popup_menu(app);
    app.recent_menu = m_prog;
    algui_menu_on_pick(m_prog, [](alg_widget, int32_t id, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        auto it = a.prog_menu_actions.find(id);
        if (it != a.prog_menu_actions.end() && it->second) {
            auto fn = it->second;
            fn();
        }
    }, &app);
    rebuild_recent_files_menu(app);

    // E.编辑 / V.查看
    auto m_edit = build_edit_popup_menu(app);
    auto m_view = build_view_popup_menu(app);

    // I.插入
    auto m_insert = make_popup_menu(app);
    bind_top_menu_dispatch(app, m_insert);
    app.insert_menu = m_insert;
    rebuild_insert_menu(app);

    // R.运行 / C.编译
    auto m_run = build_run_popup_menu(app);
    auto m_build = build_compile_popup_menu(app);

    // T.工具
    // TODO: 原版「COM 类型库/OCX -> 支持库」封装工具还没做
    auto m_tools = make_popup_menu(app);
    bind_top_menu_dispatch(app, m_tools);
    app.tools_menu = m_tools;
    rebuild_tools_menu(app);

    // W.窗口 / H.帮助
    auto m_win = build_window_popup_menu(app);
    auto m_help = build_help_popup_menu(app);

    const struct { const char* title; alg_widget menu; } items[] = {
        {"F.程序", m_prog}, {"E.编辑", m_edit}, {"V.查看", m_view}, {"I.插入", m_insert},
        {"R.运行", m_run}, {"C.编译", m_build}, {"T.工具", m_tools},
        {"W.窗口", m_win}, {"H.帮助", m_help},
    };
    for (const auto& it : items) algui_menu_bar_add(app.menu_bar, it.title, it.menu);
    alg_widget_on_focus(app.menu_bar, [](alg_widget, int32_t focused, void* u) {
        if (focused != 0 && u) sync_view_menu_checks(*static_cast<IdeApp*>(u));
    }, &app);
    alg_rect last{};
    if (algui_menu_bar_item_rect(app.menu_bar, static_cast<int32_t>(std::size(items)) - 1, &last)) {
        const float menu_w = std::ceil(last.x - b.x + last.w);
        constexpr float kModGap = 4.0f;
        constexpr float kModW = 54.0f;
        alg_window_title_custom_slot(app.window, menu_w + kModGap + kModW);
        const alg_rect fb = alg_widget_get_bounds(slot);
        const alg_rect mb_rc{fb.x, fb.y, menu_w, fb.h};
        alg_widget_set_bounds(app.menu_bar, &mb_rc);
        const alg_rect mod_rc{fb.x + menu_w + kModGap, fb.y + 4.0f, kModW, std::max(18.0f, fb.h - 8.0f)};
        app.module_quick_btn = alg_button_create(slot, &mod_rc, "模块 ▾");
        if (app.module_quick_btn) {
            alg_widget_set_focusable(app.module_quick_btn, 0);
            style_title_module_quick_button(app);
            algui_tooltip_attach(app.module_quick_btn, "快捷模块面板 (Alt+M)：双击快速引用/添加常用模块，右键管理与打开目录");
            alg_widget_on_click(app.module_quick_btn, [](alg_widget, void* u) {
                toggle_module_quick_dropdown(*static_cast<IdeApp*>(u));
            }, &app);
        }
    }

    chrome_detail::setup_title_theme_controls(app);
}

} // namespace easycore_ide
