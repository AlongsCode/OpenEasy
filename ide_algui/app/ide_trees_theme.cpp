#include "ide_app.hpp"
#include "ide_ai_panel.hpp"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace easycore_ide {

void sync_context_for_active_tab(IdeApp& app, int32_t tab_idx) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    app.last_caret_row = -1;
    app.last_caret_col = -1;
    bind_active_locate_bar(app, tab_idx);
    // 悬浮到独立窗口的面板保持用户放置，不随页面切换自动隐藏
    const bool toolbox_floating =
        app.slot_toolbox && app.window && alg_widget_window(app.slot_toolbox) != app.window;
    const bool align_tb_floating =
        app.slot_align_tb && app.window && alg_widget_window(app.slot_align_tb) != app.window;
    if (app.empty_workspace) {
        if (app.dock && app.slot_toolbox && !toolbox_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
        }
        if (app.dock && app.slot_align_tb && !align_tb_floating) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
        }
        if (app.dock && app.slot_prog) {
            algui::DockPane(app.dock).select(app.slot_prog);
        }
        sync_toolbar_state(app);
        refresh_locate_toolbar(app);
        sync_status_and_title(app);
        return;
    }
    const bool valid_tab = tab_idx >= 0 && static_cast<size_t>(tab_idx) < app.doc_list.size();
    const bool is_designer = !is_project_windowless(app) &&
                             (valid_tab ? (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Form)
                                        : (tab_idx == 0));
    if (valid_tab && !is_designer) {
        // 补全和成员查找直接读取工程中的组件表，切到代码页时也要包含刚拖入的控件。
        if (std::any_of(app.doc_list.begin(), app.doc_list.end(), [&](const auto& tab) {
                return tab.kind == DocTabInfo::Kind::Form && tab.form_index == app.active_form_index &&
                       tab.unsaved;
            })) {
            (void)sync_active_form_to_doc(app);
        }
        if (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Code) {
            app.last_code_tab_index = tab_idx;
        }
    }
    // 窗口组件箱：设计页显示、代码页隐藏；对齐工具条与设计器页面绑定显示/隐藏（悬浮窗不自动隐藏）
    if (app.dock && app.slot_toolbox && !toolbox_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, is_designer && app.toolbox_visible_pref);
    }
    if (app.dock && app.slot_align_tb && !align_tb_floating) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, is_designer && !using_mobile_native(app));
    }
    // 左侧停靠页自动切换：切到设计器页时显示「属性」，切到代码页时仅在当前停在「属性」页才切回「程序」（不打断正在查看「支持库」）
    if (app.dock) {
        if (is_designer) {
            if (app.slot_prop) algui::DockPane(app.dock).select(app.slot_prop);
        } else if (app.slot_prog && app.slot_prop &&
                   algui_dock_selected(app.dock, app.slot_prop) == app.slot_prop) {
            algui::DockPane(app.dock).select(app.slot_prog);
        }
    }
    sync_toolbar_state(app);
    if (is_designer) {
        if (using_universal(app)) {
            universal::activate(app, tab_idx);
        } else if (using_mobile_native(app)) {
            mobile_designer::activate(app, tab_idx);
        } else if (valid_tab) {
            const auto& tab = app.doc_list[static_cast<size_t>(tab_idx)];
            const bool switching_form = (tab.form_index >= 0 && tab.form_index != app.active_form_index);
            if (app.fne_host.core_loaded() && !app.safe_view_only) {
                if (switching_form &&
                    std::any_of(app.doc_list.begin(), app.doc_list.end(), [&](const auto& prev_tab) {
                        return prev_tab.kind == DocTabInfo::Kind::Form &&
                               prev_tab.form_index == app.active_form_index &&
                               prev_tab.unsaved;
                    })) {
                    (void)sync_active_form_to_doc(app);
                }
                if (app.fne_host.is_bridged()) {
                    if (tab.form_id != 0) {
                        if (!app.fne_host.has_form(tab.form_id) && tab.form_index >= 0 &&
                            static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                            std::string ferr;
                            app.fne_host.set_grid_options(app.show_grid, 8, 8);
                            (void)app.fne_host.load_form_from_project(
                                alg_native_handle{},
                                app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)], ferr);
                        }
                        if (app.fne_host.has_form(tab.form_id)) {
                            const bool same_form = (app.fne_host.active_form_id() == tab.form_id);
                            app.fne_host.set_active_form(tab.form_id);
                            if (tab.form_index >= 0) app.active_form_index = tab.form_index;
                            if (!app.fne_host.live_units().empty()) {
                                app.form_w = std::max<int32_t>(120, app.fne_host.live_units().front().width);
                                app.form_h = std::max<int32_t>(100, app.fne_host.live_units().front().height);
                                app.form_title = app.fne_host.live_units().front().name;
                            }
                            if (!same_form) {
                                app.selected_live_unit = 0u;
                                app.selected_live_units.clear();
                            }
                            const size_t keep_sel = (same_form && app.selected_live_unit < app.fne_host.live_units().size())
                                                        ? app.selected_live_unit
                                                        : 0u;
                            refresh_prop_target_combo(app, keep_sel);
                        }
                    }
                } else if (switching_form && tab.form_index >= 0 &&
                           static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                    std::string ferr;
                    const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
                    app.active_form_index = tab.form_index;
                    if (app.fne_host.load_form_from_project(
                            nh, app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)], ferr)) {
                        if (!app.fne_host.live_units().empty()) {
                            app.form_w = std::max<int32_t>(120, app.fne_host.live_units().front().width);
                            app.form_h = std::max<int32_t>(100, app.fne_host.live_units().front().height);
                            app.form_title = app.fne_host.live_units().front().name;
                        }
                        app.selected_live_unit = 0u;
                        app.selected_live_units.clear();
                        refresh_prop_target_combo(app, 0u);
                    }
                }
            } else if (tab.form_index >= 0) {
                // Linux（无 32 位 Win32 FNE 宿主）或安全只读模式下，同步更新活动窗体索引与基础几何
                app.active_form_index = tab.form_index;
                if (app.project_doc.loaded &&
                    static_cast<size_t>(tab.form_index) < app.project_doc.raw.resource.forms.size()) {
                    const auto& f = app.project_doc.raw.resource.forms[static_cast<size_t>(tab.form_index)];
                    app.form_title = f.name.empty() ? ("窗口" + std::to_string(tab.form_index)) : f.name;
                    if (!f.units.empty()) {
                        app.form_w = std::clamp(f.units.front().width > 0 ? f.units.front().width : 380, 140, 4096);
                        app.form_h = std::clamp(f.units.front().height > 0 ? f.units.front().height : 250, 100, 4096);
                    }
                }
            }
        }
        alg_widget page = valid_tab ? app.doc_list[static_cast<size_t>(tab_idx)].page : app.form_page;
        if (page) algui_layout_apply(page);
        sync_native_form(app);
        if (using_universal(app) && app.universal.overlay && !app.universal.preview)
            alg_widget_set_focus(app.universal.overlay);
        else if (alg_widget c = active_designer_canvas(app)) alg_widget_set_focus(c);
    }
    if (!is_designer) {
        if (alg_widget ce = app.active_code_editor()) alg_widget_set_focus(ce);
    }
    refresh_locate_toolbar(app);
    sync_toolbar_state(app);
    if (app.err_scope_mode == 1) rebuild_error_list(app);
    sync_status_and_title(app);
}


