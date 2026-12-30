#include <algui/algui_desktop.h>
#include "../algui/extras/shared/window_services.h"
#include <cmath>
#include "ide_selftest_common.hpp"
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide::selftest_detail {

void run_selftest_editor_ux(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;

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

            // 展开参数悬停按当前参数索引取值，不同时显示旧签名卡
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 1, 1);
            algui_code_active_param_info ap{}; ap.struct_size = sizeof(ap);
            const bool ap_ok = algui_code_editor_active_param_info(app.code_editor, &ap) == 1 &&
                               ap.row == msg_r && ap.param_index == 1 &&
                               std::string_view(ap.callee_utf8) == "信息框" &&
                               std::string_view(ap.meta.name_utf8) == "按钮";
            alg_rect p_caret{};
            const bool got_pc = algui_code_editor_caret_rect(app.code_editor, &p_caret) != 0;
            algui_code_hover_info expanded{};
            expanded.struct_size = sizeof(expanded);
            expanded.active = 1; expanded.on_heading = 2; expanded.row = msg_r;
            expanded.column = ap.param_index; expanded.anchor_rect = p_caret;
            std::snprintf(expanded.heading_utf8, sizeof(expanded.heading_utf8), "%s", ap.callee_utf8);
            const bool hover_ok = got_pc && !app.sig_help.is_visible() &&
                show_code_editor_hover_tip(app, app.code_editor, expanded);
            const auto* param_view = hover_ok ? static_cast<const HintTableState*>(alg_widget_user_data(app.hint_table_overlay)) : nullptr;
            const bool param_hover = param_view && !param_view->rows.empty() &&
                std::any_of(param_view->doc.segs.front().rows.begin(),param_view->doc.segs.front().rows.end(),
                    [&](const auto& rr){return !rr.cells.empty() && rr.cells.front().text == ap.meta.name_utf8;});
            hint_table_overlay_hide(app);
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 2, 1);
            algui_code_param_meta hm{};
            hm.struct_size = sizeof(hm);
            algui_code_editor_get_param_item(app.code_editor, msg_r, 2, &hm, nullptr, 0);
            const bool hint_param_ok = show_context_help_at_cell(app, app.code_editor, msg_r, 0, 0, false) &&
                                       app.hint_raw_text.find("参数名称为") != std::string::npos &&
                                       app.hint_raw_text.find(hm.name_utf8) != std::string::npos &&
                                       app.hint_raw_text.find("所处语句") != std::string::npos &&
                                       app.hint_raw_text.find("当前参数") == std::string::npos &&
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
                                   ap_ok && param_hover && hint_param_ok;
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
                "默认经典简单展开、可切智能参数表格、参数点击与悬停联动且无重复签名卡");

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

            // 展开参数扩展属性：单参数多条属性进入参数表并动态增加 属性名/属性值 列
            {
                const std::string saved_attr = export_code_editor_source_utf8(app.code_editor);
                int32_t el = 0;
                algui_code_editor_load_source(app.code_editor,
                    ".版本 2\n.程序集 测\n\n.子程序 查商品, JSON\n"
                    "    .属性 异步, 真\n    .属性 可错误, 真\n"
                    ".参数 id, 整数型, 参考\n    .属性 路径参数, id\n    .属性 请求头, X-Id\n"
                    ".参数 名称, 文本型, 可空\n    .属性 路径参数, name\n    .属性 请求头, X-Name\n"
                    ".参数 标签, 文本型, 数组\n    .属性 请求头, X-Tag\n"
                    "返回 ({})\n\n.子程序 程序集1\n.局部变量 x, JSON\n"
                    "x ＝ 查商品 (1, \"甲\", \"乙\")\n", &el);
                const int32_t ar = find_editor_stmt_row(app.code_editor, "x ＝ 查商品");
                algui_code_editor_toggle_param_expand(app.code_editor, ar);
                auto check_param_hint = [&](int32_t pidx, const char* flag_col) -> bool {
                    algui_code_editor_focus_param_cell(app.code_editor, ar, pidx, 1);
                    algui_code_active_param_info aap{}; aap.struct_size = sizeof(aap);
                    const bool ap_ok = algui_code_editor_active_param_info(app.code_editor, &aap) == 1;
                    const bool h_ok = show_context_help_at_cell(app, app.code_editor, ar, 0, 0, false) &&
                                      !app.hint_doc.segs.empty() &&
                                      !app.hint_doc.segs[0].rows.empty() &&
                                      app.hint_doc.segs[0].rows[0].cells.size() == 7 &&
                                      app.hint_doc.segs[0].rows[0].cells[3].text == flag_col &&
                                      app.hint_doc.segs[0].rows[0].cells[4].text == "属性名" &&
                                      app.hint_doc.segs[0].rows[0].cells[5].text == "属性值" &&
                                      app.hint_doc.segs[0].rows.size() >= 2 &&
                                      app.hint_doc.segs[0].rows[1].cells[3].text == "✓" &&
                                      app.hint_doc.segs[0].rows[1].cells[4].text == aap.meta.attrs[0].name_utf8 &&
                                      app.hint_doc.segs[0].rows[1].cells[5].text == aap.meta.attrs[0].value_utf8;
                    return ap_ok && h_ok;
                };
                const bool ah_ok = check_param_hint(0, "参考") && check_param_hint(1, "可空") &&
                                   check_param_hint(2, "数组");
                req(ah_ok, "展开参数提示绘制扩展属性名/属性值与多条属性续行");
                algui_code_editor_load_source(app.code_editor, saved_attr.c_str(), &el);
            }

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
        const bool shown = hit && show_code_editor_hover_tip(app, app.code_editor, hi);
        const auto tip = app.hint_table_overlay;
        auto* view = tip ? static_cast<HintTableState*>(alg_widget_user_data(tip)) : nullptr;
        const auto box = tip ? alg_widget_get_bounds(tip) : alg_rect{};
        const bool fitted = shown && view && view->laid_out && box.w > 0 && box.h > 0 &&
            !view->rows.empty() && !view->doc.empty() && std::any_of(view->doc.segs.front().rows.begin(),view->doc.segs.front().rows.end(),
                [](const auto& rr){return !rr.cells.empty() && rr.cells.front().text=="计算校验值";});
        req(fitted && algui_code_editor_hit_test(app.code_editor, eb.x + 12.0f, eb.y + 80.0f, &hg) == 0,
            "悬停 QuickInfo 首帧前完成布局且装订栏不误触发");
        if (fitted) {
            int params = 0;
            for (const auto& row : view->rows) {
                const auto& text = view->doc.segs.front().rows[row.row];
                if (text.kind != 2 || (view->attribute_grid ? (text.cells.back().text.empty() || row.seg==0) : text.cells[2].text.empty())) continue;
                ++params;
                for (const auto& c : row.cells) {
                    const auto natural = alg_window_measure_text(app.window, tip, text.cells[c.col].text.c_str(), 16384.f);
                    req(natural.w <= c.w + 1.f, "悬停三参数示例不逐字折行");
                }
            }
            req(params == 3, "三个带注释参数全部可见");
        }
        if (const auto path = ec::platform::env_get("EASY_HOVER_PNG"); !path.empty() && fitted)
            alg_window_render_to_png(app.window, path.c_str(), 0, 0);
        hint_table_overlay_hide(app);
        req(!hint_table_overlay_visible(app), "悬停立即隐藏");

        // 从同一份实时声明解析各类符号；用后建兄弟控件覆盖原浮层位置，验证重新置顶。
        {
            const auto dump = ec::platform::env_get("EASY_HOVER_CASES");
            const auto root = alg_window_root(app.window);
            const alg_rect fixture{220,65,870,620};
            const auto late = alg_widget_create_ex(root,ALGUI_CLASS_CODE_EDITOR,&fixture);
            req(late != 0, "新建代码编辑器进入根层级");
            const char* source =
                ".版本 2\n.程序集 用户服务\n"
                ".程序集变量 当前用户, 用户资料, , , 当前登录的用户\n"
                ".全局变量 服务地址, 文本型, 公开, , 接口根地址\n"
                ".常量 重试上限, 3, 公开, 请求失败后允许重试的次数\n"
                ".资源文件 资源_头像, , , 默认用户头像\n"
                ".数据类型 用户资料, 公开, 用户基本资料\n.成员 编号, 整数型, , , 用户唯一标识\n"
                ".成员 昵称, 文本型, , , 界面显示名称\n.成员 标签, 文本型, , 0, 用户标签\n"
                ".DLL命令 取窗口标题, 整数型, , 返回复制的字符数\n.DLL库 user32.dll\n.DLL入口 GetWindowTextW\n"
                ".DLL参数 窗口句柄, 平台整数型, , , 目标窗口\n.DLL参数 缓冲区, 字节集, 参考, , 接收标题\n.DLL参数 容量, 整数型, , , 最大字符数\n"
                ".子程序 普通查询, 整数型, 公开, 不含自定义属性\n.参数 编号, 整数型, 参考 可空, 用户编号\n"
                ".子程序 命令有属性, 整数型, , 查询\n.属性 GET, /users\n.参数 数量, 整数型, , 返回数量\n"
                ".子程序 参数有属性, 整数型, , 查询\n.参数 页码, 整数型, , 当前页\n.属性 最小值, 1\n"
                ".子程序 获取用户详情, 用户资料, 公开, 按编号查询用户资料\n.属性 异步, 真\n.属性 可错误, 真\n.属性 GET, /users/:uid\n"
                ".参数 uid, 整数型, 参考, 用户唯一标识\n.属性 路径参数, uid\n.属性 最小值, 1\n"
                ".参数 令牌, 文本型, 可空, 身份验证凭据\n.属性 请求头, Authorization\n.属性 前缀, Bearer\n"
                ".参数 标签, 文本型, 参考 可空 数组, 筛选标签\n.属性 查询参数, tags\n.属性 分隔符, 竖线\n"
                ".局部变量 缓存时间, 整数型, , , 用户资料缓存有效期\n.属性 单位, 秒\n.属性 默认值, 300\n";
            if (late) {
                int32_t error_line = 0;
                algui_code_editor_load_source(late, source, &error_line);
                alg_widget_set_visible(late,1);
            }
            auto capture = [&](const char* id, const char* expr, const char* match) {
                core::HoverTipRequest q;
                q.sdk = &app.sdk_meta; q.live_active_source = source; q.live_active_sub = "获取用户详情";
                q.compact_table = true; q.line_utf8 = expr; q.hover_byte = *expr == '#' ? 1 : 0;
                auto res = core::resolve_ide_hover_tip(q);
                if (res.table_doc.empty() || !res.active) { std::fprintf(stderr,"missing hover: %s\n", id); return false; }
                if (std::string_view(id)=="local") {
                    const auto probe=[&](float x,float y) {
                        hint_table_overlay_show(app,{},res.table_doc,{x,y,0,0},res.kind_tag,80);
                        const auto r=alg_widget_get_bounds(app.hint_table_overlay);
                        hint_table_overlay_hide(app);
                        return r;
                    };
                    const auto origin=algui_dock_client_to_screen(app.window,{0,0});
                    const float scale=alg_window_dpi_scale(app.window);
                    alg_monitor_info screens[16]{};
                    const int count=std::min(16,alg_window_monitors(app.window,screens,16));
                    for(int i=0;i<count && scale>0;++i) {
                        const auto& area=screens[i].work_area;
                        const float px=(origin.x+260)*scale,py=(origin.y+450)*scale;
                        if (px<area.x || px>=area.x+area.w || py<area.y || py>=area.y+area.h) continue;
                        const float bottom=std::floor((area.y+area.h)/scale-origin.y)-12;
                        const auto last=probe(260,bottom);
                        req(last.y+last.h==bottom-10,"下方空间不足时悬停翻到上方");
                        if(!dump.empty()) std::fprintf(stderr,"BOTTOM %.0f %.0f\n",bottom,last.y+last.h);
                        break;
                    }
                    const auto p1=probe(260,450),p2=probe(320,490),p3=probe(260,86);
                    req(p1.x==260 && p1.y==468 && p2.x-p1.x==60 && p2.y-p1.y==40 &&
                        p3.x==260 && p3.y==104, "悬停默认在指针下方，跟随停留位置");
                    if (!dump.empty()) std::fprintf(stderr,"ANCHORS %.0f %.0f %.0f %.0f %.0f %.0f\n",p1.x,p1.y,p2.x,p2.y,p3.x,p3.y);
                }
                const bool trace=std::string_view(id)=="trace" || std::string_view(id)=="crossPanel";
                hint_table_overlay_show(app,{},res.table_doc,trace ? alg_rect{8,240,0,0} : alg_rect{260,580,0,0},res.kind_tag,80);
                const auto w = app.hint_table_overlay;
                auto* live = static_cast<const HintTableState*>(alg_widget_user_data(w));
                if (!live || live->rows.empty()) return false;
                std::string visible;
                for (const auto& lr : live->rows) for (const auto& c : lr.cells)
                    visible += live->doc.segs.front().rows[lr.row].cells[c.col].text + " ";
                const auto box = alg_widget_get_bounds(w);
                const std::string_view scenario(id);
                const bool sdk_case = scenario=="sdk";
                const bool expect_grid=scenario=="lightSub" || scenario=="sub" || scenario=="param" || scenario=="cmdAttr" || scenario=="argAttr";
                req(live->attribute_grid==expect_grid,"仅自定义属性命令或参数使用 09 网格");
                if (!dump.empty()) std::fprintf(stderr,"STYLE %s %d\n",id,live->attribute_grid?1:0);
                if (std::string_view(id)=="sub") {
                    const auto& g=live->rows;
                    req(g.size()>=12 && g[0].cells.size()==6 && g[4].cells.size()==8 &&
                        g[0].cells[3].x==g[4].cells[5].x && g[0].cells.back().x==g[4].cells.back().x &&
                        g[2].cells.size()==2 && g[6].cells.size()==2 && g[6].cells.front().x==g[4].cells[5].x &&
                        g[5].h>g[6].h && g[6].y+g[6].h<=g[5].y+g[5].h,
                        "悬停双表头 6/8 列，属性续行合并且备注同轴");
                }
                const auto focus_before_close=alg_window_focused_widget(app.window);
                const bool ok = alg_widget_child_at(root,alg_widget_child_count(root)-1)==w &&
                    visible.find(match)!=std::string::npos && (trace ? box.y==258 : (box.y+box.h<580 || box.y>=598 || box.h>566)) &&
                    visible.find("修饰符")==std::string::npos && visible.find("适用")==std::string::npos &&
                    (!sdk_case || (visible.find("0000系统处理")==std::string::npos && visible.find("第五组")!=std::string::npos && visible.find("返回值类型")!=std::string::npos &&
                      !res.table_doc.source_library.empty() && visible.find(res.table_doc.source_library)!=std::string::npos));
                if (!dump.empty()) {
                    std::fprintf(stderr,"CASE %s %.0f %.0f %.0f %.0f %s\n",id,box.x,box.y,box.w,box.h,visible.c_str());
                    const auto target=live->detached ? live->detached : app.window;
                    std::fprintf(stderr,"WINDOW %s %d %.3f %.1f %.1f\n",id,live->detached ? 1:0,
                        alg_window_dpi_scale(target),alg_window_client_size(target).w,alg_window_client_size(target).h);
                    alg_window_render_to_png(target,(dump+"/"+id+".png").c_str(),0,0);
                }
#if defined(_WIN32)
                // 全帧导图会掩盖残影。先清除显示时的脏区，再对比关闭时提交的原生重绘范围。
                const auto hwnd=static_cast<HWND>(alg_window_native_handle(app.window));
                const auto popup=live->detached ? static_cast<HWND>(alg_window_native_handle(live->detached)) : nullptr;
                RECT expected{};
                const bool check_dirty=hwnd && !popup && !dump.empty() && (scenario=="error" || trace || scenario=="local");
                const bool reveal=check_dirty && !IsWindowVisible(hwnd);
                if (reveal) ShowWindow(hwnd,SW_SHOWNOACTIVATE);
                if (scenario=="crossPanel") req(!popup && box.x<fixture.x && box.x+box.w>fixture.x,"长提示跨越编辑器左边界");
                if (check_dirty) {
                    UpdateWindow(hwnd);
                    ValidateRect(hwnd,nullptr);
                    alg_widget_invalidate(w);
                    req(GetUpdateRect(hwnd,&expected,FALSE)!=0,"悬停旧区域可提交");
                    ValidateRect(hwnd,nullptr);
                }
#endif
                hint_table_overlay_hide(app);
#if defined(_WIN32)
                if (check_dirty) {
                    RECT actual{};
                    const bool dirty=GetUpdateRect(hwnd,&actual,FALSE)!=0;
                    req(dirty && actual.left<=expected.left && actual.top<=expected.top &&
                        actual.right>=expected.right && actual.bottom>=expected.bottom,"悬停隐藏重画整个旧区域");
                    if (!dump.empty()) std::fprintf(stderr,"DIRTY %s %ld,%ld-%ld,%ld => %ld,%ld-%ld,%ld\n",id,
                        expected.left,expected.top,expected.right,expected.bottom,actual.left,actual.top,actual.right,actual.bottom);
                }
                if (reveal) ShowWindow(hwnd,SW_HIDE);
                if (popup) req(!IsWindow(popup),"独立悬停关闭无残窗");
#endif
                return ok && !hint_table_overlay_visible(app) && alg_window_focused_widget(app.window)==focus_before_close;
            };
            req(capture("sub","获取用户详情 ()","分隔符"),"多属性子程序悬停");
            req(capture("param","标签","查询参数"),"多属性参数悬停");
            req(capture("local","缓存时间","默认值"),"多属性变量悬停");
            req(capture("global","服务地址","服务地址"),"全局变量悬停");
            req(capture("assembly","当前用户","当前用户"),"程序集变量悬停");
            req(capture("const","#重试上限","重试上限"),"常量悬停");
            req(capture("resource","#资源_头像","字节集"),"资源悬停");
            req(capture("type","用户资料","昵称"),"数据类型悬停");
            req(capture("dll","取窗口标题 ()","GetWindowTextW"),"DLL 悬停");
            req(capture("sdk","信息框 ()","按钮"),"支持库悬停");
            req(capture("plain","普通查询 ()","用户编号"),"仅有参考可空的普通命令保持原样");
            req(capture("cmdAttr","命令有属性 ()","/users"),"仅命令有属性");
            req(capture("argAttr","参数有属性 ()","最小值"),"仅参数有属性");
            if (app.sdk_meta.find_command("调试输出",false))
                req(capture("trace","调试输出 ()","调试输出"),"调试输出长备注悬停");
            req(capture("crossPanel","返回错误 ()","默认为 -1"),"长备注覆盖侧栏和编辑器");
            req(capture("error","返回错误 ()","返回错误"),"返回错误悬停");
            if (late) alg_widget_destroy(late);
            if (!dump.empty()) {
                const bool saved_theme=app.light_theme;
                app.light_theme=true;
                apply_ide_theme(app);
                req(capture("lightSub","获取用户详情 ()","分隔符"),"浅色属性表");
                req(capture("lightLocal","缓存时间","默认值"),"浅色变量原版");
                req(capture("lightSdk","信息框 ()","按钮"),"浅色独立窗原版");
                app.light_theme=saved_theme;
                apply_ide_theme(app);
            }
        }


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
