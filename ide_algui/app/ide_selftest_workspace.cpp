#include "ide_selftest_common.hpp"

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
        req(bar_move(9) == 9, "顶栏跨项切换到帮助");
        req(bar_move(0) == 0, "顶栏反向切换到程序");
        alg_window_inject_key_code(app.window, ALG_KEY_ESCAPE, 0, 0, 0, 0);
        req(bar_move(1) == -1, "Esc 关闭后悬停不再展开");
        algui_menu_bar_set_open(app.menu_bar, -1);
        req(dirty_ok && ctx_ok && loc_ok && close_r && empty_ok &&
            app.dock_work_visible && g_sync && alt_f,
            "标签脏态/右键菜单/批量关闭恢复、停靠重置与 Alt+F 顶栏助记键");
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
            for (size_t i = 0; i < app.live_prop_bindings.size(); ++i)
                if (app.live_prop_bindings[i].item.name == n) return static_cast<int32_t>(i);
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

        if (saved_orig) (void)restore_designer_form_state(app, orig_state);
        app.designer_undo.clear();
        clear_all_doc_tabs_unsaved(app);
        select_designer_units(app, {}, 0);
        select_doc_tab(app, 1);
    }

    // 调试面板（诊断监控环形缓冲 + 调用栈/变量/监视 + 表达式求值）
    {
        reset_debug_telemetry(app, 4242u, true);
        for (int i = 0; i < 60; ++i) push_debug_telemetry_sample(app, 12.0f + float((i * 7) % 65), 24.0f + i * 0.5f, 0.5f);
        const bool tel_ok = app.debug_telemetry.count == kTelemetryCapacity && app.debug_telemetry.peak_cpu >= 74.0f;
        set_debug_telemetry_hover_sample(app, 0, 24);
        finish_debug_telemetry_session(app);
        reset_debug_telemetry(app);

        app.debug_frames = {{0x04010002u, 0x10u, 0x19FF20u, "计算和", "程序集1", 0}};
        refresh_debug_stack_panel(app);
        add_debug_watch_expr(app, "12 + 30");
        add_debug_watch_expr(app, "12 + 30");
        std::string et, ev;
        req(tel_ok && app.debug_telemetry.count == 0u && algui_list_view_row_count(app.stk_list) == 1 &&
            app.debug_watches.size() == 1u && evaluate_live_debug_expr(app, "12 + 30", et, ev) && ev == "42",
            "诊断监控环形缓冲、调试面板与离线表达式求值");
        app.debug_frames.clear();
        app.debug_watches.clear();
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
}

} // namespace easycore_ide::selftest_detail