void select_doc_tab(IdeApp& app, int32_t tab_idx) {
    if (!app.doc_tabs || app.empty_workspace) return;
    const int32_t n = algui_tab_count(app.doc_tabs);
    if (n <= 0) return;
    if (tab_idx < 0 || tab_idx >= n || is_doc_tab_hidden(app, tab_idx)) {
        int32_t fallback = -1;
        for (int32_t i = 0; i < n; ++i) {
            if (!is_doc_tab_hidden(app, i)) {
                fallback = i;
                break;
            }
        }
        if (fallback < 0) return;
        tab_idx = fallback;
    }
    // 编程切页不触发 on_change，由调用方统一同步上下文
    algui_tab_set_selected(app.doc_tabs, tab_idx);
    sync_context_for_active_tab(app, tab_idx);
}


void reveal_and_select_doc_tab(IdeApp& app, int32_t tab_idx) {
    if (!app.doc_tabs || app.empty_workspace) return;
    if (tab_idx < 0 || static_cast<size_t>(tab_idx) >= app.doc_list.size() ||
        tab_idx >= algui_tab_count(app.doc_tabs)) {
        return;
    }
    if (app.doc_list[static_cast<size_t>(tab_idx)].kind == DocTabInfo::Kind::Form &&
        is_project_windowless(app)) {
        return;
    }
    set_doc_tab_hidden(app, tab_idx, false);
    sync_docs_empty_view(app);
    select_doc_tab(app, tab_idx);
    persist_ide_workspace_state(app);
}


