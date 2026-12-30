#include <algui/algui_desktop.h>
#include <cmath>
#include "ide_selftest_common.hpp"

namespace easycore_ide::selftest_detail {

void run_selftest_editor_ux(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;
    {
        bool committed = false;
        const std::string original = "第一行：保留这段文字\n第二行：清空后可用 Ctrl+Z 撤销";
        auto dlg = open_ide_text_input_dialog(app, "修改变量值", "全局变量1  ·  文本型（无需引号，Shift+Enter 换行）",
            original, [&](const std::string&) { committed=true; }, false, app.window, true, true);
        const auto ed = dlg ? alg_window_focused_widget(dlg->win) : 0;
        req(ed && alg_widget_kind_of(ed)==ALG_WIDGET_EDIT_BOX,"修改变量值编辑框默认焦点");
        if (ed && alg_widget_kind_of(ed)==ALG_WIDGET_EDIT_BOX) {
            const auto dump=ec::platform::env_get("EASY_HOVER_CASES");
            algui_edit_box_set_selection_utf8(ed, 0, 9);
            if (!dump.empty()) alg_window_render_to_png(dlg->win,(dump+"/variable.png").c_str(),0,0);
            const auto before = alg_widget_get_bounds(ed);
            req(before.w>=600 && before.h>=220,"变量多行编辑框默认加大");
#if defined(_WIN32)
            alg_desktop_rect saved{};
            if (alg_window_get_bounds_px(dlg->win,&saved)) {
                auto bigger=saved;
                bigger.w+=120; bigger.h+=96;
                req(alg_window_restore_bounds(dlg->win,&bigger)!=0,"调整变量窗口大小");
                const auto after=alg_widget_get_bounds(ed);
                if (!dump.empty()) {
                    std::fprintf(stderr,"VAR_SIZE %.0fx%.0f -> %.0fx%.0f\n",before.w,before.h,after.w,after.h);
                    alg_window_render_to_png(dlg->win,(dump+"/variable-resized.png").c_str(),0,0);
                }
                req(after.w>before.w && after.h>before.h && original==alg_widget_get_text(ed),"编辑框跟随窗口宽高且保留文本");
                alg_window_restore_bounds(dlg->win,&saved);
                const auto back=alg_widget_get_bounds(ed);
                req(std::abs(back.w-before.w)<2 && std::abs(back.h-before.h)<2,"缩小恢复编辑框尺寸");
            }
#endif
            clear_variable_draft(ed);
            req(!*alg_widget_get_text(ed) && !committed && algui_edit_box_can_undo(ed),"清空全部草稿不提交，可撤销");
            req(algui_edit_box_undo(ed) && original==alg_widget_get_text(ed),"恢复多行变量草稿");
            req(algui_edit_box_redo(ed) && !*alg_widget_get_text(ed),"重做清空");
            algui_edit_box_undo(ed);
            algui_edit_box_set_selection_utf8(ed,0,9);
            const auto opened=show_edit_box_context_menu(app,ed,92,56);
            const auto menu=app.win_ctx_menus.find(dlg->win);
            int32_t anchor=0,caret=0;
            algui_edit_box_selection_utf8(ed,&anchor,&caret);
            req(opened && menu!=app.win_ctx_menus.end() && menu->second.actions.size()>=5 && anchor==0 && caret==9,"变量菜单保留中文选区和文本命令");
            if (!dump.empty()) alg_window_render_to_png(dlg->win,(dump+"/variable-menu.png").c_str(),0,0);
            if (menu!=app.win_ctx_menus.end()) {
                algui_menu_close(menu->second.menu);
                app.win_ctx_menus.erase(menu);
            }
            req(!committed && original==alg_widget_get_text(ed),"关闭菜单不写回变量");
        }
    }

    // 活跃编辑态透明前景保留语法着色 + 语句调用参数 `+`/`-` 展开、实时编辑、嵌套中缀/JSON 回写
    {
        const int32_t msg_r  = find_editor_stmt_row(app.code_editor, "信息框");
        const int32_t calc_r = find_editor_stmt_row(app.code_editor, "计算校验值 (");
        const int32_t add_r  = find_editor_stmt_row(app.code_editor, "加入成员");
        req(msg_r >= 0 && calc_r >= 0 && add_r >= 0, "定位展示页调用语句行");

        if (add_r >= 0) {
            algui_code_editor_focus_cell(app.code_editor, add_r, 0, 1);
            alg_widget ed_in = alg_window_focused_widget(app.window);
            const alg_color fg = ed_in ? alg_widget_style_color(ed_in, ALG_STYLE_TEXT_COLOR, {1, 1, 1, 255}, ALG_STATE_NORMAL) : alg_color{1, 1, 1, 255};
            req(ed_in != 0 && ed_in != app.code_editor && fg.a == 0,
                "活跃编辑行 edit_box 前景透明以透出语法着色");
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
        }

        if (msg_r >= 0 && calc_r >= 0 && add_r >= 0) {
            alg_rect tr{}, hid{};
            algui_code_editor_focus_cell(app.code_editor, calc_r, 0, 0);
            const bool caret_only = algui_code_editor_param_toggle_rect(app.code_editor, calc_r, &tr) == 1 &&
                                    algui_code_editor_param_toggle_rect(app.code_editor, add_r, &hid) == 0;
            const int32_t vis0 = algui_code_editor_visible_row_count(app.code_editor);
            algui_code_editor_toggle_param_expand(app.code_editor, msg_r);
            const int32_t msg_pc = algui_code_editor_param_count(app.code_editor, msg_r);
            const int32_t vis_simple = algui_code_editor_visible_row_count(app.code_editor);
            alg_widget_set_style_number(app.code_editor, ALGUI_CODE_PARAM_EXPAND_STYLE, 1.0f, ALG_STYLE_ANY_STATE);
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            const int32_t vis_smart = algui_code_editor_visible_row_count(app.code_editor);
            alg_widget_set_style_number(app.code_editor, ALGUI_CODE_PARAM_EXPAND_STYLE, 0.0f, ALG_STYLE_ANY_STATE);
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            const int32_t vis_back = algui_code_editor_visible_row_count(app.code_editor);

            // 原版展开参数提示逻辑 + 函数提示浮层默认置于当前行下方不遮挡上方代码
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 1, 1);
            algui_code_active_param_info ap{}; ap.struct_size = sizeof(ap);
            const bool ap_ok = algui_code_editor_active_param_info(app.code_editor, &ap) == 1 &&
                               ap.row == msg_r && ap.param_index == 1 &&
                               std::string_view(ap.callee_utf8) == "信息框" &&
                               std::string_view(ap.meta.name_utf8) == "按钮";
            alg_rect p_caret{};
            const bool got_pc = algui_code_editor_caret_rect(app.code_editor, &p_caret) != 0;
            const bool sig_below = app.sig_help.is_visible() &&
                                   app.sig_help.current().active_param == 1 &&
                                   got_pc && app.sig_help.bounds().y >= p_caret.y + p_caret.h;
            const bool hint_param_ok = show_context_help_at_cell(app, app.code_editor, msg_r, 0, 0, false) &&
                                       app.hint_raw_text.find("当前参数") != std::string::npos &&
                                       app.hint_raw_text.find("按钮") != std::string::npos &&
                                       app.hint_raw_text.find('\r') == std::string::npos;
            if (const std::string dump_dir = ec::platform::env_get("EASY_IDE_DUMP_PARAM_DIR"); !dump_dir.empty()) {
                const bool prev_light = app.light_theme;
                alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
                // 先滚到底部让全部 4 个展开参数都进入视口，再聚焦第 2 个参数（按钮）
                algui_code_editor_focus_param_cell(app.code_editor, msg_r, 3, 1);
                algui_code_editor_focus_param_cell(app.code_editor, msg_r, 1, 1);
                app.sig_help.hide();
                show_context_help_at_cell(app, app.code_editor, msg_r, 0, 0, true);
                app.light_theme = false;
                apply_ide_theme(app);
                alg_window_render_to_png(app.window, (dump_dir + "/mfc_param_dark.png").c_str(), 0, 0);
                app.light_theme = true;
                apply_ide_theme(app);
                alg_window_render_to_png(app.window, (dump_dir + "/mfc_param_light.png").c_str(), 0, 0);
                app.light_theme = prev_light;
                apply_ide_theme(app);
            }
            const bool new_ux_ok = msg_pc >= 3 && vis_simple == vis0 + msg_pc &&
                                   vis_smart == vis0 + msg_pc + 1 && vis_back == vis_simple &&
                                   ap_ok && sig_below && hint_param_ok;
            if (!new_ux_ok) {
                std::fprintf(stderr,
                    "  [param_ux] msg_pc=%d vis0=%d vis_simple=%d vis_smart=%d vis_back=%d "
                    "ap_ok=%d(row=%d,idx=%d,callee='%s',name='%s') sig_vis=%d sig_p=%d "
                    "got_pc=%d sig_y=%.1f caret_bot=%.1f hint_ok=%d\n",
                    msg_pc, vis0, vis_simple, vis_smart, vis_back,
                    ap_ok ? 1 : 0, ap.row, ap.param_index, ap.callee_utf8, ap.meta.name_utf8,
                    app.sig_help.is_visible() ? 1 : 0, app.sig_help.current().active_param,
                    got_pc ? 1 : 0, app.sig_help.bounds().y, p_caret.y + p_caret.h,
                    hint_param_ok ? 1 : 0);
            }
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
            req(new_ux_ok,
                "默认经典简单展开、可切智能参数表格、原版参数提示联动与函数提示置于行下不挡上方");

            algui_code_param_meta pm1{}; pm1.struct_size = sizeof(pm1); char v1[128]{};
            const bool got_m = algui_code_editor_get_param_item(app.code_editor, msg_r, 1, &pm1, v1, sizeof(v1)) == 1;
            algui_code_editor_set_param_value(app.code_editor, msg_r, 1, "64");
            const bool msg_upd = std::string_view(algui_code_editor_cell_text(app.code_editor, msg_r, 0)).find("64, 标题文本") != std::string_view::npos;
            algui_code_editor_toggle_param_expand(app.code_editor, msg_r);

            algui_code_editor_toggle_param_expand(app.code_editor, calc_r);
            algui_code_editor_set_param_value(app.code_editor, calc_r, 0, "108");
            const bool calc_upd = std::string_view(algui_code_editor_cell_text(app.code_editor, calc_r, 0)) ==
                                  "校验结果 ＝ 计算校验值 (108, 窗口已初始化, 活动任务队列)";
            algui_code_editor_toggle_param_expand(app.code_editor, calc_r);
            req(caret_only && got_m && std::string_view(pm1.name_utf8) == "按钮" && msg_upd && calc_upd &&
                algui_code_editor_visible_row_count(app.code_editor) == vis0,
                "调用参数仅当前行显示 +、展开编辑同步父语句并收缩还原");

            // 多层嵌套中缀/函数 + JSON 字面量递归展开编辑回写 + 编译往返
            int32_t el = 0;
            algui_code_editor_load_source(app.code_editor,
                ".版本 2\n\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 值1, 整数型\n.局部变量 结果, 整数型\n.局部变量 数据, JSON\n"
                "结果 ＝ (值1 ＋ 2) × 3\n"
                "数据 ＝ { \"id\": 1, \"user\": { \"name\": \"Alice\" }, \"tags\": [10, 20] }\n返回 (0)\n", &el);
            const int32_t mul_r = find_editor_stmt_row(app.code_editor, "结果 ＝ (值1");
            const int32_t jr = find_editor_stmt_row(app.code_editor, "数据 ＝ {");
            const int32_t p0[1] = {0}, p00[2] = {0, 0}, p_u[1] = {1}, p_n[2] = {1, 0};
            algui_code_editor_set_param_expanded(app.code_editor, mul_r, 1);
            algui_code_editor_set_param_path_expanded(app.code_editor, mul_r, p0, 1, 1);
            algui_code_editor_focus_param_path_cell(app.code_editor, mul_r, p00, 2, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, "100", -1);
            algui_code_editor_focus_cell(app.code_editor, mul_r, 0, 0);
            algui_code_editor_set_param_expanded(app.code_editor, jr, 1);
            algui_code_editor_set_param_path_expanded(app.code_editor, jr, p_u, 1, 1);
            algui_code_editor_focus_param_path_cell(app.code_editor, jr, p_n, 2, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, "\"Bob\"", -1);
            algui_code_editor_focus_cell(app.code_editor, jr, 0, 0);
            core::IdeProjectDoc cdoc; core::CodeCommitResult ccr;
            core::create_new_project(core::ProjectTemplateKind::WinConsole, "展开编译", current_core_meta(app), cdoc);
            const std::string exp_s = export_code_editor_source_utf8(app.code_editor);
            req(std::string_view(algui_code_editor_cell_text(app.code_editor, mul_r, 0)) == "结果 ＝ (100 ＋ 2) × 3" &&
                std::string_view(algui_code_editor_cell_text(app.code_editor, jr, 0)).find("\"name\": \"Bob\"") != std::string_view::npos &&
                core::commit_assembly_source(cdoc.raw, 0, exp_s, app.sdk_meta, ccr) && ccr.ok,
                "嵌套括号表达式与 JSON 表格展开回写后可直接编译");

            if (!ctx.saved_src.empty()) {
                algui_code_editor_load_source(app.code_editor, ctx.saved_src.c_str(), &el);
                algui_code_editor_set_row_flags(app.code_editor, 9, ALGUI_CODE_ROW_BREAKPOINT);
                algui_code_editor_set_row_flags(app.code_editor, 10, ALGUI_CODE_ROW_EXEC);
                algui_code_editor_set_row_flags(app.code_editor, 15, ALGUI_CODE_ROW_BOOKMARK);
            }
        }
    }

