#include "ide_selftest_common.hpp"
#include "dialogs_assets.h"
#include "ec_core/ec_formatter.h"
#include "ide_resource_preview.hpp"
#include "ide_core/ide_build_service.hpp"
#include "debug/debug_subsystem.hpp"
#include "ide_core/ide_text_utils.hpp"
#include <cstdio>

namespace easycore_ide {
void reload_open_constants_tab(IdeApp& app);
}

namespace easycore_ide::selftest_detail {

void run_selftest_workspace_panels(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;

    // 导航历史(Ctrl+B/J/Shift+J/Ctrl+./Alt+↑↓)、内联属性列往返、多页签管理、停靠与网格菜单联动
    {
        select_doc_tab(app, 1);
        app.nav_history.clear();
        const int32_t call_r = find_editor_stmt_row(app.code_editor, "计算校验值 (");
        int32_t sub_r = -1;
        for (int32_t r = 0; r < algui_code_editor_row_count(app.code_editor); ++r) {
            const char* t0 = algui_code_editor_cell_text(app.code_editor, r, 0);
            if (algui_code_editor_row_decl_kind(app.code_editor, r) == ALGUI_CODE_DECL_SUB &&
                t0 && std::string_view(t0) == "计算校验值") { sub_r = r; break; }
        }
        int32_t jr = -1, jc = -1;
        if (call_r >= 0 && sub_r >= 0) {
            const char* ct = algui_code_editor_cell_text(app.code_editor, call_r, 0);
            algui_code_editor_focus_cell(app.code_editor, call_r, 0, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, ct, static_cast<int32_t>(std::string_view(ct).find("计算校验值") + 3));
            alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'B', 0, 1, 0);
            algui_code_editor_active_cell(app.code_editor, &jr, &jc);
            const bool to_def = jr == sub_r && app.nav_history.can_go_back();
            alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'J', 0, 1, 0);
            algui_code_editor_active_cell(app.code_editor, &jr, &jc);
            const bool back_ok = jr == call_r && app.nav_history.can_go_forward();
            alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'J', 1, 1, 0);
            algui_code_editor_active_cell(app.code_editor, &jr, &jc);
            algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
            alg_window_inject_key_code(app.window, ALG_KEY_NONE, '.', 0, 1, 0);
            int32_t er = -1, ec = -1;
            algui_code_editor_active_cell(app.code_editor, &er, &ec);
            req(to_def && back_ok && jr == sub_r && er == 10,
                "Ctrl+B 跳定义、Ctrl+J/Shift+J 导航历史与 Ctrl+. 跳执行行");