// ---- 暗色 / 亮色主题一键全局同步（主窗 + 标题栏 + 菜单 + 停靠 + 面板 + 对话框） --
void apply_ide_theme(IdeApp& app) {
    const bool lt = app.light_theme;
    active_light_theme() = lt;

    // 1) 主窗与顶层容器背景
    const alg_color win_bg = lt ? alg_color{234, 234, 240, 255} : alg_color{30, 30, 30, 255};
    alg_window_set_background_color(app.window, win_bg);
    if (app.root_col) alg_widget_set_style_color_all(app.root_col, ALG_STYLE_BACKGROUND, win_bg);

    // 2) 主窗自定义标题栏（与 VS 2026 Dark / Light 保持一致）
    if (auto bar = alg_window_title_part(app.window, ALG_TITLE_BAR)) {
        alg_widget_set_style_color_all(bar, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{236, 236, 242, 255} : alg_color{30, 30, 30, 255});
        alg_widget_set_style_color_all(bar, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{54, 54, 54, 255});
    }
    const alg_color title_ink = lt ? alg_color{30, 30, 36, 255} : alg_color{238, 238, 238, 255};
    if (auto lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL)) {
        alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, title_ink);
        alg_widget_set_style_color_all(lbl, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{43, 43, 43, 255});
        alg_widget_set_style_color_all(lbl, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{204, 204, 214, 255} : alg_color{62, 62, 62, 255});
    }
    for (int part = ALG_TITLE_MINIMIZE; part <= ALG_TITLE_CLOSE; ++part) {
        if (auto btn = alg_window_title_part(app.window, part)) {
            const alg_color hv = (part == ALG_TITLE_CLOSE)
                                     ? alg_color{196, 43, 28, 255}
                                     : (lt ? alg_color{218, 218, 228, 255} : alg_color{54, 54, 54, 255});
            alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, title_ink);
            if (part == ALG_TITLE_CLOSE) {
                alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_HOVER);
                alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, {255, 255, 255, 255}, ALG_STATE_PRESSED);
            }
            alg_widget_set_style_color_all(btn, ALG_STYLE_BACKGROUND, hv);
        }
    }

    // 3) 标题栏菜单条与弹出菜单
    if (app.theme_switch) {
        const int32_t want_night = lt ? 0 : 1;
        if (algui_switch_is_on(app.theme_switch) != want_night) {
            algui_switch_set_on(app.theme_switch, want_night);
        }
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BACKGROUND,
                                   {184, 188, 198, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BACKGROUND,
                                   {22, 23, 28, 255}, ALG_STATE_CHECKED);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{154, 158, 170, 255} : alg_color{66, 68, 78, 255},
                                   ALG_STATE_NORMAL);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{154, 158, 170, 255} : alg_color{66, 68, 78, 255},
                                   ALG_STATE_CHECKED);
        alg_widget_set_style_color(app.theme_switch, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255},
                                   ALG_STATE_HOVER);
    }
    sync_title_theme_switcher(app);
    if (app.menu_bar) {
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_TEXT,
                                       lt ? alg_color{32, 32, 38, 255} : alg_color{236, 236, 236, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_FG,
                                       lt ? alg_color{20, 20, 24, 255} : alg_color{255, 255, 255, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_HOVER,
                                       lt ? alg_color{222, 222, 232, 255} : alg_color{54, 54, 54, 255});
        alg_widget_set_style_color_all(app.menu_bar, ALGUI_STYLE_MENU_BAR_OPEN_BG,
                                       lt ? alg_color{214, 214, 226, 255} : alg_color{64, 64, 64, 255});
    }
    style_title_module_quick_button(app);
    for (alg_widget m : app.popup_menus) {
        if (!m) continue;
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

    // Dock 停靠系统与工具条配色
    if (app.dock) {
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_BG, win_bg);
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_SELECTED,
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{38, 38, 38, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_HOVER,
                                       lt ? alg_color{224, 224, 234, 255} : alg_color{50, 50, 54, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_TEXT,
                                       lt ? alg_color{86, 86, 98, 255} : alg_color{164, 164, 164, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACTIVE_TEXT,
                                       lt ? alg_color{24, 24, 30, 255} : alg_color{242, 242, 242, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_TAB_ACCENT,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_BORDER,
                                       lt ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
        for (auto& d : app.doc_list) {
            if (d.nav_bottom_line) {
                alg_widget_set_style_color_all(d.nav_bottom_line, ALG_STYLE_BACKGROUND,
                    lt ? alg_color{184, 184, 198, 255} : alg_color{76, 76, 88, 255});
            }
        }
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_ACTIVE_BORDER,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, "dock-card-bg",
                                       lt ? alg_color{245, 245, 248, 255} : alg_color{34, 34, 36, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_CLOSE_HOVER, {196, 43, 28, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_COLOR,
                                       lt ? alg_color{99, 82, 220, 255} : alg_color{145, 132, 238, 255});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_GUIDE_BG,
                                       lt ? alg_color{250, 250, 254, 244} : alg_color{38, 38, 38, 244});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_DOCK_PREVIEW_COLOR,
                                       lt ? alg_color{99, 82, 220, 48} : alg_color{145, 132, 238, 62});
        alg_widget_set_style_color_all(app.dock, ALGUI_STYLE_SPLITTER_HANDLE_COLOR, win_bg);
    }
    for (alg_widget slot : {app.slot_hint, app.slot_output}) {
        if (!slot) continue;
        alg_widget_set_style_color_all(slot, "dock-card-bg",
                                       lt ? alg_color{255, 255, 255, 255} : alg_color{31, 31, 33, 255});
    }
    for (alg_widget slot : {app.slot_std_tb, app.slot_build_tb, app.slot_align_tb}) {
        if (!slot) continue;
        alg_widget_set_style_color_all(slot, ALGUI_STYLE_BAR_BG,
                                       lt ? alg_color{247, 247, 250, 255} : alg_color{37, 37, 39, 255});
        alg_widget_set_style_color_all(slot, "dock-strip-background", win_bg);
        alg_widget_set_style_color_all(slot, "dock-strip-border",
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{52, 52, 56, 255});
        alg_widget_set_style_color(slot, "dock-grip-color",
                                   lt ? alg_color{154, 154, 166, 255} : alg_color{96, 96, 104, 255}, ALG_STATE_NORMAL);
        alg_widget_set_style_color(slot, "dock-grip-color",
                                   lt ? alg_color{86, 73, 176, 255} : alg_color{145, 132, 238, 255}, ALG_STATE_HOVER);
    }
    for (alg_widget bar : {app.std_toolbar, app.align_toolbar}) {
        if (!bar) continue;
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_LINE,
                                       lt ? alg_color{208, 208, 218, 255} : alg_color{62, 62, 68, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_HOVER,
                                       lt ? alg_color{228, 228, 238, 255} : alg_color{53, 53, 59, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_CHECKED,
                                       lt ? alg_color{232, 229, 247, 255} : alg_color{59, 51, 96, 255});
        alg_widget_set_style_color_all(bar, "bar-checked-border",
                                       lt ? alg_color{154, 144, 218, 255} : alg_color{114, 102, 196, 255});
        alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_TEXT,
                                       lt ? alg_color{32, 32, 38, 255} : alg_color{228, 228, 230, 255});
    }
    if (app.std_toolbar) {
        const float y_std = lt ? 32.0f : 0.0f;
        for (const auto& [idx, col] : app.std_tb_icon_slots) {
            const alg_rect reg{16.0f * col, y_std, 16.0f, 16.0f};
            algui_toolbar_set_item_icon_region(app.std_toolbar, idx, &reg);
        }
    }
    if (app.align_toolbar) {
        const float y_aln = lt ? 48.0f : 16.0f;
        for (const auto& [idx, col] : app.align_tb_icon_slots) {
            const alg_rect reg{16.0f * col, y_aln, 16.0f, 16.0f};
            algui_toolbar_set_item_icon_region(app.align_toolbar, idx, &reg);
        }
    }
    if (app.build_run_btn) {
        alg_image ico = lt ? app.build_run_icon_light : app.build_run_icon_dark;
        if (ico) algui_icon_button_set_icon(app.build_run_btn, ico);
    }
    if (app.build_compile_btn) {
        alg_image ico = lt ? app.build_comp_icon_light : app.build_comp_icon_dark;
        if (ico) algui_icon_button_set_icon(app.build_compile_btn, ico);
    }

    // 中央文档页签配色
    if (app.doc_tabs) {
        if (lt) {
            algui::Tab(app.doc_tabs)
                .palette({234, 234, 240, 255}, {255, 255, 255, 255}, {255, 255, 255, 255},
                         {244, 244, 248, 255}, {84, 84, 96, 255}, {24, 24, 30, 255},
                         {210, 210, 218, 255})
                .accent({99, 82, 220, 255}, {188, 188, 198, 255});
            alg_widget_set_style_color_all(app.doc_tabs, "tab-frame-color", {0, 0, 0, 0});
        } else {
            algui::Tab(app.doc_tabs)
                .palette({30, 30, 30, 255}, {40, 40, 41, 255}, {40, 40, 41, 255},
                         {53, 53, 53, 255}, {168, 168, 168, 255}, {245, 245, 245, 255},
                         {58, 58, 58, 255})
                .accent({145, 132, 238, 255}, {72, 72, 76, 255});
            alg_widget_set_style_color_all(app.doc_tabs, "tab-frame-color", {0, 0, 0, 0});
        }
    }

    // 6) 所有已打开代码编辑器标签同步语法配色（含用户自定义覆盖）+ 补全与参数签名浮层
    for (const auto& doc : app.doc_list) {
        if (doc.editor) apply_code_editor_appearance(app, doc.editor);
    }
    if (app.code_editor) apply_code_editor_appearance(app, app.code_editor);
    app.intellisense.apply_theme(lt);
    app.sig_help.apply_theme(lt);
    app.hover_tip.apply_theme(lt);

    // 7) 属性框内置 Light / Dark 主题
    if (app.prop_grid) {
        if (lt) algui::PropertyGrid(app.prop_grid).vs2026_light_theme();
        else    algui::PropertyGrid(app.prop_grid).vs2026_dark_theme();
    }

    // 8) 底部状态栏
    if (app.statusbar) {
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_BG,
                                       lt ? alg_color{240, 240, 246, 255} : alg_color{36, 36, 36, 255});
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_LINE,
                                       lt ? alg_color{210, 210, 218, 255} : alg_color{56, 56, 56, 255});
        alg_widget_set_style_color_all(app.statusbar, ALGUI_STYLE_BAR_TEXT,
                                       lt ? alg_color{42, 42, 50, 255} : alg_color{220, 220, 220, 255});
        alg_widget_set_style_color(app.statusbar, ALGUI_STYLE_BAR_HOVER,
                                   lt ? alg_color{224, 224, 236, 255} : alg_color{56, 56, 56, 255}, ALG_STATE_HOVER);
        alg_widget_set_style_color(app.statusbar, ALGUI_STYLE_BAR_HOVER,
                                   lt ? alg_color{212, 212, 228, 255} : alg_color{70, 70, 70, 255}, ALG_STATE_PRESSED);
    }

    // 面板与导航条热换肤及双套图标同步
    const char* css = current_theme_css();
    for (auto& doc : app.decl_docs) {
        doc.reapply_css(css);
    }
    const alg_widget tb_search = find_designer_subsystem(app) ? find_designer_subsystem(app)->tb_search : 0;
    for (alg_widget sb : {app.prog_search, app.lib_search, tb_search, app.err_search}) {
        if (sb) alg_widget_set_style_number(sb, "search-mode", 1.0f, ALG_STYLE_ANY_STATE);
    }
    if (app.err_search && app.err_search_w.value > 1.0f) {
        alg_widget_set_style_number(app.err_search, ALGUI_STYLE_WIDTH,
                                    std::round(app.err_search_w.value), ALG_STYLE_ANY_STATE);
    }
    for (auto& d : app.doc_list) {
        if (d.nav_doc) d.nav_doc->reapply_css(css);
    }
    if (app.prog_tree) {
        alg_widget_set_style_number(app.prog_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
        algui_tree_begin_update(app.prog_tree);
        algui::Tree t(app.prog_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.prog_model.nodes.size()); ++i) {
            const auto icon = app.prog_model.nodes[static_cast<size_t>(i)].icon;
            t.node_icon(i, app.icon(icon));
            if (icon == CompIcon::Folder) {
                algui_tree_set_node_icon_state(app.prog_tree, i, ALGUI_TREE_ICON_EXPANDED, app.icon(CompIcon::FolderOpen));
            }
        }
        algui_tree_end_update(app.prog_tree);
    }
    if (app.lib_tree) {
        alg_widget_set_style_number(app.lib_tree, "tree-root-buttons", 0.0f, ALG_STYLE_ANY_STATE);
        algui_tree_begin_update(app.lib_tree);
        algui::Tree t(app.lib_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.lib_model.nodes.size()); ++i)
            t.node_icon(i, app.icon(app.lib_model.nodes[static_cast<size_t>(i)].icon));
        algui_tree_end_update(app.lib_tree);
    }
    if (app.tb_list) rebuild_toolbox(app);
    if (app.doc_tabs) {
        const int32_t tc = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < tc; ++i) {
            const auto& d = app.doc_list[static_cast<size_t>(i)];
            const CompIcon ck = (d.kind == DocTabInfo::Kind::Form) ? CompIcon::FormFile
                              : (d.kind == DocTabInfo::Kind::Code) ? CompIcon::CodeFile
                                                                   : CompIcon::ConstTable;
            algui_tab_set_page_icon(app.doc_tabs, i, app.icon(ck));
        }
    }
    if (app.statusbar) algui::StatusBar(app.statusbar).panel_icon(0, app.icon(CompIcon::ReadyDot));
    if (app.err_list && !app.build_diagnostics.empty()) rebuild_error_list(app);
    invalidate_debug_telemetry_view(app);
    if (app.designer_canvas) alg_widget_invalidate(app.designer_canvas);
    refresh_win32_dsl_panel_theme(app);
    universal::refresh_theme(app);
    mobile_designer::refresh_theme(app);
    refresh_ai_panel_theme(app);
    refresh_git_panel_theme(app);
    refresh_all_diff_tabs_theme(app);
    if (auto r = alg_window_root(app.window)) alg_widget_invalidate(r);
}