    // 窗口级快捷键（非编辑器焦点生效、C0 文本通道隔离、IME 组字跳过与恢复）
    {
        select_doc_tab(app, 1);
        if (app.prog_tree) alg_widget_set_focus(app.prog_tree);
        const bool w0 = app.dock_work_visible;
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        const bool w1 = app.dock_work_visible == !w0;
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        alg_window_inject_text_ex(app.window, "\x06", 0, 1, 0);
        const bool c0_iso = alg_engine_window_count(app.engine) == 1;

        algui_code_editor_focus_cell(app.code_editor, 8, 0, 1);
        alg_window_inject_ime_start(app.window, 0);
        alg_window_inject_ime_composition(app.window, "zhong", 5, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        const bool ime_skip = app.dock_work_visible == w0;
        alg_window_inject_ime_cancel(app.window);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        const bool ime_res = app.dock_work_visible == !w0;
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '1', 0, 0, 1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
        req(w1 && c0_iso && ime_skip && ime_res, "窗口级快捷键非编辑器生效、C0 隔离与 IME 组字跳过");
    }

    // 点击缩进区格式化并保持光标闪烁、运算符补全 `小于`->`＜`、页签关闭防重与 3 层参数嵌套
    {
        const std::string saved10 = export_code_editor_source_utf8(app.code_editor);
        int32_t el = 0;
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 窗口程序集_启动窗口\n.子程序 __启动窗口_创建完毕\n.局部变量 索引, 整数型\n"
            ".如果 (真)\n    索引 ＝ 1\n    索引 ＝ 2\n.否则\n.如果结束\n"
            "加入成员 (信息框 (到文本 (索引), 0, \"标题\"), 活动任务队列, \"测试\")\n返回 ()\n", &el);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const int32_t r1 = find_editor_row(app.code_editor, "索引 ＝ 1");
        const int32_t r2 = find_editor_row(app.code_editor, "索引 ＝ 2");
        algui_code_editor_focus_cell(app.code_editor, r2, 0, 1);
        alg_rect cr2{}; algui_code_editor_caret_rect(app.code_editor, &cr2);
        algui_code_editor_focus_cell(app.code_editor, r1, 0, 1);
        algui_code_editor_set_active_text(app.code_editor, "索引＝9");
        const float ix = std::max(alg_widget_get_bounds(app.code_editor).x + 76.0f, cr2.x - 14.0f);
        alg_window_inject_mouse(app.window, 1, ix, cr2.y + cr2.h * 0.5f);
        alg_window_inject_mouse(app.window, 2, ix, cr2.y + cr2.h * 0.5f);
        alg_widget inp = alg_window_focused_widget(app.window);
        int32_t toggles = 0, pv = inp ? algui_edit_box_caret_visible(inp) : -1;
        for (int i = 0; i < 80; ++i) {
            alg_window_inject_tick(app.window, 16.0f);
            const int32_t cv = inp ? algui_edit_box_caret_visible(inp) : -1;
            if (cv != pv) { ++toggles; pv = cv; }
        }
        const bool blink_ok = std::string_view(algui_code_editor_cell_text(app.code_editor, r1, 0)) == "索引 ＝ 9" && toggles >= 2;
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);

