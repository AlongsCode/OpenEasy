#include "ide_selftest_common.hpp"
#include "dialogs_ide.h"
#include "ide_ai_panel.hpp"

namespace easycore_ide::selftest_detail {

void run_selftest_editor_flow_and_waves(IdeSelfTestContext& ctx) {
    IdeApp& app = ctx.app;
    auto& req = ctx;
    int32_t err_ln = 0;

    // 变参命令回车追加/退格回收、嵌套变参、固定参保护与参数值实时扩容
    {
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_变参\n.子程序 测\n"
            "输出调试文本 (\"甲\")\n信息框 (\"你好\", 0, \"标题\")\n"
            "信息框 (多项选择 (1, \"A\"), 0, \"嵌套\")\n返回 ()\n", &err_ln);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const int32_t r_dbg = find_editor_stmt_row(app.code_editor, "输出调试文本 (");
        const int32_t r_msg = find_editor_stmt_row(app.code_editor, "信息框 (\"你好\"");
        const int32_t r_nes = find_editor_stmt_row(app.code_editor, "多项选择 (");

        algui_code_editor_set_param_expanded(app.code_editor, r_dbg, 1);
        algui_code_editor_focus_param_cell(app.code_editor, r_dbg, 0, 1);
        alg_widget pinp = alg_window_focused_widget(app.window);
        const float pw0 = pinp ? alg_widget_get_bounds(pinp).w : 0.0f;
        algui_code_editor_set_active_text_ex(app.code_editor, "\"这是一段非常长的参数表达式用于验证展开参数值单元格实时扩容\"", -1);
        const float pw1 = pinp ? alg_widget_get_bounds(pinp).w : 0.0f;

        algui_code_editor_set_active_text_ex(app.code_editor, "\"甲\"", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool add1 = algui_code_editor_param_count(app.code_editor, r_dbg) == 2;
        algui_code_editor_set_active_text_ex(app.code_editor, "\"乙\"", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        const bool shrink = algui_code_editor_param_count(app.code_editor, r_dbg) == 2 &&
                            std::string_view(algui_code_editor_cell_text(app.code_editor, r_dbg, 0)) == "输出调试文本 (\"甲\", \"乙\")";

        const int32_t p_out[1] = {0}, p_in[2] = {0, 1};
        algui_code_editor_set_param_expanded(app.code_editor, r_nes, 1);
        algui_code_editor_set_param_path_expanded(app.code_editor, r_nes, p_out, 1, 1);
        algui_code_editor_focus_param_path_cell(app.code_editor, r_nes, p_in, 2, 1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        algui_code_editor_set_active_text_ex(app.code_editor, "\"B\"", -1);
        alg_widget_set_focus(app.code_editor);
        const bool nest_ok = std::string_view(algui_code_editor_cell_text(app.code_editor, r_nes, 0)) ==
                             "信息框 (多项选择 (1, \"A\", \"B\"), 0, \"嵌套\")";

        algui_code_editor_set_param_expanded(app.code_editor, r_msg, 1);
        algui_code_editor_focus_param_cell(app.code_editor, r_msg, 3, 1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        req(pw1 > pw0 + 140.0f && pw1 > 360.0f && add1 && shrink && nest_ok &&
            algui_code_editor_param_count(app.code_editor, r_msg) == 4,
            "参数值实时扩容、变参/嵌套变参回车追加退格回收与固定参保护");
    }

    // `.判断开始` 视图/源码对齐 + 流控头尾实时互转/清空脱壳/删除语义(MFC 对齐)
    {
        auto exp_s = [&]() { return export_code_editor_source_utf8(app.code_editor); };
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_判断\n.子程序 测\n.参数 数值, 整数型\n"
            ".判断开始 (数值 ≥ 100)\n    返回 (1)\n.判断 (数值 > 0)\n    返回 (2)\n.默认\n    返回 (0)\n.判断结束\n\n", &err_ln);
        const int32_t r_sw1 = find_editor_stmt_row(app.code_editor, "数值 ≥ 100");
        const bool disp_ok = r_sw1 >= 0 && std::string_view(algui_code_editor_cell_text(app.code_editor, r_sw1, 0)) == "判断 (数值 ≥ 100)" &&
                             exp_s().find(".判断开始 (数值 ≥ 100)") != std::string::npos;
        const int32_t r_tail = algui_code_editor_row_count(app.code_editor) - 1;
        algui_code_editor_focus_cell(app.code_editor, r_tail, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "判断", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        // 1) 在 .默认 首行（r_tail + 2）输入「判断 (数值 = 5)」回车 -> 插入同级 .判断 分支到 .默认 之前（对齐原版 e.exe）
        algui_code_editor_focus_cell(app.code_editor, r_tail + 2, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "判断 (数值 = 5)", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const std::string exp_sw1 = exp_s();
        const size_t p_s1 = exp_sw1.find(".判断开始 ()");
        const size_t p_b2 = exp_sw1.find(".判断 (数值 ＝ 5)", p_s1);
        const size_t p_df = exp_sw1.find(".默认", p_s1);
        const bool sibling_before_default =
            p_s1 != std::string::npos && p_b2 != std::string::npos && p_df != std::string::npos &&
            p_s1 < p_b2 && p_b2 < p_df && exp_sw1.find(".判断开始 (数值 ＝ 5)") == std::string::npos;

        // 2) 在新顺延的 .默认 首行（r_tail + 4）输入裸「判断」回车 -> 追加同级 .判断 () 且光标落入括号内
        algui_code_editor_focus_cell(app.code_editor, r_tail + 4, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "判断", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const std::string exp_sw2 = exp_s();
        const bool bare_sibling_ok =
            exp_sw2.find(".判断 ()") != std::string::npos &&
            exp_sw2.find(".判断 ()") < exp_sw2.find(".默认", p_s1);

        // 3) 在分支 1 块体内部（r_tail + 1）输入「判断 (数值 = 9)」回车 -> 嵌套新的 .判断开始 块（对齐原版 e.exe）
        algui_code_editor_focus_cell(app.code_editor, r_tail + 1, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "判断 (数值 = 9)", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const std::string exp_sw3 = exp_s();
        const bool inner_nest_ok = exp_sw3.find(".判断开始 (数值 ＝ 9)") != std::string::npos;

        // 4) 条件判断块：.条件默认 首行输入「条件判断 (WIN)」追加同级分支 + 右键插入判断分支生成 .条件判断 () + 失焦展开
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_条件\n.子程序 测\n"
            ".条件判断开始 (WIN 且 x64)\n    输出调试文本 (\"x64\")\n.条件默认\n    \n.条件判断结束\n", &err_ln);
        int32_t cf_first = -1, cf_else = -1, cf_last = -1;
        const bool has_cf = algui_code_editor_flow_range(app.code_editor, 0, &cf_first, &cf_else, &cf_last) != 0 &&
                            cf_else >= 0;
        if (has_cf) {
            algui_code_editor_focus_cell(app.code_editor, cf_else, 0, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, "条件判断 (WIN)", -1);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        }
        const std::string exp_cf1 = exp_s();
        const size_t pc1 = exp_cf1.find(".条件判断开始 (WIN 且 x64)");
        const size_t pc2 = exp_cf1.find(".条件判断 (WIN)");
        const size_t pcd = exp_cf1.find(".条件默认");
        const bool cond_sibling_ok =
            has_cf && pc1 != std::string::npos && pc2 != std::string::npos && pcd != std::string::npos &&
            pc1 < pc2 && pc2 < pcd && exp_cf1.find(".条件判断开始 (WIN)") == std::string::npos;
        if (has_cf) {
            int32_t cf2_f = -1, cf2_e = -1, cf2_l = -1;
            if (algui_code_editor_flow_range(app.code_editor, 0, &cf2_f, &cf2_e, &cf2_l) != 0 && cf2_e >= 0) {
                algui_code_editor_focus_cell(app.code_editor, cf2_e, 0, 1);
                algui_code_editor_set_active_text_ex(app.code_editor, "条件判断 (Linux)", -1);
                alg_widget_set_focus(app.code_editor); // 失焦提交展开同样插入同级分支
            }
            algui_code_editor_focus_cell(app.code_editor, cf_first, 0, 0);
            algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_INSERT_SWITCH_CASE, 0);
        }
        const std::string exp_cf2 = exp_s();
        const bool cond_blur_and_act_ok =
            exp_cf2.find(".条件判断 (Linux)") != std::string::npos &&
            exp_cf2.find(".条件判断 ()") != std::string::npos &&
            exp_cf2.find(".条件判断 ()") < exp_cf2.find(".条件默认");

        // 5) 非空 .默认 保留：在 .默认 已有语句上方首空行输入「判断 (数值 = 7)」不丢原默认语句
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_保默认\n.子程序 测\n.参数 数值, 整数型\n"
            ".判断开始 (数值 ＝ 1)\n    返回 (1)\n.默认\n    \n    返回 (99)\n.判断结束\n", &err_ln);
        int32_t nf_f = -1, nf_e = -1, nf_l = -1;
        const bool has_nf = algui_code_editor_flow_range(app.code_editor, 0, &nf_f, &nf_e, &nf_l) != 0 && nf_e >= 0;
        if (has_nf) {
            algui_code_editor_focus_cell(app.code_editor, nf_e, 0, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, "判断 (数值 = 7)", -1);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        }
        const std::string exp_nf = exp_s();
        const size_t p_n7 = exp_nf.find(".判断 (数值 ＝ 7)");
        const size_t p_nd = exp_nf.find(".默认");
        const size_t p_n99 = exp_nf.find("返回 (99)");
        const bool preserve_default_ok =
            has_nf && p_n7 != std::string::npos && p_nd != std::string::npos && p_n99 != std::string::npos &&
            p_n7 < p_nd && p_nd < p_n99;

        // 6) 流控头下方非空行行首退格与流控头行尾 Delete 向上合并（对齐原版 JoinStatementRow）
        auto find_exact_stmt_row = [&](std::string_view exact) -> int32_t {
            const int32_t n = algui_code_editor_row_count(app.code_editor);
            for (int32_t r = 0; r < n; ++r) {
                if (algui_code_editor_row_decl_kind(app.code_editor, r) != ALGUI_CODE_DECL_NONE) continue;
                const char* txt = algui_code_editor_cell_text(app.code_editor, r, 0);
                if (txt && std::string_view(txt) == exact) return r;
            }
            return -1;
        };
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_退格合并\n.子程序 测\n"
            ".条件判断开始 (Windows 且 x64)\n    \n.条件判断 (W\n    )\n    \n.条件默认\n    \n.条件判断结束\n", &err_ln);
        const int32_t r_rparen = find_exact_stmt_row(")");
        if (r_rparen >= 0) {
            algui_code_editor_focus_cell(app.code_editor, r_rparen, 0, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, ")", 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        }
        const std::string exp_join1 = exp_s();
        const bool join_bs_ok = r_rparen >= 0 && exp_join1.find(".条件判断 (W)") != std::string::npos &&
                                find_exact_stmt_row(")") < 0;

        // 唯一块体行向 .判断开始 合并时保留「开始」关键字并留出可编辑空体行；流控头行尾按 Delete 同样合并
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_退格合并2\n.子程序 测\n"
            ".判断开始 (W\n    )\n.默认\n    \n.判断结束\n", &err_ln);
        const int32_t r_rp2 = find_exact_stmt_row(")");
        if (r_rp2 >= 0) {
            algui_code_editor_focus_cell(app.code_editor, r_rp2, 0, 1);
            algui_code_editor_set_active_text_ex(app.code_editor, ")", 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        }
        const std::string exp_join2 = exp_s();
        const bool join_keep_start_ok = r_rp2 >= 0 && exp_join2.find(".判断开始 (W)") != std::string::npos &&
                                        find_exact_stmt_row(")") < 0;

        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集_前删合并\n.子程序 测\n"
            ".条件判断开始 (Windows)\n    \n.条件判断 (W\n    )\n    \n.条件默认\n    \n.条件判断结束\n", &err_ln);
        const int32_t r_head_w = find_exact_stmt_row("条件判断 (W");
        if (r_head_w >= 0) {
            algui_code_editor_focus_cell(app.code_editor, r_head_w, 0, 1);
            alg_window_inject_key_ex(app.window, ALG_KEY_DELETE, 0, 0, 0);
        }
        const std::string exp_join3 = exp_s();
        const bool join_del_ok = r_head_w >= 0 && exp_join3.find(".条件判断 (W)") != std::string::npos &&
                                 find_exact_stmt_row(")") < 0;

        req(disp_ok && sibling_before_default && bare_sibling_ok && inner_nest_ok &&
            cond_sibling_ok && cond_blur_and_act_ok && preserve_default_ok,
            ".判断开始/.条件判断开始 默认首行追加同级分支、分支体内嵌套、右键插分支与非空默认保留");
        req(join_bs_ok && join_keep_start_ok && join_del_ok,
            "流控头下方非空行行首退格、保留开始关键字与流控头行尾 Delete 向上合并");

#ifndef ALGUI_USE_SHARED
        // 多分支删 .判断开始 晋升第 2 分支；单分支删 .判断开始 脱壳保留体语句；如果真↔如果 与循环首尾互转
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n.判断开始 (数值 ＝ 1)\n    返回 (1)\n"
            ".判断 (数值 ＝ 2)\n    返回 (2)\n.默认\n    返回 (0)\n.判断结束\n", &err_ln);
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "数值 ＝ 1"), 0, 0);
        algui_code_editor_delete_selection(app.code_editor);
        const bool prom = exp_s().find(".判断开始 (数值 ＝ 2)") != std::string::npos && exp_s().find("返回 (1)") != std::string::npos;
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "数值 ＝ 2"), 0, 0);
        algui_code_editor_delete_selection(app.code_editor);
        const bool unwrap = exp_s().find(".判断开始") == std::string::npos && exp_s().find("返回 (2)") != std::string::npos &&
                            exp_s().find("返回 (0)") != std::string::npos;

        // 清空非空 .如果真 () -> 脱壳保留体语句；如果真 -> 如果 补 .否则 + Ctrl+Z 原子撤销；循环首尾互转
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n输出调试文本 (0)\n.如果真 (甲 ＝ 1)\n    输出调试文本 (1)\n.如果真结束\n", &err_ln);
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "如果真 (甲 ＝ 1)"), 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "如果 (甲 = 1)", -1);
        alg_widget_set_focus(app.code_editor);
        const bool if_conv = exp_s().find(".如果 (甲 ＝ 1)") != std::string::npos && exp_s().find(".否则") != std::string::npos &&
                             algui_code_editor_undo(app.code_editor) == 1 && exp_s().find(".如果真 (甲 ＝ 1)") != std::string::npos;

        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "如果真 (甲 ＝ 1)"), 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "", -1);
        alg_widget_set_focus(app.code_editor);
        const bool clear_unwrap = exp_s().find(".如果真") == std::string::npos && exp_s().find("输出调试文本 (1)") != std::string::npos;

        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n.计次循环首 (10, 甲)\n    输出调试文本 (甲)\n.计次循环尾 ()\n", &err_ln);
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "计次循环首"), 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "判断循环首 (甲 < 10)", -1);
        alg_widget_set_focus(app.code_editor);
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "判断循环首"), 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "循环判断首 (甲 < 10)", -1);
        alg_widget_set_focus(app.code_editor);
        const bool lp_ok = exp_s().find(".循环判断首 ()") != std::string::npos &&
                           exp_s().find(".循环判断尾 (甲 ＜ 10)") != std::string::npos;
        req(prom && unwrap && if_conv && clear_unwrap && lp_ok,
            "MFC 对齐流控删除晋升/脱壳、如果真↔如果互转、清空脱壳与循环首尾互转");