void rebuild_ide_icon_tables(IdeApp& app) {
    if (!app.engine) return;
    const bool use_phosphor = (app.general_settings.tree_icon_style == "phosphor");
    const size_t count = static_cast<size_t>(CompIcon::Count);
    std::vector<alg_image> new_dark(count, 0);
    std::vector<alg_image> new_light(count, 0);
    for (size_t i = 0; i < count; ++i) {
        new_dark[i]  = make_component_icon(app.engine, static_cast<CompIcon>(i), false, use_phosphor);
        new_light[i] = make_component_icon(app.engine, static_cast<CompIcon>(i), true,  use_phosphor);
    }

    std::vector<alg_image> old_dark = std::move(app.icons);
    std::vector<alg_image> old_light = std::move(app.icons_light);
    app.icons = std::move(new_dark);
    app.icons_light = std::move(new_light);

    // 先把所有持图控件切到新句柄，再释放旧图，避免悬垂句柄或内存泄漏
    if (app.prog_tree) {
        algui_tree_begin_update(app.prog_tree);
        algui::Tree t(app.prog_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.prog_model.nodes.size()); ++i) {
            const auto icon = app.prog_model.nodes[static_cast<size_t>(i)].icon;
            t.node_icon(i, app.icon(icon));
            if (icon == CompIcon::Folder) {
                algui_tree_set_node_icon_state(app.prog_tree, i, ALGUI_TREE_ICON_EXPANDED, app.icon(CompIcon::FolderOpen));
            }
        }
        algui_tree_end_update(app.prog_tree);
    }
    if (app.lib_tree) {
        algui_tree_begin_update(app.lib_tree);
        algui::Tree t(app.lib_tree);
        for (int32_t i = 0; i < static_cast<int32_t>(app.lib_model.nodes.size()); ++i) {
            t.node_icon(i, app.icon(app.lib_model.nodes[static_cast<size_t>(i)].icon));
        }
        algui_tree_end_update(app.lib_tree);
    }
    if (app.tb_list) rebuild_toolbox(app);
    if (app.doc_tabs) {
        const int32_t tc = std::min(algui_tab_count(app.doc_tabs), static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < tc; ++i) {
            const auto& d = app.doc_list[static_cast<size_t>(i)];
            const CompIcon ck = (d.kind == DocTabInfo::Kind::Form) ? CompIcon::FormFile
                              : (d.kind == DocTabInfo::Kind::Code) ? CompIcon::CodeFile
                                                                   : CompIcon::ConstTable;
            algui_tab_set_page_icon(app.doc_tabs, i, app.icon(ck));
        }
    }
    if (app.statusbar) algui::StatusBar(app.statusbar).panel_icon(0, app.icon(CompIcon::ReadyDot));
    if (app.err_list && !app.build_diagnostics.empty()) rebuild_error_list(app);

    for (alg_image img : old_dark)  if (img) alg_image_destroy(img);
    for (alg_image img : old_light) if (img) alg_image_destroy(img);

    if (app.window) {
        if (auto r = alg_window_root(app.window)) alg_widget_invalidate(r);
    }
}

void toggle_ide_theme(IdeApp& app) {
    activate_ide_theme_choice(app, app.light_theme ? "__dark__" : "__light__", !app.suppress_mru_persist);
}

} // namespace easycore_ide