        // 运算符 `小于` -> `＜`
        const int32_t rop = algui_code_editor_row_count(app.code_editor) - 1;
        algui_code_editor_focus_cell(app.code_editor, rop, 0, 1);
        algui_code_editor_set_active_text(app.code_editor, "索引 小于 9");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool op_ok = std::string_view(algui_code_editor_cell_text(app.code_editor, rop, 0)) == "索引 ＜ 9";

        // 3 层嵌套参数编辑与第 2 层折叠裁剪第 3 层
        const int32_t r_deep = find_editor_stmt_row(app.code_editor, "到文本 (索引)");
        const int32_t p0[1] = {0}, p00[2] = {0, 0}, p000[3] = {0, 0, 0};
        algui_code_editor_set_param_expanded(app.code_editor, r_deep, 1);
        algui_code_editor_set_param_path_expanded(app.code_editor, r_deep, p0, 1, 1);
        algui_code_editor_set_param_path_expanded(app.code_editor, r_deep, p00, 2, 1);
        algui_code_editor_focus_param_path_cell(app.code_editor, r_deep, p000, 3, 1);
        algui_code_editor_set_active_text(app.code_editor, "索引+1");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        algui_code_editor_set_param_path_expanded(app.code_editor, r_deep, p0, 1, 0);
        req(blink_ok && op_ok &&
            std::string_view(algui_code_editor_cell_text(app.code_editor, r_deep, 0)).find("到文本 (索引 ＋ 1)") != std::string_view::npos &&
            algui_code_editor_is_param_path_expanded(app.code_editor, r_deep, p00, 2) == 0,
            "缩进区点击格式化+光标闪烁、运算符规整与 3 层嵌套参数编辑");