#endif
    }

    // 复选框二次点击/键盘隔离 + decl_insert_with_defaults + 标题行回车插变量/参数 + 全角括号 + Alt+←→/Ctrl+=
    {
        auto exp_s = [&]() { return export_code_editor_source_utf8(app.code_editor); };
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n.局部变量 乙, 整数型\n返回 ()\n", &err_ln);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        int32_t r_loc = -1;
        for (int32_t r = 0; r < algui_code_editor_row_count(app.code_editor); ++r)
            if (algui_code_editor_row_decl_kind(app.code_editor, r) == ALGUI_CODE_DECL_LOCAL) { r_loc = r; break; }
        alg_rect fr{};
        bool cb_ok = false;
        if (r_loc >= 0 && find_editor_cell_rect(app.code_editor, r_loc, 2, fr)) {
            const float fx = fr.x + fr.w * 0.5f, fy = fr.y + fr.h * 0.5f;
            algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
            alg_window_inject_mouse(app.window, 1, fx, fy); alg_window_inject_mouse(app.window, 2, fx, fy);
            const bool c1 = exp_s().find("静态") == std::string::npos;
            alg_window_inject_mouse(app.window, 1, fx, fy); alg_window_inject_mouse(app.window, 2, fx, fy);
            const bool c2 = exp_s().find("静态") != std::string::npos;
            alg_window_inject_key_ex(app.window, ALG_KEY_SPACE, 0, 0, 0);
            const bool sp = exp_s().find("静态") == std::string::npos;
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
            alg_window_inject_text(app.window, "x");
            cb_ok = c1 && c2 && sp && std::string_view(algui_code_editor_cell_text(app.code_editor, r_loc, 0)) == "乙";
        }

        // decl_insert_with_defaults=false 留空 vs 标题行回车新增程序集变量/参数
        const bool saved_def = app.general_settings.decl_insert_with_defaults;
        app.general_settings.decl_insert_with_defaults = false;
        apply_code_editor_settings(app);
        algui_code_editor_focus_cell(app.code_editor, find_editor_stmt_row(app.code_editor, "返回"), 0, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'L', 0, 1, 0);
        const char* blank_a = algui_code_editor_active_text(app.code_editor);
        const bool blank_ok = !blank_a || std::string_view(blank_a).empty();
        app.general_settings.decl_insert_with_defaults = true;
        apply_code_editor_settings(app);
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.程序集变量 旧集, 整数型\n.子程序 测\n.参数 旧参, 整数型\n返回 ()\n", &err_ln);
        algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool asm_ent = algui_code_editor_row_decl_kind(app.code_editor, 1) == ALGUI_CODE_DECL_ASSEMBLY_VAR;
        int32_t sub_r = -1;
        for (int32_t r = 0; r < algui_code_editor_row_count(app.code_editor); ++r)
            if (algui_code_editor_row_decl_kind(app.code_editor, r) == ALGUI_CODE_DECL_SUB) { sub_r = r; break; }
        algui_code_editor_focus_cell(app.code_editor, sub_r, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool sub_ent = algui_code_editor_row_decl_kind(app.code_editor, sub_r + 1) == ALGUI_CODE_DECL_PARAM;
        app.general_settings.decl_insert_with_defaults = saved_def;
        apply_code_editor_settings(app);

        // 全角 （）/【】 配对规整 + Ctrl+Backspace 整词删除 + Alt+←→/Ctrl+= 递归展开
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n    \n信息框 (到文本 (123), 0, \"提示\", )\n", &err_ln);
        const int32_t r_b = find_editor_stmt_row(app.code_editor, "");
        algui_code_editor_focus_cell(app.code_editor, r_b, 0, 1);
        algui_code_editor_set_active_text(app.code_editor, "");
        alg_window_inject_text(app.window, "数组【");
        alg_window_inject_text(app.window, "1");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool fw_ok = std::string_view(algui_code_editor_cell_text(app.code_editor, r_b, 0)) == "数组 [1]";
        algui_code_editor_focus_cell(app.code_editor, r_b, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "alpha beta_word", -1);
        alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 1, 0);
        const bool cbs_ok = std::string_view(algui_code_editor_active_text(app.code_editor)) == "alpha ";
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n信息框 (到文本 (123), 0, \"提示\", )\n返回 ()\n", &err_ln);
        const int32_t r_call = find_editor_stmt_row(app.code_editor, "信息框 (");
        alg_widget_set_focus(app.code_editor);
        algui_code_editor_focus_cell(app.code_editor, r_call, 0, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xBB, 0, 1, 0); // Ctrl+=
        const int32_t ni[1] = {0};
        const bool rec_exp = algui_code_editor_is_param_expanded(app.code_editor, r_call) != 0 &&
                             algui_code_editor_is_param_path_expanded(app.code_editor, r_call, ni, 1) != 0;
        alg_window_inject_key_ex(app.window, ALG_KEY_LEFT, 0, 0, 1);
        req(cb_ok && blank_ok && asm_ent && sub_ent && fw_ok && cbs_ok && rec_exp,
            "复选框二次点击隔离、声明回车插行、全角括号规整、Ctrl+Backspace 与 Ctrl+= 递归展开");
    }

    // Wave B 智能变量推导弹窗/插入撤销 + 非模态查找替换浮条（同行 3 处 + 全部替换原子撤销）
    {
        const auto saved_gen = app.general_settings;
        const auto saved_glb = app.project_doc.raw.program.globals;
        app.general_settings.auto_infer_var_type = true;
        app.general_settings.smart_var_auto_create_silent = false;
        app.general_settings.smart_var_prefix_routing = true;
        app.general_settings.smart_var_strip_prefix = false;

        core::SmartVarCandidate cand;
        cand.name = "g_窗口标题"; cand.inferred_type = "文本型"; cand.inferred_array = true;
        cand.has_inference = true; cand.default_scope = core::SmartVarScope::Global; cand.matched_prefix = "g_";
        bool nv_zd = false;
        auto nv = open_new_variable_dialog(app, cand, false, nullptr, nullptr, &nv_zd);
        const bool nv_ok = nv && nv->win && nv_zd && algui_radio_checked(nv->find("nv_scope_global")) != 0 &&
                           algui_check_box_is_checked(nv->find("nv_array")) != 0 &&
                           nv->find("nv_auto_create_silent") != 0 &&
                           algui_check_box_is_checked(nv->find("nv_auto_create_silent")) == 0;
        nv.reset();

        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n新文本 ＝ \"hi\"\nm_组[1] ＝ 3.14\n返回 ()\n", &err_ln);
        const int32_t rl = find_editor_stmt_row(app.code_editor, "新文本");
        std::vector<core::SmartVarCandidate> cl;
        const bool sv_ok = handle_statement_undefined_vars(app, app.code_editor, rl,
                algui_code_editor_cell_text(app.code_editor, rl, 0), false, &cl) == 1u &&
            apply_smart_var_declaration(app, app.code_editor, rl, cl[0], cl[0].name, cl[0].default_scope, cl[0].inferred_type, cl[0].inferred_array) &&
            export_code_editor_source_utf8(app.code_editor).find(".局部变量 新文本, 文本型") != std::string::npos &&
            algui_code_editor_undo(app.code_editor) == 1 &&
            export_code_editor_source_utf8(app.code_editor).find(".局部变量 新文本") == std::string::npos;

        // 静默自动创建模式（不再弹窗确认，直接按智能推导与前缀归属自动创建并支持撤销）
        app.general_settings.smart_var_auto_create_silent = true;
        const bool saved_suppress = app.suppress_mru_persist;
        app.suppress_mru_persist = false;
        const int32_t rl_silent = find_editor_stmt_row(app.code_editor, "新文本");
        const size_t silent_n1 = handle_statement_undefined_vars(
            app, app.code_editor, rl_silent,
            algui_code_editor_cell_text(app.code_editor, rl_silent, 0), /*interactive=*/true);
        const std::string after_s1 = export_code_editor_source_utf8(app.code_editor);
        const int32_t rm_silent = find_editor_stmt_row(app.code_editor, "m_组");
        const size_t silent_n2 = handle_statement_undefined_vars(
            app, app.code_editor, rm_silent,
            algui_code_editor_cell_text(app.code_editor, rm_silent, 0), /*interactive=*/true);
        const std::string after_s2 = export_code_editor_source_utf8(app.code_editor);
        app.suppress_mru_persist = saved_suppress;
        const bool sv_silent_ok = silent_n1 == 1u && silent_n2 == 1u &&
            !is_smart_var_busy() &&
            after_s1.find(".局部变量 新文本, 文本型") != std::string::npos &&
            after_s2.find(".程序集变量 m_组, 双精度小数型") != std::string::npos &&
            algui_code_editor_undo(app.code_editor) == 1 &&
            export_code_editor_source_utf8(app.code_editor).find(".程序集变量 m_组") == std::string::npos;
        if (!sv_silent_ok) {
            std::printf("[easycore_ide] DIAG silent: n1=%zu n2=%zu busy=%d rm=%d\ns1:\n%s\ns2:\n%s\n",
                        silent_n1, silent_n2, is_smart_var_busy() ? 1 : 0, rm_silent,
                        after_s1.c_str(), after_s2.c_str());
        }

        // 非模态查找替换浮条
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n.局部变量 甲, 整数型\n甲 ＝ 甲 ＋ 甲\n返回 (甲)\n", &err_ln);
        open_ide_find_bar(app, true);
        update_ide_find_bar_query(app, "甲", true);
        const int32_t same_r = find_editor_stmt_row(app.code_editor, "甲 ＝ 甲 ＋ 甲");
        size_t same_cnt = 0;
        for (const auto& m : app.find_bar.matches) if (m.row == same_r && m.col == 0) ++same_cnt;
        if (app.find_bar.replace_edit) alg_widget_set_text(app.find_bar.replace_edit, "乙");
        replace_all_from_find_bar(app);
        const bool rep_ok = export_code_editor_source_utf8(app.code_editor).find("乙 ＝ 乙 ＋ 乙") != std::string::npos &&
                            algui_code_editor_undo(app.code_editor) == 1 &&
                            export_code_editor_source_utf8(app.code_editor).find("甲 ＝ 甲 ＋ 甲") != std::string::npos;
        close_ide_find_bar(app, true);
        app.project_doc.raw.program.globals = saved_glb;
        app.general_settings = saved_gen;
        populate_program_tree(app);
        req(nv_ok && sv_ok && sv_silent_ok && same_cnt == 3u && rep_ok && !app.find_bar.visible,
            "智能变量弹窗/静默自动创建/插入撤销与非模态查找替换浮条(同行多命中+全部替换原子撤销)");
    }

    // 顶部工具条带内重排、超 24px 滞回拆出胶囊浮窗与双击/回拖磁吸回坞
    {
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        alg_rect r_std0{}, r_bld0{}, r_aln0{}, g_std0{};
        if (app.dock && app.slot_std_tb && app.slot_build_tb && app.slot_align_tb &&
            algui_dock_pane_rect(app.dock, app.slot_std_tb, &r_std0) &&
            algui_dock_pane_rect(app.dock, app.slot_build_tb, &r_bld0) &&
            algui_dock_pane_rect(app.dock, app.slot_align_tb, &r_aln0) &&
            algui_dock_tab_rect(app.dock, app.slot_std_tb, &g_std0)) {
            alg_window_inject_mouse(app.window, 1, g_std0.x + g_std0.w * 0.5f, g_std0.y + g_std0.h * 0.5f);
            alg_window_inject_mouse(app.window, 0, r_bld0.x + r_bld0.w * 0.72f, r_bld0.y + r_bld0.h * 0.5f);
            alg_window_inject_mouse(app.window, 2, r_bld0.x + r_bld0.w * 0.72f, r_bld0.y + r_bld0.h * 0.5f);
            for (int k = 0; k < 20; ++k) alg_window_inject_tick(app.window, 16.0f);
            alg_rect r_std1{}, r_bld1{}, g_std1{};
            algui_dock_pane_rect(app.dock, app.slot_std_tb, &r_std1);
            algui_dock_pane_rect(app.dock, app.slot_build_tb, &r_bld1);
            const bool swapped = r_bld1.x < r_std1.x && alg_engine_window_count(app.engine) == 1;

            // 拆出浮动胶囊 -> 双击回坞 -> 拖回原左位
            bool det_ok = false, redock_ok = false;
            if (algui_dock_tab_rect(app.dock, app.slot_std_tb, &g_std1)) {
                const float dy = r_aln0.y + r_aln0.h + 72.0f;
                alg_window_inject_mouse(app.window, 1, g_std1.x + g_std1.w * 0.5f, g_std1.y + g_std1.h * 0.5f);
                alg_window_inject_mouse(app.window, 0, r_bld1.x + 120.0f, dy);
                alg_window_inject_mouse(app.window, 2, r_bld1.x + 120.0f, dy);
                alg_window sat = alg_widget_window(app.slot_std_tb);
                const alg_size ssz = sat ? alg_window_client_size(sat) : alg_size{};
                det_ok = sat && sat != app.window && ssz.h >= 28.0f && ssz.h <= 36.0f;
                if (sat && sat != app.window) {
                    alg_window_inject_double_click(sat, 12.0f, ssz.h * 0.5f);
                    for (int k = 0; k < 20; ++k) alg_window_inject_tick(app.window, 16.0f);
                    redock_ok = alg_widget_window(app.slot_std_tb) == app.window && alg_engine_window_count(app.engine) == 1;
                }
                reset_dock_layout_cmd(app);
            }
            req(swapped && det_ok && redock_ok, "工具条带内重排、超滞回拆出胶囊与双击回坞");
        }
    }

    // 调试命令行拆分、F5 目标门控/.epk 菜单、变量表零抖动列宽与右键菜单流控包裹/转换/屏蔽/书签
    {
        const bool args_ok = split_debug_command_args("  ").empty() &&
            split_debug_command_args("-i \"a b\" \"say \\\"hi\\\"\" \"\"") ==
                std::vector<std::string>({"-i", "a b", "say \"hi\"", ""});

        using CT = eobjparse::sections::CompileTarget;
        using FT = eobjparse::sections::FileType;
        const bool se = app.empty_workspace, sh = app.has_loaded_project, sl = app.project_doc.loaded;
        const auto st = app.project_doc.raw.systemInfo.target;
        const auto sf = app.project_doc.raw.systemInfo.fileType;
        app.empty_workspace = false; app.has_loaded_project = true; app.project_doc.loaded = true;
        app.project_doc.raw.systemInfo.fileType = FT::Source;
        app.project_doc.raw.systemInfo.target = CT::WindowsModule; sync_toolbar_state(app);
        const bool mod_f5 = toolbar_command_enabled(app.std_toolbar, 13);
        app.project_doc.raw.systemInfo.target = CT::LinuxModule; sync_toolbar_state(app);
        const bool lin_blk = !toolbar_command_enabled(app.std_toolbar, 13);
        app.project_doc.raw.systemInfo.target = CT::WindowsForm; sync_toolbar_state(app);
        const bool epk_src = app.build_menu && app.build_menu_epk_id >= 0 &&
            (algui_menu_item_flags(app.build_menu, app.build_menu_epk_id) & ALGUI_MENU_ITEM_DISABLED) == 0;
        app.project_doc.raw.systemInfo.fileType = FT::Module; sync_toolbar_state(app);
        const bool epk_ec = (algui_menu_item_flags(app.build_menu, app.build_menu_epk_id) & ALGUI_MENU_ITEM_DISABLED) != 0;
        app.empty_workspace = se; app.has_loaded_project = sh; app.project_doc.loaded = sl;
        app.project_doc.raw.systemInfo.target = st; app.project_doc.raw.systemInfo.fileType = sf;
        sync_toolbar_state(app);

        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 集1\n.子程序 测\n.局部变量 标题文本, 文本型\n索引 ＝ 1\n返回 ()\n", &err_ln);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const int32_t r_var = find_editor_row(app.code_editor, "标题文本");
        const int32_t r_st = find_editor_stmt_row(app.code_editor, "索引 ＝ 1");
        alg_rect ri{}, re{};
        find_editor_cell_rect(app.code_editor, r_var, 0, ri);
        alg_window_inject_mouse(app.window, 1, ri.x + ri.w - 4.0f, ri.y + ri.h * 0.5f);
        alg_window_inject_mouse(app.window, 2, ri.x + ri.w - 4.0f, ri.y + ri.h * 0.5f);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        find_editor_cell_rect(app.code_editor, r_var, 0, re);
        const bool no_jit = std::fabs(re.w - ri.w) < 0.01f;
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);

        algui_code_editor_focus_cell(app.code_editor, r_st, 0, 0);
        algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_WRAP_BLOCK, ALGUI_CODE_WRAP_IF_ELSE);
        algui_code_editor_set_active_text_ex(app.code_editor, "如果 (索引 ＞ 0)", -1);
        algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_CONVERT_BLOCK, ALGUI_CODE_WRAP_SWITCH);
        algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_INSERT_SWITCH_CASE, 0);
        const std::string conv = export_code_editor_source_utf8(app.code_editor);
        const int32_t inner = find_editor_stmt_row(app.code_editor, "索引 ＝ 1");
        algui_code_editor_focus_cell(app.code_editor, inner, 0, 0);
        algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_COMMENT_LINES, 0);
        const bool cmt = std::string_view(algui_code_editor_cell_text(app.code_editor, inner, 0)).starts_with("' ");
        algui_code_editor_exec_action(app.code_editor, ALGUI_CODE_ACT_UNCOMMENT_LINES, 0);
        req(args_ok && mod_f5 && lin_blk && epk_src && epk_ec && no_jit &&
            conv.find(".判断开始 (索引 ＞ 0)") != std::string::npos && conv.find(".判断 ()") != std::string::npos && cmt,
            "调试参数拆分、F5/.epk 门控、变量表零抖动列宽与右键包裹/转换/屏蔽动作");
    }

    // 对齐工具条：仅设计器页显示；够宽时并排在顶部工具条右侧，窄屏放不下时自动折到下一行且不裁切，代码页隐藏收起
    if (app.doc_tabs && app.doc_list.size() >= 2 && app.dock && app.slot_align_tb &&
        app.slot_std_tb && app.slot_build_tb) {
        const int32_t prev_tab = algui_tab_selected(app.doc_tabs);
        select_doc_tab(app, 0);
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const bool prop_page_ok = algui_dock_selected(app.dock, app.slot_prop) == app.slot_prop;
        alg_rect ra{}, rb{}, rs{};
        const bool align_shown = algui_dock_pane_rect(app.dock, app.slot_align_tb, &ra) != 0;
        const bool std_build_ok = algui_dock_pane_rect(app.dock, app.slot_std_tb, &rs) != 0 &&
                                  algui_dock_pane_rect(app.dock, app.slot_build_tb, &rb) != 0 &&
                                  std::fabs(rb.y - rs.y) < 2.0f && rb.x >= rs.x + rs.w - 2.0f;
        const alg_rect dock_b = alg_widget_get_bounds(app.dock);
        const bool fits_one_row = (rs.w + rb.w + 383.0f + 16.0f <= dock_b.w);
        const bool row_ok = std_build_ok &&
                            (fits_one_row
                                 ? (std::fabs(ra.y - rs.y) < 2.0f && ra.x >= rb.x + rb.w - 1.0f)
                                 : (ra.y >= rs.y + rs.h - 1.0f && std::fabs(ra.x - rs.x) < 2.0f &&
                                    ra.w >= 380.0f));
        // 额外验证：宽屏（1600px）自动排在同一行右侧，窄屏（1200px）自动折到下一行且宽度不裁切，恢复原宽后布局正常
        bool wrap_adapt_ok = true;
        if (app.window) {
            const alg_size orig_sz = alg_window_client_size(app.window);
            alg_window_inject_resize(app.window, 1600, static_cast<int32_t>(orig_sz.h));
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            alg_rect wra{}, wrb{}, wrs{};
            const bool wide_ok = algui_dock_pane_rect(app.dock, app.slot_align_tb, &wra) != 0 &&
                                 algui_dock_pane_rect(app.dock, app.slot_std_tb, &wrs) != 0 &&
                                 algui_dock_pane_rect(app.dock, app.slot_build_tb, &wrb) != 0 &&
                                 std::fabs(wra.y - wrs.y) < 2.0f && wra.x >= wrb.x + wrb.w - 1.0f;
            alg_window_inject_resize(app.window, 1200, static_cast<int32_t>(orig_sz.h));
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            alg_rect nra{}, nrs{};
            const bool wrapped_ok = algui_dock_pane_rect(app.dock, app.slot_align_tb, &nra) != 0 &&
                                    algui_dock_pane_rect(app.dock, app.slot_std_tb, &nrs) != 0 &&
                                    nra.y >= nrs.y + nrs.h - 1.0f && std::fabs(nra.x - nrs.x) < 2.0f &&
                                    nra.w >= 380.0f;
            alg_window_inject_resize(app.window, static_cast<int32_t>(orig_sz.w), static_cast<int32_t>(orig_sz.h));
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            wrap_adapt_ok = wide_ok && wrapped_ok;
        }
        bool side_ok = false;
        alg_rect pr{};
        const bool prog_ok = algui_dock_pane_rect(app.dock, app.slot_prog, &pr) != 0;
        if (app.doc_list[0].nav_host && prog_ok) {
            const auto& dsl_panels = ensure_designer_subsystem(app).win32_dsl_panels;
            const auto it = dsl_panels.find(app.doc_list[0].page);
            if (it != dsl_panels.end() && it->second.host) {
                const alg_rect nh = alg_widget_get_bounds(app.doc_list[0].nav_host);
                const alg_rect dh = alg_widget_get_bounds(it->second.host);
                const alg_rect tabs = alg_widget_get_bounds(app.doc_tabs);
                alg_rect tb{};
                const bool tb_ok = algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb) != 0 &&
                                   std::fabs(tb.y - pr.y) < 1.5f;
                const bool tabs_ok = std::fabs(tabs.y - pr.y) < 1.5f;
                const alg_rect line_br = app.doc_list[0].nav_bottom_line ? alg_widget_get_bounds(app.doc_list[0].nav_bottom_line) : alg_rect{};
                const bool line_ok = app.doc_list[0].nav_bottom_line != 0 &&
                                     line_br.w >= nh.w - 1.0f && std::fabs(line_br.h - 1.0f) < 0.5f &&
                                     std::fabs(line_br.x - nh.x) < 1.0f &&
                                     std::fabs(line_br.y - (nh.y + nh.h)) < 1.0f;
                const float expect_content_y = app.editor_settings.code_header_position == 1
                                                   ? pr.y : (pr.y + 22.0f);
                const bool content_ok = std::fabs(nh.y - expect_content_y) < 1.5f;
                const bool dsl_hdr_ok = it->second.header != 0 && it->second.header_sep != 0 && it->second.editor != 0 &&
                    std::fabs(alg_widget_get_bounds(it->second.header).h - 20.0f) < 1.0f &&
                    std::fabs(alg_widget_get_bounds(it->second.header_sep).h - 1.0f) < 0.5f &&
                    alg_widget_get_bounds(it->second.header_sep).w > 100.0f &&
                    std::fabs(alg_widget_get_bounds(it->second.header_sep).y - (nh.y + nh.h)) < 1.5f &&
                    std::fabs(alg_widget_get_bounds(it->second.editor).y - (nh.y + nh.h + 1.0f)) < 1.5f;
                side_ok = nh.h > 0.0f && dh.h > 0.0f &&
                          std::fabs(nh.y - dh.y) < 1.5f &&
                          std::fabs((nh.x + nh.w) - dh.x) < 1.5f &&
                          tb_ok && tabs_ok && line_ok && content_ok && dsl_hdr_ok;
            }
        }
        select_doc_tab(app, 1);
        const bool prog_page_ok = algui_dock_selected(app.dock, app.slot_prog) == app.slot_prog;
        // 在代码页浏览「支持库」时，再次切代码页不应强行踢回「程序」页
        bool keep_lib_tab_ok = true;
        if (app.slot_lib) {
            algui::DockPane(app.dock).select(app.slot_lib);
            select_doc_tab(app, 1);
            keep_lib_tab_ok = (algui_dock_selected(app.dock, app.slot_lib) == app.slot_lib);
            algui::DockPane(app.dock).select(app.slot_prog);
        }
        bool header_pos_ok = true;
        if (app.doc_list.size() >= 2 && app.doc_list[1].kind == DocTabInfo::Kind::Code) {
            const int orig_pos = app.editor_settings.code_header_position;
            app.editor_settings.code_header_position = 0;
            apply_code_editor_settings(app);
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            alg_rect pr_code{};
            const bool pr_code_ok = algui_dock_pane_rect(app.dock, app.slot_prog, &pr_code) != 0;
            const alg_rect page_above = alg_widget_get_bounds(app.doc_list[1].page);
            const alg_rect ed_above = alg_widget_get_bounds(app.doc_list[1].editor);
            const alg_rect nav_above = alg_widget_get_bounds(app.doc_list[1].nav_host);
            const alg_widget slot_ai = ai_panel_slot(app);
            alg_rect ai_above{};
            const bool ai_above_ok = pr_code_ok && slot_ai && algui_dock_pane_rect(app.dock, slot_ai, &ai_above) != 0 &&
                                     std::fabs(ai_above.y - pr_code.y) < 1.5f;
            app.editor_settings.code_header_position = 1;
            apply_code_editor_settings(app);
            alg_window_render_to_png(app.window, nullptr, 0, 0);
            const alg_rect page_below = alg_widget_get_bounds(app.doc_list[1].page);
            const alg_rect ed_below = alg_widget_get_bounds(app.doc_list[1].editor);
            const alg_rect nav_below = alg_widget_get_bounds(app.doc_list[1].nav_host);
            alg_rect ai_below{};
            const bool ai_below_ok = pr_code_ok && slot_ai && algui_dock_pane_rect(app.dock, slot_ai, &ai_below) != 0 &&
                                     std::fabs(ai_below.y - pr_code.y) < 1.5f;
            header_pos_ok = pr_code_ok &&
                            std::fabs(page_above.y - (pr_code.y + 22.0f)) < 1.5f &&
                            std::fabs(page_below.y - pr_code.y) < 1.5f &&
                            std::fabs(nav_above.y - page_above.y) < 1.5f &&
                            ed_above.y >= nav_above.y + nav_above.h - 1.5f &&
                            std::fabs(nav_below.y - page_below.y) < 1.5f &&
                            ed_below.y >= nav_below.y + nav_below.h - 1.5f &&
                            std::fabs(ed_below.y - (ed_above.y - 22.0f)) < 1.5f &&
                            ai_above_ok && ai_below_ok;
            app.editor_settings.code_header_position = orig_pos;
            apply_code_editor_settings(app);
            alg_window_render_to_png(app.window, nullptr, 0, 0);
        }
        alg_rect hidden_ra{};
        const bool align_hidden = algui_dock_pane_rect(app.dock, app.slot_align_tb, &hidden_ra) == 0;
        req(align_shown && row_ok && wrap_adapt_ok && align_hidden && side_ok && header_pos_ok &&
                prop_page_ok && prog_page_ok && keep_lib_tab_ok,
            "对齐工具条宽屏同行/窄屏自动折行与收起、页眉/头栏/源码侧栏同线对齐、文档标签栏上/下位置切换、设计/代码页属性与程序停靠页切换");
        if (prev_tab >= 0) select_doc_tab(app, prev_tab);
    }

    // 多页签停靠组 VS 风格整组自动隐藏/钉回、布局往返与反序恢复防串入顶部工具条回归
    if (const alg_widget slot_ai = ai_panel_slot(app);
        app.doc_tabs && app.dock && app.slot_toolbox && slot_ai && app.slot_docs && app.slot_std_tb) {
        const int32_t prev_tab = algui_tab_selected(app.doc_tabs);
        select_doc_tab(app, 0);
        (void)algui_dock_set_pane_visible(app.dock, app.slot_toolbox, 1);
        (void)algui_dock_set_pane_visible(app.dock, slot_ai, 1);
        (void)algui_dock_select(app.dock, app.slot_toolbox);
        alg_window_render_to_png(app.window, nullptr, 0, 0);

        alg_rect r_tb0{}, r_ai0{}, r_docs0{}, r_std0{};
        const bool init_ok =
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &r_tb0) != 0 &&
            algui_dock_pane_rect(app.dock, slot_ai, &r_ai0) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_docs, &r_docs0) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_std_tb, &r_std0) != 0 &&
            std::fabs(r_tb0.x - r_ai0.x) < 1.5f && r_tb0.x > r_docs0.x;

        auto click_pt = [&](float x, float y) {
            alg_window_inject_mouse(app.window, 1, x, y);
            alg_window_inject_mouse(app.window, 2, x, y);
        };

        // 1) 点右侧停靠组图钉：窗口组件箱 + AI 助手整组一起收起到右侧边栏
        click_pt(r_tb0.x + r_tb0.w - 33.0f, r_tb0.y + 13.0f);
        alg_rect tmp{};
        const bool both_unpinned =
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &tmp) == 0 &&
            algui_dock_pane_rect(app.dock, slot_ai, &tmp) == 0;

        // 2) 自动隐藏状态下导出并重载停靠布局 JSON，再点侧边页签展开抽屉并点图钉整组钉回
        bool layout_rt_ok = false;
        if (const char* json = algui_dock_export_layout(app.dock); json && *json) {
            const std::string saved_json(json);
            layout_rt_ok = algui_dock_import_layout(app.dock, saved_json.c_str()) == 1;
        }
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        const alg_rect dock_b = alg_widget_get_bounds(app.dock);
        click_pt(dock_b.x + dock_b.w - 10.0f, r_tb0.y + 20.0f);
        for (int ti = 0; ti < 25; ++ti) alg_window_inject_tick(app.window, 40.0f);
        alg_rect fly_rc{};
        const bool fly_opened =
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &fly_rc) != 0 ||
            algui_dock_pane_rect(app.dock, slot_ai, &fly_rc) != 0;
        if (fly_opened) {
            click_pt(fly_rc.x + fly_rc.w - 33.0f, fly_rc.y + 13.0f);
        }
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        alg_rect r_tb1{}, r_ai1{}, r_docs1{}, r_std1{};
        const bool group_repinned_ok =
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &r_tb1) != 0 &&
            algui_dock_pane_rect(app.dock, slot_ai, &r_ai1) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_docs, &r_docs1) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_std_tb, &r_std1) != 0 &&
            std::fabs(r_tb1.x - r_ai1.x) < 1.5f &&
            std::fabs(r_tb1.w - r_tb0.w) < 6.0f &&
            r_tb1.x > r_docs1.x &&
            r_tb1.y >= r_std1.y + r_std1.h - 1.5f &&
            r_std1.h < 48.0f;

        // 3) 逐个关闭再反序恢复（先关窗口组件箱 -> 再关 AI 助手 -> 先恢复窗口组件箱 -> 再恢复 AI 助手）
        const bool close_both =
            algui_dock_set_pane_visible(app.dock, app.slot_toolbox, 0) != 0 &&
            algui_dock_set_pane_visible(app.dock, slot_ai, 0) != 0;
        const bool reopen_first = algui_dock_set_pane_visible(app.dock, app.slot_toolbox, 1) != 0;
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        alg_rect r_tb2{}, r_docs2{}, r_std2{};
        const bool first_on_right_ok =
            reopen_first &&
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &r_tb2) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_docs, &r_docs2) != 0 &&
            algui_dock_pane_rect(app.dock, app.slot_std_tb, &r_std2) != 0 &&
            r_tb2.x > r_docs2.x &&
            r_tb2.y >= r_std2.y + r_std2.h - 1.5f &&
            r_std2.h < 48.0f;
        const bool reopen_second = algui_dock_set_pane_visible(app.dock, slot_ai, 1) != 0;
        alg_window_render_to_png(app.window, nullptr, 0, 0);
        alg_rect r_tb3{}, r_ai3{};
        const bool second_merged_ok =
            reopen_second &&
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &r_tb3) != 0 &&
            algui_dock_pane_rect(app.dock, slot_ai, &r_ai3) != 0 &&
            std::fabs(r_tb3.x - r_ai3.x) < 1.5f &&
            std::fabs(r_tb3.w - r_ai3.w) < 1.5f;

        const bool all_dock_group_ok = init_ok && both_unpinned && layout_rt_ok && fly_opened &&
                                       group_repinned_ok && close_both && first_on_right_ok && second_merged_ok;
        if (!all_dock_group_ok) {
            std::fprintf(stderr,
                         "[selftest-dock] init=%d unpin=%d rt=%d fly=%d repin=%d close=%d first=%d second=%d "
                         "tb0=(%.1f,%.1f,%.1f,%.1f) fly=(%.1f,%.1f,%.1f,%.1f) tb1=(%.1f,%.1f,%.1f,%.1f) "
                         "std1=(%.1f,%.1f,%.1f,%.1f) tb2=(%.1f,%.1f,%.1f,%.1f)\n",
                         init_ok, both_unpinned, layout_rt_ok, fly_opened, group_repinned_ok,
                         close_both, first_on_right_ok, second_merged_ok,
                         r_tb0.x, r_tb0.y, r_tb0.w, r_tb0.h,
                         fly_rc.x, fly_rc.y, fly_rc.w, fly_rc.h,
                         r_tb1.x, r_tb1.y, r_tb1.w, r_tb1.h,
                         r_std1.x, r_std1.y, r_std1.w, r_std1.h,
                         r_tb2.x, r_tb2.y, r_tb2.w, r_tb2.h);
        }
        req(all_dock_group_ok,
            "右侧多页签组 VS 风格整组自动隐藏/钉回、布局往返及反序恢复防串入顶部工具条");

        (void)algui_dock_select(app.dock, app.slot_toolbox);
        if (prev_tab >= 0) select_doc_tab(app, prev_tab);
    }

    (void)algui_code_editor_load_source(app.code_editor, kEasyCoreSampleCode, &err_ln);
}

} // namespace easycore_ide::selftest_detail