            // 统一块表内联属性列与多属性续行往返
            const std::string saved = export_code_editor_source_utf8(app.code_editor);
            const std::string dt_src =
                ".版本 2\n\n.数据类型 用户, 公开, 用户实体\n    .属性 易包, 核心.模型\n"
                "    .成员 用户编号, 整数型, , , 用户ID\n        .属性 JSON名, user_id\n        .属性 必填, 真\n"
                "    .成员 用户名, 文本型, , , 登录名\n        .属性 JSON名, name\n";
            algui_code_editor_load_source(app.code_editor, dt_src.c_str(), nullptr);
            req(algui_code_editor_row_count(app.code_editor) == 4 &&
                std::string_view(algui_code_editor_cell_text(app.code_editor, 2, 4)) == "必填" &&
                export_code_editor_source_utf8(app.code_editor) == dt_src,
                "统一块表内联属性列与多属性续行无损往返");
            algui_code_editor_load_source(app.code_editor, saved.c_str(), nullptr);
        }

        // 标签页脏标记、右键菜单、关闭右侧/其他、全部关闭与恢复 + 停靠重置/网格勾选/Alt+F
        clear_all_doc_tabs_unsaved(app);
        mark_code_editor_unsaved(app, app.code_editor);
        const bool dirty_ok = (algui_tab_page_flags(app.doc_tabs, 1) & ALGUI_TAB_ITEM_MODIFIED) != 0u;
        clear_all_doc_tabs_unsaved(app);
        open_doc_by_key(app, "code:globals");
        open_doc_by_key(app, "code:constants");
        open_doc_by_key(app, "code:datatypes");
        const bool ctx_ok = show_doc_tab_context_menu(app, 2, 120.0f, 120.0f) == 1 && algui_popup_top() != 0;
        if (app.ctx_menu) algui_menu_close(app.ctx_menu);
        const bool loc_ok = locate_doc_tab_in_prog_tree(app, 2);
        const bool close_r = close_doc_tabs_to_right_cmd(app, 2) == 2 && algui_tab_count(app.doc_tabs) == 3;
        (void)close_all_closable_doc_tabs_cmd(app);
        const bool empty_ok = count_visible_doc_tabs(app) == 0 && alg_widget_is_visible(app.no_doc_panel) != 0;
        open_doc_by_key(app, "form:0");
        open_doc_by_key(app, "code:main");
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        reset_dock_layout_cmd(app);
        const bool g0 = app.show_grid;
        toggle_design_grid_cmd(app);
        const bool g_sync = app.show_grid == !g0;
        toggle_design_grid_cmd(app);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'F', 0, 0, 1);
        const bool alt_f = algui_menu_bar_open(app.menu_bar) == 0;
        algui_menu_bar_set_open(app.menu_bar, -1);
        // 通过进程内事件验证实际顶栏命中及弹层切换，不依赖屏幕位置。
        const auto bar_move = [&](int i) {
            alg_rect r{};
            if (!algui_menu_bar_item_rect(app.menu_bar, i, &r)) return -99;
            alg_window_inject_mouse(app.window, 0, r.x + r.w * .5f, r.y + r.h * .5f);
            alg_window_inject_tick(app.window, 16.f);
            return static_cast<int>(algui_menu_bar_open(app.menu_bar));
        };
        req(bar_move(0) == -1, "顶栏未激活时悬停不展开");
        algui_menu_bar_set_open(app.menu_bar, 0);
        req(bar_move(1) == 1, "顶栏已打开时一帧切换到编辑");
        req(bar_move(2) == 2, "顶栏继续悬停切换到查看");
        req(bar_move(8) == 8, "顶栏跨项切换到帮助");
        req(bar_move(0) == 0, "顶栏反向切换到程序");
        alg_window_inject_key_code(app.window, ALG_KEY_ESCAPE, 0, 0, 0, 0);
        req(bar_move(1) == -1, "Esc 关闭后悬停不再展开");
        algui_menu_bar_set_open(app.menu_bar, -1);
        req(dirty_ok && ctx_ok && loc_ok && close_r && empty_ok &&
            app.dock_work_visible && g_sync && alt_f,
            "标签脏态/右键菜单/批量关闭恢复、停靠重置与 Alt+F 顶栏助记键");

        // V.查看 -> 工具条 实时对勾、Alt+3 同步显隐、恢复默认界面布局快照、标题栏路径提示与程序树打开项目目录
        {
            sync_view_menu_checks(app);
            auto chk = [&](int32_t id) {
                return app.view_menu && id >= 0 && algui_menu_is_item_check(app.view_menu, id) != 0;
            };
            const bool init_chk = !app.default_dock_layout_json.empty() &&
                                  chk(app.view_menu_checks.std_tb) &&
                                  chk(app.view_menu_checks.build_tb) &&
                                  chk(app.view_menu_checks.statusbar) &&
                                  chk(app.view_menu_checks.work_dock) &&
                                  chk(app.view_menu_checks.status_dock) &&
                                  chk(app.view_menu_checks.work_and_status);

            if (app.dock && app.slot_std_tb) algui::DockPane(app.dock).set_pane_visible(app.slot_std_tb, false);
            if (app.statusbar) {
                alg_widget_set_visible(app.statusbar, 0);
                if (app.root_col) algui_layout_apply(app.root_col);
            }
            (void)execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_AND_STATUS_DOCK);
            sync_view_menu_checks(app);
            const bool off_chk = !chk(app.view_menu_checks.std_tb) &&
                                 !chk(app.view_menu_checks.statusbar) &&
                                 !chk(app.view_menu_checks.work_dock) &&
                                 !chk(app.view_menu_checks.status_dock) &&
                                 !chk(app.view_menu_checks.work_and_status);

            reset_dock_layout_cmd(app);
            const bool restored_chk = chk(app.view_menu_checks.std_tb) &&
                                      chk(app.view_menu_checks.statusbar) &&
                                      chk(app.view_menu_checks.work_dock) &&
                                      chk(app.view_menu_checks.status_dock) &&
                                      chk(app.view_menu_checks.work_and_status) &&
                                      app.statusbar && alg_widget_is_visible(app.statusbar) != 0;

            bool prog_dir_menu_ok = false;
            if (show_prog_tree_context_menu(app, 0, 120.0f, 120.0f) == 1 && app.ctx_menu) {
                const int32_t cnt = algui_menu_item_count(app.ctx_menu);
                for (int32_t i = 0; i < cnt; ++i) {
                    const char* txt = algui_menu_item_text(app.ctx_menu, i);
                    if (txt && std::string_view(txt) == "打开项目所在目录") {
                        prog_dir_menu_ok = true;
                        break;
                    }
                }
                algui_menu_close(app.ctx_menu);
            }

            alg_widget title_lbl = alg_window_title_part(app.window, ALG_TITLE_LABEL);
            const bool saved_empty = app.empty_workspace;
            const bool saved_loaded = app.project_doc.loaded;
            const std::string saved_path = app.project_doc.path_utf8;

            app.empty_workspace = false;
            app.project_doc.loaded = true;
            app.project_doc.path_utf8 = "F:\\desk\\demo\\demo.eproj";
            sync_status_and_title(app);
            const char* tip_saved = title_lbl ? algui_tooltip_text(title_lbl) : nullptr;
            const bool tip_saved_ok = tip_saved && std::string_view(tip_saved) == "F:\\desk\\demo\\demo.eproj";

            app.project_doc.path_utf8.clear();
            sync_status_and_title(app);
            const char* tip_mem = title_lbl ? algui_tooltip_text(title_lbl) : nullptr;
            const bool tip_mem_ok = tip_mem &&
                                    std::string_view(tip_mem).find("内存工程，暂未保存") != std::string_view::npos;

            app.empty_workspace = true;
            sync_status_and_title(app);
            const char* tip_empty = title_lbl ? algui_tooltip_text(title_lbl) : nullptr;
            const bool tip_empty_ok = tip_empty && std::string_view(tip_empty) == "当前未打开工程";

            app.empty_workspace = saved_empty;
            app.project_doc.loaded = saved_loaded;
            app.project_doc.path_utf8 = saved_path;
            sync_status_and_title(app);

            bool title_hover_ok = false;
            if (title_lbl) {
                alg_widget title_bar = alg_window_title_part(app.window, ALG_TITLE_BAR);
                const alg_rect bar_b = title_bar ? alg_widget_get_bounds(title_bar) : alg_rect{};
                const alg_rect lbl_b = alg_widget_get_bounds(title_lbl);
                const float hx = std::clamp(bar_b.w * 0.5f, lbl_b.x + 8.0f, lbl_b.x + lbl_b.w - 8.0f);
                const float hy = lbl_b.y + lbl_b.h * 0.5f;
                alg_window_inject_mouse(app.window, 0, hx, hy);
                for (int i = 0; i < 12; ++i) alg_window_inject_tick(app.window, 60.0f);
                alg_widget tip_w = algui_tooltip_widget(title_lbl);
                const alg_rect tip_b = tip_w ? alg_widget_get_bounds(tip_w) : alg_rect{};
                title_hover_ok = (algui_tooltip_visible(title_lbl) == 1) && tip_w != 0 &&
                                 tip_b.w > 20.0f && tip_b.y >= 3.5f;
                alg_window_inject_mouse(app.window, 0, 20.0f, 120.0f);
                algui_tooltip_hide(title_lbl);
            }

            req(init_chk && off_chk && restored_chk,
                "查看工具条实时对勾、Alt+3 同步显隐与出厂默认布局恢复");
            req(prog_dir_menu_ok,
                "程序树右键菜单包含打开项目所在目录");
            req(tip_saved_ok && tip_mem_ok && tip_empty_ok && title_hover_ok,
                "标题栏项目路径悬停提示（已保存/内存工程/空工作区与徽章悬停弹出）");
        }
    }

    // F1 上下文帮助、错误列表筛选与 Alt+F8 跳行、全局查找面板与输出控制台跳行
    {
        select_doc_tab(app, 1);
        const int32_t r_mb = find_editor_stmt_row(app.code_editor, "信息框");
        if (r_mb >= 0) {
            algui_code_editor_focus_cell(app.code_editor, r_mb, 0, 0);
            alg_widget_set_focus(app.code_editor);
            alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xFFBE, 0, 0, 0); // F1
            const char* ht = app.hint_memo ? alg_widget_get_text(app.hint_memo) : "";
            req(algui_dock_selected(app.dock, app.slot_hint) == app.slot_hint &&
                ht && std::string_view(ht).find("信息框") != std::string_view::npos,
                "F1 在代码行激活提示面板并展示命令文档");
        }

        const std::string main_t = app.doc_list.size() > 1 ? app.doc_list[1].title : "窗口程序集_启动窗口";
        app.build_diagnostics = {
            {0, "E9001", "示例语法错误", "自检", main_t, 10, 0, 0},
            {1, "W9002", "示例全局警告", "自检", "全局变量表", 2, 0, 0},
        };
        app.err_scope_mode = 0;
        rebuild_error_list(app);
        algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xFFC5, 0, 0, 1); // Alt+F8
        int32_t er = -1, ec = -1;
        algui_code_editor_active_cell(app.code_editor, &er, &ec);
        app.err_scope_mode = 1;
        rebuild_error_list(app);
        const bool scope_ok = algui_list_view_row_count(app.err_list) == 1;
        app.err_scope_mode = 0;
        clear_error_list_cmd(app);

        const size_t sym_cnt = run_project_global_search(app, "计算校验值", 0, false, false, false);
        const bool sym_nav = sym_cnt >= 2 && jump_adjacent_search_hit_cmd(app, 1) &&
                             algui_list_view_selected(app.sym_list) == 1;
        clear_search_results_cmd(app);

        log_out(app, ALG_CONSOLE_ERROR, "代码编译错误 (" + main_t + ":11): 输出跳行测试");
        const int32_t last_o = algui_console_line_count(app.out_console) - 1;
        const bool out_jmp = last_o >= 0 && jump_to_output_line_cmd(app, last_o);
        int32_t orow = -1, ocol = -1;
        algui_code_editor_active_cell(app.code_editor, &orow, &ocol);
        req(er == 9 && scope_ok && sym_nav && out_jmp && orow == 10,
            "错误列表 Alt+F8/文档范围筛选、查找结果跳转与输出控制台错误跳行");
    }

    // 富类型属性编辑器（宿主属性/字体/图片）+ 多选公共属性交集批量写回与原子撤销 + 设计器 Tab 键序
    if (ctx.has_windows_designer && app.fne_host.live_units().size() >= 4u) {
        select_doc_tab(app, 0);
        auto find_row = [&](std::string_view n) -> int32_t {
            const auto& bindings = ensure_designer_subsystem(app).live_prop_bindings;
            for (size_t i = 0; i < bindings.size(); ++i)
                if (bindings[i].item.name == n) return static_cast<int32_t>(i);
            return -1;
        };
        auto find_prop = [&](size_t u, std::string_view n, FnePropertyItem& out) {
            std::vector<FnePropertyItem> ps;
            if (!app.fne_host.read_unit_properties(u, ps)) return false;
            for (const auto& p : ps) if (p.name == n) { out = p; return true; }
            return false;
        };

        // 设计器 Tab / Shift+Tab / Esc 键序
        select_designer_units(app, {}, 0);
        alg_widget_set_focus(app.designer_canvas);
        alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
        const bool tab1 = app.selected_live_unit == 1u;
        alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 1, 0, 0);
        const bool tab_back = app.selected_live_unit == 1u;
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
        req(tab1 && tab_back && app.selected_live_unit == 0u, "设计器 Tab/Shift+Tab/Esc 焦点键序");

        core::DesignerFormState orig_state;
        const bool saved_orig = capture_current_designer_state(app, "备份", orig_state);
        app.designer_undo.clear();

        select_designer_units(app, {1u}, 1u);
        fne_codec::UnitFontSpec f1{}; f1.family = "微软雅黑"; f1.point_size10 = 120; f1.weight = 700; f1.italic = true;
        static constexpr uint8_t kBmp[58] = {'B','M',58,0,0,0,0,0,0,0,54,0,0,0,40,0,0,0,1,0,0,0,1,0,0,0,1,0,24,0,0,0,0,0,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x40,0x80,0xC0,0};
        const bool w1 = apply_prop_grid_value_change(app, find_row("标记"), "TAG1", ALGUI_PROP_COLOR_UNSET) &&
                        apply_prop_grid_value_change(app, find_row("鼠标指针"), "手型", ALGUI_PROP_COLOR_UNSET) &&
                        apply_prop_grid_value_change(app, find_row("字体"), fne_codec::encode_unit_font_spec(f1), ALGUI_PROP_COLOR_UNSET) &&
                        apply_prop_grid_blob_change(app, find_row("图片"), {std::begin(kBmp), std::end(kBmp)}, "载入 ");
        FnePropertyItem pp{};
        const bool bmp_ok = find_prop(1u, "图片", pp) && pp.value_utf8.find("BMP") != std::string::npos;

        // 多选按钮1 + 编辑框1 批量改字体并单步撤销还原
        select_designer_units(app, {1u, 2u}, 1u);
        fne_codec::UnitFontSpec f2{}; f2.family = "黑体"; f2.point_size10 = 110; f2.weight = 400;
        const bool batch_ok = app.prop_grid_multi_mode && find_row("名称") < 0 &&
            apply_prop_grid_value_change(app, find_row("字体"), fne_codec::encode_unit_font_spec(f2), ALGUI_PROP_COLOR_UNSET);
        FnePropertyItem p1f{}, p2f{};
        const bool wrote_both = find_prop(1u, "字体", p1f) && p1f.value_utf8.find("黑体") != std::string::npos &&
                                find_prop(2u, "字体", p2f) && p2f.value_utf8.find("黑体") != std::string::npos;
        const bool undo_ok = designer_undo_cmd(app) &&
                             find_prop(1u, "字体", p1f) && p1f.value_utf8.find("微软雅黑") != std::string::npos;
        req(w1 && bmp_ok && batch_ok && wrote_both && undo_ok,
            "富属性(标记/指针/字体/图片)写回与多选批量字体单步撤销");

        // 文本型属性多行长文本输入（... 按钮、名称排除、对话框编辑回调与 Win32 CRLF 写回）
        {
            select_designer_units(app, {2u}, 2u);
            const int32_t name_r = find_row("名称");
            const int32_t content_r = find_row("内容");
            alg_rect btn_rc{};
            algui_prop_grid_set_selected(app.prop_grid, name_r);
            const bool name_no_btn = (name_r >= 0) && (algui_prop_grid_button_rect(app.prop_grid, name_r, &btn_rc) == 0);
            algui_prop_grid_set_selected(app.prop_grid, content_r);
            const bool content_has_btn = (content_r >= 0) && (algui_prop_grid_button_rect(app.prop_grid, content_r, &btn_rc) != 0);

            bool dlg_committed = false;
            std::string init_seen;
            if (content_r >= 0) {
                auto dlg = open_long_text_dialog(
                    app, /*show=*/false, nullptr, "旧一行\r\n旧二行",
                    [&](const std::string& lf) {
                        const std::string payload = normalize_prop_text_newlines(lf, true);
                        dlg_committed = apply_prop_grid_value_change(app, content_r, payload, ALGUI_PROP_COLOR_UNSET);
                    },
                    "请输入文本:", "编辑属性「内容」");
                if (dlg && dlg->find("lt_memo") && dlg->on_command) {
                    const char* t0 = alg_widget_get_text(dlg->find("lt_memo"));
                    init_seen = t0 ? t0 : "";
                    alg_widget_set_text(dlg->find("lt_memo"), "第一行\n第二行\n第三行");
                    dlg->on_command(*dlg, "ok", "");
                }
            }
            FnePropertyItem pc{};
            const bool readback_ok = find_prop(2u, "内容", pc) &&
                                     pc.value_utf8.find("第一行") != std::string::npos &&
                                     pc.value_utf8.find("第三行") != std::string::npos &&
                                     pc.value_utf8.find(10) != std::string::npos;
            char disp_buf[512]{};
            const int32_t content_r2 = find_row("内容");
            if (content_r2 >= 0) {
                algui_prop_grid_get_value(app.prop_grid, content_r2, disp_buf, static_cast<int32_t>(sizeof(disp_buf)));
            }
            const std::string disp_str(disp_buf);
            const bool single_line_disp = disp_str.find(10) == std::string::npos &&
                                          disp_str.find('\r') == std::string::npos &&
                                          disp_str.find("第一行") != std::string::npos;
            const bool norm_ok = normalize_prop_text_newlines("a\nb", true) == "a\r\nb" &&
                                 normalize_prop_text_newlines("a\r\nb", false) == "a\nb";
            req(name_no_btn && content_has_btn && init_seen == "旧一行\n旧二行" &&
                dlg_committed && readback_ok && single_line_disp && norm_ok,
                "文本型属性 ... 长文本对话框、名称排除与 Win32 多行内容写回");
        }

        if (saved_orig) (void)restore_designer_form_state(app, orig_state);
        app.designer_undo.clear();
        clear_all_doc_tabs_unsaved(app);
        select_designer_units(app, {}, 0);
        select_doc_tab(app, 1);
    }

    // 调试面板（诊断监控环形缓冲 + 调用栈/变量/监视 + 表达式求值）
    {
        auto& dbg = ensure_debug_subsystem(app);
        reset_debug_telemetry(app, 4242u, true);
        for (int i = 0; i < 60; ++i) push_debug_telemetry_sample(app, 12.0f + float((i * 7) % 65), 24.0f + i * 0.5f, 0.5f);
        const bool tel_ok = dbg.telemetry.count == kTelemetryCapacity && dbg.telemetry.peak_cpu >= 74.0f;
        set_debug_telemetry_hover_sample(app, 0, 24);
        finish_debug_telemetry_session(app);
        reset_debug_telemetry(app);

        dbg.frames = {{0x04010002u, 0x10u, 0x19FF20u, "计算和", "程序集1", 0}};
        refresh_debug_stack_panel(app);
        add_debug_watch_expr(app, "12 + 30");
        add_debug_watch_expr(app, "12 + 30");
        std::string et, ev;
        req(tel_ok && dbg.telemetry.count == 0u && algui_list_view_row_count(dbg.stk_list) == 1 &&
            dbg.watches.size() == 1u && evaluate_live_debug_expr(app, "12 + 30", et, ev) && ev == "42",
            "诊断监控环形缓冲、调试面板与离线表达式求值");
        dbg.frames.clear();
        dbg.watches.clear();
        refresh_debug_stack_panel(app);
        refresh_debug_watches_panel(app);
    }

    // 事件函数体可编辑首行聚焦、折叠不插假空行、scrollBeyondLastLine、Alt+滚轮 5x 与设计页顶部事件下拉跳转
    {
        select_doc_tab(app, 1);
        alg_widget ed = app.active_code_editor();
        const std::string saved = export_code_editor_source_utf8(ed);

        core::UnitEventOption ev_k;
        ev_k.name = "键被按下";
        ev_k.return_type = edk::abi::Raw(edk::abi::SystemDataType::Bool);
        ev_k.args.push_back({edk::abi::Raw(edk::abi::SystemDataType::Int), true, "键码", ""});
        const bool ok_ev = focus_or_append_event_handler(app, "_回归按钮_键被按下",
            core::build_event_handler_sub_source("回归按钮", ev_k, app.sdk_meta));
        int32_t ar = -1, ac = 0;
        algui_code_editor_active_cell(ed, &ar, &ac);
        const bool ev_body_ok = ok_ev && ar >= 2 && algui_code_editor_row_decl_kind(ed, ar) == ALGUI_CODE_DECL_NONE &&
                                algui_code_editor_row_decl_kind(ed, ar - 1) == ALGUI_CODE_DECL_PARAM;

        // 折叠末尾子程序点击下方空白不偷插空行 + Alt+滚轮 5x 加速
        int32_t el = 0;
        algui_code_editor_load_source(ed, ".程序集 窗口程序集_测\n\n.子程序 _空事件\n\n", &el);
        alg_window_render_to_png(app.window, "", 0, 0);
        const alg_rect eb = alg_widget_get_bounds(ed);
        alg_window_inject_mouse(app.window, 1, eb.x + 120.0f, eb.y + eb.h - 40.0f);
        alg_window_inject_mouse(app.window, 2, eb.x + 120.0f, eb.y + eb.h - 40.0f);
        const int32_t r_after = algui_code_editor_row_count(ed);
        algui_code_editor_toggle_fold(ed, 1);
        alg_window_render_to_png(app.window, "", 0, 0);
        alg_window_inject_mouse(app.window, 1, eb.x + 120.0f, eb.y + eb.h - 40.0f);
        alg_window_inject_mouse(app.window, 2, eb.x + 120.0f, eb.y + eb.h - 40.0f);
        const bool fold_safe = r_after == 3 && algui_code_editor_row_count(ed) == 3;

        std::string lsrc = ".版本 2\n\n.程序集 程序集1\n\n.子程序 _滚轮\n";
        for (int i = 0; i < 60; ++i) lsrc += "调试输出 (" + std::to_string(i) + ")\n";
        algui_code_editor_load_source(ed, lsrc.c_str(), &el);
        algui_code_editor_scroll_to_row(ed, 0);
        algui_code_editor_focus_cell(ed, 0, 0, 0);
        alg_window_render_to_png(app.window, "", 0, 0);
        alg_rect c0{}, c1{}, c2{};
        algui_code_editor_caret_rect(ed, &c0);
        alg_window_inject_mouse(app.window, 0, eb.x + eb.w * 0.5f, eb.y + eb.h * 0.5f);
        alg_window_inject_wheel(app.window, eb.x + eb.w * 0.5f, eb.y + eb.h * 0.5f, -1.0f);
        algui_code_editor_caret_rect(ed, &c1);
        alg_window_inject_mouse_ex(app.window, 0, eb.x + eb.w * 0.5f, eb.y + eb.h * 0.5f, 0, 0, 1);
        alg_window_inject_wheel(app.window, eb.x + eb.w * 0.5f, eb.y + eb.h * 0.5f, -1.0f);
        algui_code_editor_caret_rect(ed, &c2);
        const float dy1 = c0.y - c1.y, dya = c1.y - c2.y;
        req(ev_body_ok && fold_safe && dy1 > 5.0f && std::fabs(dya - dy1 * 5.0f) <= 1.0f,
            "事件体首行聚焦、折叠不插假行与 Alt+滚轮 5x 滚动");

        algui_code_editor_load_source(ed, saved.c_str(), &el);
        algui_code_editor_scroll_to_row(ed, 0);
        refresh_locate_toolbar(app);

#ifdef _WIN32
        // 设计页/代码页切换左停靠宽度一致 + 顶部事件下拉框跳转
        select_doc_tab(app, 0);
        alg_rect rf{}, rc{};
        algui_dock_pane_rect(app.dock, app.slot_prop, &rf);
        int32_t create_idx = -1;
        for (size_t i = 0; i < app.locate_sub_labels.size(); ++i)
            if (app.locate_sub_labels[i].starts_with("√ ") &&
                app.locate_sub_labels[i].find("创建完毕") != std::string::npos) { create_idx = static_cast<int32_t>(i); break; }
        if (create_idx > 0) algui_combo_box_set_selected(app.locate_sub_cb, create_idx);
        algui_dock_pane_rect(app.dock, app.slot_prop, &rc);
        req(rf.w > 100.0f && std::fabs(rf.w - rc.w) <= 1.0f && create_idx > 0 && !is_active_tab_form(app),
            "设计/代码页左侧停靠宽度一致与顶部事件下拉跳转");
#endif
    }

    // 长文本常量：右键新建空表行，双击常量值打开长文本导入/显示对话框并写回
    {
        const int32_t prev_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        const bool prev_dirty = app.project_doc.dirty;
        open_doc_by_key(app, "code:constants");
        alg_widget ced = app.active_code_editor();
        auto& proj = app.project_doc.raw;
        const size_t before_cnt = proj.resource.constants.size();
        insert_long_text_constant_cmd(app);
        bool created = false, row_ok = false, dialog_ok = false;
        std::string new_name;
        if (proj.resource.constants.size() == before_cnt + 1 && ced) {
            const auto& created_c = proj.resource.constants.back();
            new_name = created_c.name;
            created = (created_c.type & eobjparse::sections::kConstantLongTextFlag) != 0u &&
                      created_c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
                      created_c.decodedValue.text.empty();
            int32_t row = -1;
            const int32_t rn = algui_code_editor_row_count(ced);
            for (int32_t r = rn - 1; r >= 0; --r) {
                const char* n0 = algui_code_editor_cell_text(ced, r, 0);
                const char* n1 = algui_code_editor_cell_text(ced, r, 1);
                if (n0 && std::string_view(core::trim_ascii_sv(n0)) == new_name &&
                    n1 && std::string_view(core::trim_ascii_sv(n1)) == "<文本长度: 0>") { row = r; break; }
            }
            row_ok = row >= 0;
            if (row >= 0) {
                auto dlg = open_long_text_constant_dialog(app, ced, row, false);
                if (dlg && dlg->find("lt_memo") && dlg->on_command) {
                    const char* init_txt = alg_widget_get_text(dlg->find("lt_memo"));
                    const bool init_empty = init_txt && init_txt[0] == 0;
                    alg_widget_set_text(dlg->find("lt_memo"), "长文本测试内容");
                    dlg->on_command(*dlg, "ok", "");
                    bool found = false;
                    for (const auto& c : proj.resource.constants) {
                        if (c.name == new_name) {
                            found = (c.type & eobjparse::sections::kConstantLongTextFlag) != 0u &&
                                    c.decodedValue.kind == eobjparse::sections::ConstantValue::Kind::Text &&
                                    c.decodedValue.text == "长文本测试内容";
                            break;
                        }
                    }
                    dialog_ok = init_empty && found;
                }
            }
        }
        if (proj.resource.constants.size() > before_cnt) {
            proj.resource.constants.resize(before_cnt);
            proj.resource.rawConstantCollection.clear();
            populate_program_tree(app);
            reload_open_constants_tab(app);
        }
        app.project_doc.dirty = prev_dirty;
        if (prev_sel >= 0) select_doc_tab(app, prev_sel);
        req(created && row_ok && dialog_ok,
            "长文本常量：新建空行与双击值列长文本对话框写回");
    }

    // 长文本查看框滑块条：加宽样式、悬停变手型指针
    {
        std::string many_lines;
        for (int i = 0; i < 200; ++i) {
            many_lines += "第" + std::to_string(i) + "行 长文本滚动条测试内容\n";
        }
        auto sess = open_long_text_dialog(app, false, nullptr, many_lines);
        alg_widget memo = sess ? sess->find("lt_memo") : 0;
        bool bar_ok = sess && sess->win && memo != 0;
        if (bar_ok) {
            alg_window_inject_tick(sess->win, 16.0f);
            alg_rect cr{};
            (void)algui_edit_box_caret_rect(memo, &cr);   // force layout so scrollbar exists
            alg_window_inject_tick(sess->win, 16.0f);
            const float sbw = alg_widget_style_number(memo, "scrollbar-width", 0.0f,
                                                      ALG_STYLE_ANY_STATE);
            const alg_rect mb = alg_widget_get_bounds(memo);
            const int32_t cur_bar = alg_window_cursor_at(sess->win, mb.x + mb.w - 14.0f,
                                                         mb.y + mb.h * 0.5f);
            bar_ok = sbw >= 9.0f && cur_bar == ALG_CURSOR_HAND;
        }
        req(bar_ok, "长文本查看框滑块条加宽且悬停变手型指针");
    }

    // 左侧程序树：程序集/类下展开子程序、动态库命令表展开 DLL 命令并点击精准定位
    {
        const int32_t prev_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        auto& raw = app.project_doc.raw;
        const size_t prev_dlls = raw.program.dllCommands.size();
        eobjparse::sections::DllCommand test_dll{};
        test_dll.id = core::allocate_project_id(raw, edk::ids::kKindDllCommand);
        test_dll.name = "自检动态库命令";
        test_dll.library = "kernel32.dll";
        test_dll.api = "GetTickCount";
        test_dll.returnType = edk::abi::sdt_int;
        raw.program.dllCommands.push_back(test_dll);
        populate_program_tree(app);

        int32_t sub_node_id = -1;
        int32_t dll_node_id = -1;
        for (int32_t i = 0; i < static_cast<int32_t>(app.prog_model.nodes.size()); ++i) {
            const auto& nd = app.prog_model.nodes[static_cast<size_t>(i)];
            if (sub_node_id < 0 && nd.node_kind == TreeNodeKind::Subroutine && nd.asm_index >= 0 && !nd.label.empty()) {
                sub_node_id = i;
            }
            if (dll_node_id < 0 && nd.node_kind == TreeNodeKind::DllCommand && nd.label == "自检动态库命令") {
                dll_node_id = i;
            }
        }
        bool sub_jump_ok = false;
        if (sub_node_id >= 0) {
            const auto& sn = app.prog_model.nodes[static_cast<size_t>(sub_node_id)];
            sub_jump_ok = focus_subroutine_decl(app, sn.asm_index, sn.handler_id, sn.label);
            if (sub_jump_ok && app.active_code_editor()) {
                int32_t ar = -1, ac = -1;
                const char* ct = algui_code_editor_active_cell(app.active_code_editor(), &ar, &ac)
                    ? algui_code_editor_cell_text(app.active_code_editor(), ar, 0) : nullptr;
                sub_jump_ok = (ar >= 0 &&
                               algui_code_editor_row_decl_kind(app.active_code_editor(), ar) == ALGUI_CODE_DECL_SUB &&
                               ct && std::string_view(core::trim_ascii_sv(ct)) == sn.label);
            }
        }
        bool dll_jump_ok = false;
        if (dll_node_id >= 0) {
            const auto& dn = app.prog_model.nodes[static_cast<size_t>(dll_node_id)];
            dll_jump_ok = focus_dll_command_decl(app, dn.dll_cmd_index);
            if (dll_jump_ok && app.active_code_editor()) {
                int32_t ar = -1, ac = -1;
                const char* ct = algui_code_editor_active_cell(app.active_code_editor(), &ar, &ac)
                    ? algui_code_editor_cell_text(app.active_code_editor(), ar, 0) : nullptr;
                dll_jump_ok = (ar >= 0 &&
                               algui_code_editor_row_decl_kind(app.active_code_editor(), ar) == ALGUI_CODE_DECL_DLL_CMD &&
                               ct && std::string_view(core::trim_ascii_sv(ct)) == "自检动态库命令");
            }
        }
        raw.program.dllCommands.resize(prev_dlls);
        populate_program_tree(app);
        if (prev_sel >= 0) select_doc_tab(app, prev_sel);
        req(sub_node_id >= 0 && sub_jump_ok && dll_node_id >= 0 && dll_jump_ok,
            "程序树程序集/类子程序与动态库命令展开及精准跳转");
    }

    // 诊断整页行号换算（未打开页签也能精确算出行号）+ 多页签实时检查防跨页泄漏/重复报错
    {
        const int32_t prev_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        auto saved_raw = app.project_doc.raw;
        const auto saved_diags = app.build_diagnostics;
        clear_error_list_cmd(app);

        auto& raw = app.project_doc.raw;
        eobjparse::sections::Assembly extra_asm{};
        extra_asm.id = core::allocate_project_id(raw, edk::ids::kKindAssembly);
        extra_asm.name = "自检程序集B";
        const size_t extra_asm_idx = raw.program.assemblies.size();
        raw.program.assemblies.push_back(extra_asm);

        const std::string asm_b_src =
            ".版本 2\n\n"
            ".程序集 自检程序集B\n\n"
            ".子程序 辅助子程序\n\n"
            "调试输出 (“ok”)\n\n"
            ".子程序 目标子程序\n"
            ".局部变量 a, 整数型, 静态, 10\n"
            ".局部变量 b, 整数型\n\n"
            "调试输出 (1)\n\n"
            "调试输出 (2)\n\n"
            "调试输出 (3)\n";
        core::CodeCommitResult cres;
        const bool committed_b = core::commit_assembly_source(
            raw, extra_asm_idx, asm_b_src, app.sdk_meta, cres, core::StatementPolicy::PreservePending);

        const eobjparse::sections::Handler* target_h = nullptr;
        for (const auto& h : raw.program.handlers) {
            if (h.assembly == extra_asm.id && h.name == "目标子程序") { target_h = &h; break; }
        }
        uint32_t stmt3_off = 0;
        if (target_h) {
            const auto srows = core::collect_handler_statement_rows(*target_h, raw.Charset());
            if (srows.size() >= 3u) stmt3_off = srows[2].offset;
        }

        // 1) 未打开 自检程序集B 页签时直接按工程模型重映射整页行号 + 同步文案
        char raw_diag_line[512]{};
        std::snprintf(
            raw_diag_line, sizeof(raw_diag_line),
            "[10041] 程序集 \"自检程序集B\" › 子程序 \"目标子程序\" 第 11 条语句：调用子程序时传递了过多的参数。 (0x%08x +0x%x)",
            target_h ? target_h->id : 0u, stmt3_off);
        core::BuildDiagnostic parsed_diag;
        std::string clean_line;
        const bool parsed_ok = core::parse_easycl_diagnostic_line(
            raw_diag_line, app.project_doc, parsed_diag, clean_line);
        std::vector<core::BuildDiagnostic> build_diags{parsed_diag};
        remap_build_diagnostics_to_editor_lines(app, build_diags);

        // 打开 自检程序集B 验证未打开态算出的行号与真实编辑器行号 1:1 完全一致
        const std::string asm_b_key = "code:asm:" + std::to_string(extra_asm_idx);
        const std::string fmt_b = ec::core::format_assembly_source(raw, extra_asm_idx, &app.sdk_meta);
        alg_widget ed_b = open_or_focus_code_tab(
            app, asm_b_key, extra_asm.name, CompIcon::CodeFile, fmt_b, static_cast<int32_t>(extra_asm_idx));
        int32_t expected_row = -1;
        if (ed_b) {
            for (const auto& t : app.doc_list) {
                if (t.editor == ed_b) {
                    expected_row = resolve_diagnostic_editor_row(app, t, parsed_diag);
                    break;
                }
            }
        }
        const int32_t expected_line = expected_row + 1;
        const std::string expected_msg_tag = "第 " + std::to_string(expected_line) + " 行";
        const bool closed_remap_ok =
            committed_b && target_h && parsed_ok && expected_line > 8 &&
            build_diags.size() == 1u &&
            build_diags[0].line == expected_line &&
            build_diags[0].message.find(expected_msg_tag) != std::string::npos &&
            build_diags[0].message.find("第 11 条语句") == std::string::npos;

        // 2) 同时打开两个程序集页签：页签 B 与主程序集页签先后收到同一份整工程 easycl 输出，
        //    主程序集页签不得把页签 B 的诊断以原始子程序行号泄漏进错误列表造成重复。
        clear_error_list_cmd(app);
        const DocTabInfo* tab_b = nullptr;
        const DocTabInfo* tab_main = nullptr;
        for (const auto& t : app.doc_list) {
            if (t.editor == ed_b) tab_b = &t;
            else if (t.kind == DocTabInfo::Kind::Code && t.asm_index == 0 && t.editor) tab_main = &t;
        }
        if (tab_b && tab_main) {
            const std::vector<std::string> raw_lines{raw_diag_line};
            apply_live_easycl_lines_to_tab(app, *tab_b, app.project_doc, app.project_doc.path_utf8, raw_lines);
            apply_live_easycl_lines_to_tab(app, *tab_main, app.project_doc, app.project_doc.path_utf8, raw_lines);
        }
        const bool multi_tab_dedup_ok =
            app.build_diagnostics.size() == 1u &&
            app.build_diagnostics[0].code == "10041" &&
            app.build_diagnostics[0].line == expected_line &&
            app.build_diagnostics[0].file == extra_asm.name &&
            app.build_diagnostics[0].message.find(expected_msg_tag) != std::string::npos;

        // 关闭临时页签并恢复工程与诊断状态
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == asm_b_key) {
                (void)close_doc_tab_at(app, static_cast<int32_t>(i));
                break;
            }
        }
        app.project_doc.raw = std::move(saved_raw);
        app.build_diagnostics = saved_diags;
        rebuild_error_list(app);
        populate_program_tree(app);
        if (prev_sel >= 0 && prev_sel < static_cast<int32_t>(app.doc_list.size())) {
            select_doc_tab(app, prev_sel);
        }
        req(closed_remap_ok && multi_tab_dedup_ok,
            "未打开代码页诊断整页行号换算、文案行号对齐及多页签实时检查防重复泄漏");
    }

    // 无基类私有类 .类 表头加载到 AlGUI 编辑器 + 左侧程序树资源悬停/单击预览与三类载荷识别
    {
        auto saved_raw = app.project_doc.raw;
        const int32_t prev_sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;

        // 1) 无基类私有类经 ec_formatter 输出 `.类 驱动类` 后在 AlGUI 中直接解析为 ALGUI_CODE_DECL_CLASS
        const size_t cls_i = core::insert_new_assembly(app.project_doc.raw, true, "驱动类");
        app.project_doc.raw.program.assemblies[cls_i].name = "驱动类";
        const std::string cls_src = ec::core::format_assembly_source(app.project_doc.raw, cls_i, &app.sdk_meta);
        const std::string cls_key = "code:asm:" + std::to_string(cls_i);
        alg_widget cls_ed = open_or_focus_code_tab(
            app, cls_key, "驱动类", CompIcon::CodeFile, cls_src, static_cast<int32_t>(cls_i));
        bool class_decl_ok = cls_src.starts_with(".类 驱动类\n") && cls_ed != 0;
        if (cls_ed) {
            bool found_class_row = false;
            const int32_t rc = algui_code_editor_row_count(cls_ed);
            for (int32_t r = 0; r < rc; ++r) {
                if (algui_code_editor_row_decl_kind(cls_ed, r) == ALGUI_CODE_DECL_CLASS) {
                    const char* cname = algui_code_editor_cell_text(cls_ed, r, 0);
                    if (cname && std::string_view(cname) == "驱动类") {
                        found_class_row = true;
                        break;
                    }
                }
            }
            class_decl_ok = class_decl_ok && found_class_row;
        }
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == cls_key) {
                (void)close_doc_tab_at(app, static_cast<int32_t>(i));
                break;
            }
        }
        req(class_decl_ok, "无基类私有类 .类 表头在 AlGUI 代码编辑器中渲染为类模块表");

        // 2) 三类资源载荷魔数识别（BMP/PNG 图片、WAV 音频、Windows PE/SYS + ZIP + JSON 二进制/文本）
        std::vector<uint8_t> bmp_1x1(58u, 0u);
        bmp_1x1[0] = 'B'; bmp_1x1[1] = 'M'; bmp_1x1[2] = 58u; bmp_1x1[10] = 54u;
        bmp_1x1[14] = 40u; bmp_1x1[18] = 1u; bmp_1x1[22] = 1u; bmp_1x1[26] = 1u;
        bmp_1x1[28] = 24u; bmp_1x1[34] = 4u; bmp_1x1[56] = 0xFFu;
        const std::vector<uint8_t> png_hdr = {
            0x89u, 'P', 'N', 'G', 0x0Du, 0x0Au, 0x1Au, 0x0Au,
            0x00u, 0x00u, 0x00u, 0x0Du, 'I', 'H', 'D', 'R',
            0x00u, 0x00u, 0x00u, 64u, 0x00u, 0x00u, 0x00u, 32u,
        };
        std::vector<uint8_t> wav_44(44u, 0u);
        std::memcpy(wav_44.data(), "RIFF\x24\x00\x00\x00WAVEfmt ", 16u);
        wav_44[16] = 16u; wav_44[20] = 1u; wav_44[22] = 2u;
        wav_44[24] = 0x44u; wav_44[25] = 0xACu; // 44100 Hz
        wav_44[34] = 16u;
        std::memcpy(wav_44.data() + 36u, "data\x00\x00\x00\x00", 8u);
        std::vector<uint8_t> pe_sys(160u, 0u);
        pe_sys[0] = 'M'; pe_sys[1] = 'Z'; pe_sys[0x3Cu] = 0x40u;
        std::memcpy(pe_sys.data() + 0x40u, "PE\0\0", 4u);
        pe_sys[0x44u] = 0x64u; pe_sys[0x45u] = 0x86u; // x64
        pe_sys[0x54u] = 70u;                           // opt header size
        pe_sys[0x58u] = 0x0Bu; pe_sys[0x59u] = 0x02u; // PE32+
        pe_sys[0x9Cu] = 1u;                            // Native subsystem (.sys)
        const std::vector<uint8_t> zip_hdr = {'P', 'K', 0x03u, 0x04u, 20u, 0u, 0u, 0u, 8u, 0u};
        const std::string json_txt = "{\"driver\":\"ok\",\"ver\":2}";
        const std::span<const uint8_t> json_span(
            reinterpret_cast<const uint8_t*>(json_txt.data()), json_txt.size());

        const auto s_png = inspect_binary_resource_payload(1u, "标志", edk::ids::ResourceKind::Picture, false, "", png_hdr);
        const auto s_wav = inspect_binary_resource_payload(2u, "提示音", edk::ids::ResourceKind::Sound, false, "", wav_44);
        const auto s_sys = inspect_binary_resource_payload(3u, "内核驱动", edk::ids::ResourceKind::Picture, true, "备注", pe_sys);
        const auto s_zip = inspect_binary_resource_payload(4u, "资源包", edk::ids::ResourceKind::Picture, false, "", zip_hdr);
        const auto s_jsn = inspect_binary_resource_payload(5u, "配置", edk::ids::ResourceKind::Picture, false, "", json_span);

        const bool inspect_ok =
            s_png.category == ResourcePayloadCategory::Image && s_png.format_tag == "PNG" &&
            s_png.image_width == 64 && s_png.image_height == 32 && !s_png.md5_prefix.empty() &&
            s_wav.category == ResourcePayloadCategory::Audio && s_wav.format_tag == "WAV" &&
            s_wav.action_hint.contains("试听/属性") &&
            s_sys.category == ResourcePayloadCategory::Binary && s_sys.format_tag == "PE/SYS" &&
            s_sys.format_detail.contains("驱动") && s_sys.hex_lines.size() == 2u &&
            s_zip.category == ResourcePayloadCategory::Binary && s_zip.format_tag == "ZIP" &&
            s_jsn.category == ResourcePayloadCategory::Text && s_jsn.format_tag == "JSON" &&
            !s_jsn.text_excerpt.empty();

        // 3) 左侧程序树资源悬停浮窗与单击预览条实测
        core::BinaryResourceItem pic_item;
        pic_item.kind = edk::ids::ResourceKind::Picture;
        pic_item.name = "自检图标";
        pic_item.data = bmp_1x1;
        uint32_t pic_res_id = 0u;
        std::string res_err;
        const bool added_pic = core::upsert_binary_resource(app.project_doc.raw, pic_item, pic_res_id, res_err);
        auto& grp = app.project_doc.raw.editFilter.groups.emplace_back();
        grp.index = 1u;
        grp.parentIndex = 0u;
        grp.name = "自检资源目录";
        grp.memberIds.push_back(pic_res_id);
        populate_program_tree(app);

        int32_t pic_node = -1;
        for (size_t ni = 0; ni < app.prog_model.nodes.size(); ++ni) {
            const auto& nd = app.prog_model.nodes[ni];
            if (nd.node_kind == TreeNodeKind::PicResource && nd.res_id == pic_res_id) {
                pic_node = static_cast<int32_t>(ni);
                break;
            }
        }
        const bool hover_shown = added_pic && pic_node >= 0 &&
            show_prog_tree_resource_hover_preview_for_node(app, pic_node) &&
            is_prog_tree_resource_hover_preview_visible(app);
        hide_prog_tree_resource_hover_preview(app);
        const bool hover_hidden = !is_prog_tree_resource_hover_preview_visible(app);

        show_prog_tree_resource_click_preview(app, pic_res_id, /*activate_hint_tab=*/true);
        const bool click_shown = is_prog_tree_resource_strip_visible(app) &&
            app.hint_raw_text.contains("自检图标") &&
            app.hint_raw_text.contains("BMP") &&
            app.hint_raw_text.contains("MD5");
        clear_prog_tree_resource_preview_cache(app);
        const bool click_hidden = !is_prog_tree_resource_strip_visible(app);

        app.project_doc.raw = std::move(saved_raw);
        populate_program_tree(app);
        if (prev_sel >= 0 && prev_sel < static_cast<int32_t>(app.doc_list.size())) {
            select_doc_tab(app, prev_sel);
        }
        req(inspect_ok && hover_shown && hover_hidden && click_shown && click_hidden,
            "左侧程序树资源三类载荷魔数识别与悬停浮窗/单击预览条联动");
    }
}

} // namespace easycore_ide::selftest_detail