        algui_code_editor_load_source(app.code_editor, saved10.c_str(), &el);
    }

    // 行号拖选/Ctrl 多区间/双击选流控块/完整块复制粘贴撤销/部分选区不偷体行/中文双击选词/程序集头删除保护
    {
        const std::string saved11 = export_code_editor_source_utf8(app.code_editor);
        int32_t el = 0;
        const char* ssrc =
            ".版本 2\n.程序集 选区测\n\n.子程序 测\n.局部变量 索引, 整数型\n\n"
            "索引 ＝ 1\n.如果 (索引 ＞ 0)\n    索引 ＝ 2\n.否则\n    索引 ＝ 3\n.如果结束\n索引 ＝ 4\n索引 ＝ 5\n";
        algui_code_editor_load_source(app.code_editor, ssrc, &el);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const int32_t r1 = find_editor_row(app.code_editor, "索引 ＝ 1");
        const int32_t rif = find_editor_row(app.code_editor, "如果 (索引 ＞ 0)");
        const int32_t r4 = find_editor_row(app.code_editor, "索引 ＝ 4");
        const int32_t r5 = find_editor_row(app.code_editor, "索引 ＝ 5");
        auto row_y = [&](int32_t r) {
            algui_code_editor_focus_cell(app.code_editor, r, 0, 0);
            alg_rect cr{}; algui_code_editor_caret_rect(app.code_editor, &cr);
            return cr.y + cr.h * 0.5f;
        };
        const alg_rect eb = alg_widget_get_bounds(app.code_editor);
        const float x_num = eb.x + 32.0f;
        const float y1 = row_y(r1), yif = row_y(rif), y5 = row_y(r5);

        // 双击流控块行号选中整块并复制（包含隐藏 .否则/.如果结束）
        alg_window_inject_double_click(app.window, x_num, yif);
        const bool blk_sel = algui_code_editor_selected_row_count(app.code_editor) == 3;
        algui_code_editor_copy_selection(app.code_editor);
        // Ctrl 多区间删 r1/r5 并单步撤销；部分选区 r1..rif 复制不偷体行；.程序集 顶栏删除保护
        const std::string pre_del = export_code_editor_source_utf8(app.code_editor);
        alg_window_inject_mouse(app.window, 1, x_num, y1); alg_window_inject_mouse(app.window, 2, x_num, y1);
        alg_window_inject_mouse_ex(app.window, 1, x_num, y5, 0, 1, 0); alg_window_inject_mouse_ex(app.window, 2, x_num, y5, 0, 1, 0);
        const bool del_m = algui_code_editor_delete_selection(app.code_editor) == 1 &&
                           export_code_editor_source_utf8(app.code_editor).find("索引 ＝ 4") != std::string::npos &&
                           algui_code_editor_undo(app.code_editor) == 1 &&
                           export_code_editor_source_utf8(app.code_editor) == pre_del;
        alg_window_inject_mouse(app.window, 1, x_num, y1);
        alg_window_inject_mouse(app.window, 0, x_num, yif);
        alg_window_inject_mouse(app.window, 2, x_num, yif);
        algui_code_editor_copy_selection(app.code_editor);
        char cbuf[512]{};
        const int32_t cn = alg_clipboard_get_text(app.window, cbuf, sizeof(cbuf));
        const std::string part(cbuf, cn > 0 ? cn : 0);
        const float y0 = row_y(0);
        alg_window_inject_mouse(app.window, 1, x_num, y0); alg_window_inject_mouse(app.window, 2, x_num, y0);
        const bool asm_prot = algui_code_editor_delete_selection(app.code_editor) == 0;
        req(blk_sel && del_m && part.find("索引 ＝ 2") == std::string::npos && asm_prot,
            "流控块双击选区、多区间删撤、部分复制不偷体行与程序集顶栏保护");

        algui_code_editor_load_source(app.code_editor, saved11.c_str(), &el);
        algui_code_editor_set_row_flags(app.code_editor, 9, ALGUI_CODE_ROW_BREAKPOINT);
        algui_code_editor_set_row_flags(app.code_editor, 10, ALGUI_CODE_ROW_EXEC);
        algui_code_editor_set_row_flags(app.code_editor, 15, ALGUI_CODE_ROW_BOOKMARK);
    }

    // 悬停 QuickInfo 命中与空白区拒绝 + `平台正整数型` 实时撑宽 + `sys_config_colors` 预览取消回滚
    {
        algui_code_editor_scroll_to_row(app.code_editor, 0);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const alg_rect eb = alg_widget_get_bounds(app.code_editor);
        size_t pos = 0;
        const int32_t r = find_editor_stmt_row(app.code_editor, "计算校验值", &pos);
        algui_code_hover_info hi{}, hg{};
        bool hit = false;
        if (r >= 0) {
            algui_code_editor_focus_cell(app.code_editor, r, 0, 0);
            alg_rect cr{}; algui_code_editor_caret_rect(app.code_editor, &cr);
            for (float px = eb.x + 60.0f; px < eb.x + eb.w - 12.0f; px += 4.0f) {
                if (algui_code_editor_hit_test(app.code_editor, px, cr.y + cr.h * 0.5f, &hi) &&
                    hi.row == r && !hi.on_heading && hi.byte_offset >= static_cast<int32_t>(pos)) { hit = true; break; }
            }
        }
        req(hit && show_code_editor_hover_tip(app, app.code_editor, hi) &&
            app.hover_tip.current().title == "计算校验值" &&
            algui_code_editor_hit_test(app.code_editor, eb.x + 12.0f, eb.y + 80.0f, &hg) == 0,
            "悬停 QuickInfo 命中语句符号且装订栏不误触发");
        app.hover_tip.hide();

        const auto orig_es = app.editor_settings;
        app.editor_settings.profiles.push_back({"测配色", "classic_dark", {}, {"", 23, 2}});
        app.editor_settings.color_scheme = "custom:测配色";
        apply_code_editor_settings(app);
        const auto page = app.active_code_editor();
        const auto bg0 = alg_widget_style_color(page, ALG_STYLE_BACKGROUND, {}, ALG_STATE_NORMAL);
        bool zd = false;
        auto sc = open_dialog_by_name(app, "sys_config_colors", false, &zd);
        bool prev_ok = false;
        if (sc && zd) {
            algui_number_box_set(sc->find("sc_image_opacity"), 31);
            const auto first_row = alg_widget_child_at(sc->find("sc_color_grid"), 0);
            const auto bg_edit = alg_widget_child_at(alg_widget_child_at(first_row, 0), 2);
            alg_widget_set_focus(bg_edit);
            algui_edit_box_select_all(bg_edit);
            alg_window_inject_text(sc->win, "#123456");
            prev_ok = alg_widget_style_number(page, ALGUI_CODE_IMAGE_OPACITY, -1, ALG_STATE_NORMAL) == 31 &&
                      alg_widget_style_color(page, ALG_STYLE_BACKGROUND, {}, ALG_STATE_NORMAL).r == 0x12;
        }
        sc.reset();
        const auto bg1 = alg_widget_style_color(page, ALG_STYLE_BACKGROUND, {}, ALG_STATE_NORMAL);
        req(prev_ok && alg_widget_style_number(page, ALGUI_CODE_IMAGE_OPACITY, -1, ALG_STATE_NORMAL) == 23 &&
            bg1.r == bg0.r && bg1.b == bg0.b,
            "语法配色/背景透明度实时预览且取消对话框自动回滚");
        app.editor_settings = orig_es;
        apply_code_editor_settings(app);
    }

    // 标题栏主题切换器：<=2 主题使用日夜开关，>2 主题自动升级为 Motion180 #030 蠕虫分段切换条
    {
        const auto orig_es = app.editor_settings;
        const bool orig_lt = app.light_theme;

        app.editor_settings.profiles.clear();
        app.editor_settings.color_scheme = "classic_dark";
        app.light_theme = false;
        apply_ide_theme(app);
        const bool two_state_ok = app.theme_switch != 0 && app.theme_worm != 0 &&
            alg_widget_is_visible(app.theme_switch) != 0 &&
            alg_widget_is_visible(app.theme_worm) == 0;

        core::IdeCodeProfile p_dark;
        p_dark.name = "霓虹暗";
        p_dark.base = "classic_dark";
        p_dark.colors.background = "#1A1025";
        p_dark.colors.keyword = "#FF79C6";
        core::IdeCodeProfile p_light;
        p_light.name = "樱花亮";
        p_light.base = "classic_light";
        p_light.colors.background = "#FFF5F8";
        p_light.colors.keyword = "#DB2777";
        p_light.backdrop.path = "dummy_anim.gif";
        app.editor_settings.profiles = {p_dark, p_light};
        apply_ide_theme(app);
        alg_window_render_to_png(app.window, nullptr, 0, 0);

        const bool upgraded_ok = alg_widget_is_visible(app.theme_worm) != 0 &&
            alg_widget_is_visible(app.theme_switch) == 0;
        const alg_rect wb = alg_widget_get_bounds(app.theme_worm);
        const float seg_w = (wb.w - 4.0f) / 4.0f;

        // 点击第 3 段（霓虹暗）
        const float x_dark = wb.x + 2.0f + seg_w * 2.5f;
        const float cy = wb.y + wb.h * 0.5f;
        alg_window_inject_mouse(app.window, 1, x_dark, cy);
        alg_window_inject_mouse(app.window, 2, x_dark, cy);
        alg_window_inject_tick(app.window, 180.0f);
        const auto ed = app.active_code_editor();
        const auto bg_dark = alg_widget_style_color(ed, ALG_STYLE_BACKGROUND, {}, ALG_STATE_NORMAL);
        const bool picked_dark = (app.editor_settings.color_scheme == "custom:霓虹暗") &&
            (!app.light_theme) && (bg_dark.r == 0x1A && bg_dark.g == 0x10 && bg_dark.b == 0x25);

        // 点击第 4 段（樱花亮）
        const float x_light = wb.x + 2.0f + seg_w * 3.5f;
        alg_window_inject_mouse(app.window, 1, x_light, cy);
        alg_window_inject_mouse(app.window, 2, x_light, cy);
        alg_window_inject_tick(app.window, 180.0f);
        const auto bg_light = alg_widget_style_color(ed, ALG_STYLE_BACKGROUND, {}, ALG_STATE_NORMAL);
        const bool picked_light = (app.editor_settings.color_scheme == "custom:樱花亮") &&
            (app.light_theme) && (bg_light.r == 0xFF && bg_light.g == 0xF5 && bg_light.b == 0xF8);

        // 清空自定义配色后自动退回 2 态日夜切换开关
        app.editor_settings = orig_es;
        app.light_theme = orig_lt;
        apply_ide_theme(app);
        const bool reverted_ok = alg_widget_is_visible(app.theme_switch) != 0 &&
            alg_widget_is_visible(app.theme_worm) == 0;

        req(two_state_ok && upgraded_ok && picked_dark && picked_light && reverted_ok,
            "标题栏主题切换器按主题数自动在日夜开关与 Motion180 蠕虫分段条之间切换");
    }
}

} // namespace easycore_ide::selftest_detail
