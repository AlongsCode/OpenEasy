#include <algui/algui_desktop.h>
#include <cmath>
#include "ide_selftest_common.hpp"
#include "dialogs_ide.h"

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

            // 1) 传统视觉风格（默认）：经典简单展开 + 不弹签名卡 + 传统悬停表（700ms）+ 展开参数底部提示
            const auto orig_visual_es = app.editor_settings;
            app.editor_settings.apply_visual_interaction_preset(0);
            apply_code_editor_settings(app);
            const bool classic_dwell_ok =
                std::fabs(alg_widget_style_number(app.code_editor, ALGUI_CODE_HOVER_DWELL_MS, 0.0f, ALG_STATE_NORMAL) - 700.0f) < 1.0f;
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 1, 1);
            algui_code_active_param_info ap{}; ap.struct_size = sizeof(ap);
            const bool ap_ok = algui_code_editor_active_param_info(app.code_editor, &ap) == 1 &&
                               ap.row == msg_r && ap.param_index == 1 &&
                               std::string_view(ap.callee_utf8) == "信息框" &&
                               std::string_view(ap.meta.name_utf8) == "按钮";
            alg_rect p_caret{};
            const bool got_pc = algui_code_editor_caret_rect(app.code_editor, &p_caret) != 0;
            algui_code_hover_info param_hi{};
            param_hi.struct_size = sizeof(param_hi);
            param_hi.active = 1;
            param_hi.row = msg_r;
            param_hi.column = 1;
            param_hi.on_heading = 2;
            std::snprintf(param_hi.heading_utf8, sizeof(param_hi.heading_utf8), "%s", "信息框");
            param_hi.anchor_rect = p_caret;
            const bool classic_no_sig = !app.sig_help.is_visible();
            const bool classic_hover_ok = show_code_editor_hover_tip(app, app.code_editor, param_hi) &&
                                          hint_table_overlay_visible(app) && !app.hover_tip.is_visible();
            hint_table_overlay_hide(app);
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 2, 1);
            algui_code_param_meta hm{};
            hm.struct_size = sizeof(hm);
            algui_code_editor_get_param_item(app.code_editor, msg_r, 2, &hm, nullptr, 0);
            const bool hint_param_ok = show_context_help_at_cell(app, app.code_editor, msg_r, 0, 0, false) &&
                                       app.hint_raw_text.find("参数名称为") != std::string::npos &&
                                       app.hint_raw_text.find(hm.name_utf8) != std::string::npos &&
                                       app.hint_raw_text.find("所处语句") != std::string::npos &&
                                       app.hint_raw_text.find('\r') == std::string::npos;

            // 2) 现代视觉风格（VS 风格）：智能参数表 + 320ms 现代悬停卡 + 自动弹出签名提示且悬停不重叠
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
            app.editor_settings.apply_visual_interaction_preset(1);
            apply_code_editor_settings(app);
            const bool modern_dwell_ok =
                std::fabs(alg_widget_style_number(app.code_editor, ALGUI_CODE_HOVER_DWELL_MS, 0.0f, ALG_STATE_NORMAL) - 320.0f) < 1.0f;
            algui_code_editor_focus_param_cell(app.code_editor, msg_r, 1, 1);
            alg_rect p_caret_mod{};
            const bool got_pc_mod = algui_code_editor_caret_rect(app.code_editor, &p_caret_mod) != 0;
            const bool sig_below = app.sig_help.is_visible() &&
                                   app.sig_help.current().active_param == 1 &&
                                   got_pc_mod && app.sig_help.bounds().y >= p_caret_mod.y + p_caret_mod.h;
            param_hi.anchor_rect = p_caret_mod;
            const bool hover_blocked_when_sig =
                !show_code_editor_hover_tip(app, app.code_editor, param_hi) &&
                !app.hover_tip.is_visible() && !hint_table_overlay_visible(app);

            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
            app.sig_help.hide();
            const bool hover_restored_after_sig =
                show_code_editor_hover_tip(app, app.code_editor, param_hi) &&
                app.hover_tip.is_visible() && !hint_table_overlay_visible(app);
            app.hover_tip.hide();

            // 恢复编辑器设置
            app.editor_settings = orig_visual_es;
            apply_code_editor_settings(app);

            const bool new_ux_ok = msg_pc >= 3 && vis_simple == vis0 + msg_pc &&
                                   vis_smart == vis0 + msg_pc + 1 && vis_back == vis_simple &&
                                   classic_dwell_ok && ap_ok && got_pc && classic_no_sig &&
                                   classic_hover_ok && hint_param_ok &&
                                   modern_dwell_ok && sig_below &&
                                   hover_blocked_when_sig && hover_restored_after_sig;
            if (!new_ux_ok) {
                std::fprintf(stderr,
                    "  [param_ux] msg_pc=%d vis0=%d vis_simple=%d vis_smart=%d vis_back=%d "
                    "cdwell=%d ap=%d got_pc=%d cnosig=%d chov=%d hint=%d mdwell=%d sig_below=%d blk=%d rest=%d\n",
                    msg_pc, vis0, vis_simple, vis_smart, vis_back,
                    classic_dwell_ok ? 1 : 0, ap_ok ? 1 : 0, got_pc ? 1 : 0,
                    classic_no_sig ? 1 : 0, classic_hover_ok ? 1 : 0, hint_param_ok ? 1 : 0,
                    modern_dwell_ok ? 1 : 0, sig_below ? 1 : 0,
                    hover_blocked_when_sig ? 1 : 0, hover_restored_after_sig ? 1 : 0);
            }
            req(new_ux_ok,
                "传统视觉风格(700ms精简悬停/无签名卡)与现代视觉风格(320ms卡片/自动签名防重叠)均可切换生效");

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

            // 回归：已有程序集页内粘贴 .程序集 声明行（单独或带 .子程序）严禁出现第二个 .程序集 头
            {
                auto count_asm_headers = [](std::string_view src) -> size_t {
                    size_t cnt = 0, pos = 0;
                    while (pos <= src.size()) {
                        size_t nl = src.find('\n', pos);
                        if (nl == std::string_view::npos) nl = src.size();
                        std::string_view ln = src.substr(pos, nl - pos);
                        if (!ln.empty() && ln.back() == '\r') ln.remove_suffix(1);
                        while (!ln.empty() && (ln.front() == ' ' || ln.front() == '\t')) ln.remove_prefix(1);
                        if (ln.starts_with(".程序集") &&
                            (ln.size() == 10 || ln[10] == ' ' || ln[10] == '\t' || ln[10] == ',')) {
                            ++cnt;
                        }
                        if (nl == src.size()) break;
                        pos = nl + 1;
                    }
                    return cnt;
                };
                algui_code_editor_load_source(app.code_editor,
                    ".版本 2\n\n.程序集 优化_写到文件\n.程序集变量 计数, 整数型\n\n.子程序 _启动子程序, 整数型\n返回 (0)\n", &el);
                algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
                alg_clipboard_set_text(app.window, ".程序集 优化_写到文件");
                algui_code_editor_paste_selection(app.code_editor);
                const std::string after_only_asm = export_code_editor_source_utf8(app.code_editor);

                algui_code_editor_focus_cell(app.code_editor, 0, 0, 0);
                alg_clipboard_set_text(app.window,
                    ".版本 2\n\n.程序集 别的程序集\n\n.子程序 粘贴自检子程序\n返回 ()\n");
                algui_code_editor_paste_selection(app.code_editor);
                const std::string after_with_sub = export_code_editor_source_utf8(app.code_editor);
                const size_t pos_var = after_with_sub.find(".程序集变量 计数");
                const size_t pos_sub = after_with_sub.find(".子程序 粘贴自检子程序");
                req(count_asm_headers(after_only_asm) == 1 &&
                    count_asm_headers(after_with_sub) == 1 &&
                    pos_var != std::string::npos && pos_sub != std::string::npos && pos_var < pos_sub,
                    "程序集页粘贴 .程序集 头不产生重复程序集且粘贴子程序保持在程序集变量之后");

                // 回归：已有程序集页内粘贴不含 .程序集 头的普通多行语句，绝不能因 strip_pasted_assembly_headers 提前返回而被清空成空白行
                algui_code_editor_load_source(app.code_editor,
                    ".版本 2\n\n.程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n    \n    \n", &el);
                const int32_t blank_r = algui_code_editor_row_count(app.code_editor) - 1;
                algui_code_editor_focus_cell(app.code_editor, blank_r, 0, 0);
                alg_clipboard_set_text(app.window,
                    "a = 宏 (\"宏DLL\", \"文本\")\nb = 宏 (\"宏DLL\", { 1 })\nc = 宏 (\"宏DLL\", 1111)\n调试输出 (到文本 (a), 到文本 (b), c)");
                const int32_t paste_rc = algui_code_editor_paste_selection(app.code_editor);
                const std::string after_plain_multi = export_code_editor_source_utf8(app.code_editor);
                const bool plain_multi_ok =
                    algui_code_editor_row_decl_kind(app.code_editor, blank_r) == ALGUI_CODE_DECL_NONE &&
                    paste_rc == 1 &&
                    after_plain_multi.find("a = 宏 (\"宏DLL\", \"文本\")") != std::string::npos &&
                    after_plain_multi.find("b = 宏 (\"宏DLL\", { 1 })") != std::string::npos &&
                    after_plain_multi.find("c = 宏 (\"宏DLL\", 1111)") != std::string::npos &&
                    after_plain_multi.find("调试输出 (到文本 (a), 到文本 (b), c)") != std::string::npos;

                // 同时验证行内编辑态（光标在语句行 edit_box 内）调用 edit_clipboard_paste 也能完整粘贴多行
                select_doc_tab(app, 1);
                algui_code_editor_load_source(app.code_editor,
                    ".版本 2\n\n.程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n    \n    \n", &el);
                const int32_t edit_r = algui_code_editor_row_count(app.code_editor) - 1;
                algui_code_editor_focus_cell(app.code_editor, edit_r, 0, 1);
                alg_clipboard_set_text(app.window, "调试输出 (1)\n调试输出 (2)");
                edit_clipboard_paste(app);
                const std::string after_inline_multi = export_code_editor_source_utf8(app.code_editor);
                const bool inline_multi_ok =
                    algui_code_editor_row_decl_kind(app.code_editor, edit_r) == ALGUI_CODE_DECL_NONE &&
                    after_inline_multi.find("调试输出 (1)") != std::string::npos &&
                    after_inline_multi.find("调试输出 (2)") != std::string::npos;
                req(plain_multi_ok && inline_multi_ok,
                    "程序集页粘贴普通多行语句（非编辑态与行内编辑态）完整保留内容不变空白");
            }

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
        const auto orig_h_es = app.editor_settings;
        app.editor_settings.hover_tip_style = 0;
        const bool classic_qi_ok = hit && show_code_editor_hover_tip(app, app.code_editor, hi) &&
                                   hint_table_overlay_visible(app);
        hint_table_overlay_hide(app);
        app.editor_settings.hover_tip_style = 1;
        const bool modern_qi_ok = hit && show_code_editor_hover_tip(app, app.code_editor, hi) &&
                                  app.hover_tip.current().title == "计算校验值";
        app.hover_tip.hide();
        app.editor_settings = orig_h_es;
        req(classic_qi_ok && modern_qi_ok &&
            algui_code_editor_hit_test(app.code_editor, eb.x + 12.0f, eb.y + 80.0f, &hg) == 0,
            "悬停 QuickInfo 命中语句符号（传统/现代双风格）且装订栏不误触发");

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

    // 首次启动视觉与交互风格向导：零诊断、主题实时预览与跳过回滚、传统/现代联动且不改动左侧树图标、settings.json 往返
    {
        const auto orig_es = app.editor_settings;
        const auto orig_gs = app.general_settings;
        const bool orig_lt = app.light_theme;

        app.light_theme = false;
        app.general_settings.onboarding_done = false;
        app.general_settings.tree_icon_style = "phosphor";
        app.editor_settings.apply_visual_interaction_preset(0);
        apply_ide_theme(app);
        apply_code_editor_settings(app);

        bool zd_fr = false;
        auto fr = open_first_run_setup_dialog(app, false, &zd_fr);
        bool skip_rollback_ok = false;
        if (fr && zd_fr && fr->win) {
            alg_window_render_to_png(fr->win, nullptr, 0, 0);
            if (const std::string dump_png = ec::platform::env_get("EASY_IDE_DUMP_ONBOARDING_PNG"); !dump_png.empty()) {
                alg_window_render_to_png(fr->win, dump_png.c_str(), 0, 0);
            }
            // 点击浅色单选按钮应实时预览主窗浅色，跳过关闭后回滚为深色并标记 onboarding_done
            if (auto rl = fr->find("fr_theme_light")) {
                const alg_rect rb = alg_widget_get_bounds(rl);
                alg_window_inject_mouse(fr->win, 1, rb.x + 8.0f, rb.y + rb.h * 0.5f);
                alg_window_inject_mouse(fr->win, 2, rb.x + 8.0f, rb.y + rb.h * 0.5f);
            }
            const bool previewed_light = app.light_theme;
            if (fr->on_command) fr->on_command(*fr, "skip", "");
            fr.reset();
            skip_rollback_ok = previewed_light && !app.light_theme &&
                               app.general_settings.onboarding_done &&
                               app.general_settings.tree_icon_style == "phosphor";
        }

        // 第二次打开：切换为现代视觉风格 + 浅色并点击开始使用，验证全量生效且不影响 tree_icon_style
        app.general_settings.onboarding_done = false;
        bool zd_fr2 = false;
        auto fr2 = open_first_run_setup_dialog(app, false, &zd_fr2);
        bool commit_modern_ok = false;
        if (fr2 && zd_fr2 && fr2->win) {
            alg_window_render_to_png(fr2->win, nullptr, 0, 0);
            if (auto rl = fr2->find("fr_theme_light")) {
                const alg_rect rb = alg_widget_get_bounds(rl);
                alg_window_inject_mouse(fr2->win, 1, rb.x + 8.0f, rb.y + rb.h * 0.5f);
                alg_window_inject_mouse(fr2->win, 2, rb.x + 8.0f, rb.y + rb.h * 0.5f);
            }
            if (auto rm = fr2->find("fr_style_modern")) {
                const alg_rect rb = alg_widget_get_bounds(rm);
                alg_window_inject_mouse(fr2->win, 1, rb.x + 8.0f, rb.y + rb.h * 0.5f);
                alg_window_inject_mouse(fr2->win, 2, rb.x + 8.0f, rb.y + rb.h * 0.5f);
            }
            const bool radio_synced =
                algui_combo_box_selected(fr2->find("fr_param_expand")) == 1 &&
                algui_combo_box_selected(fr2->find("fr_hover_style")) == 1 &&
                algui_check_box_is_checked(fr2->find("fr_auto_sig")) != 0;
            if (fr2->on_command) fr2->on_command(*fr2, "ok", "");
            fr2.reset();
            commit_modern_ok = radio_synced && app.light_theme &&
                               app.general_settings.onboarding_done &&
                               app.general_settings.tree_icon_style == "phosphor" &&
                               app.editor_settings.visual_interaction_preset() == 1 &&
                               app.editor_settings.param_expand_style == 1 &&
                               app.editor_settings.hover_tip_style == 1 &&
                               app.editor_settings.auto_signature_help;
        }

        // 验证新设置字段 settings.json 独立往返落盘（隔离临时文件）
        bool settings_rt_ok = false;
        {
            std::error_code ec;
            const auto tmp_cfg = std::filesystem::temp_directory_path(ec) / "easylens_visual_style_rt.json";
            std::filesystem::remove(tmp_cfg, ec);
            const std::string cfg_utf8 = core::fs_path_to_utf8(tmp_cfg);
            core::IdeEditorSettings ed_save;
            ed_save.apply_visual_interaction_preset(1);
            core::IdeGeneralSettings gn_save;
            gn_save.onboarding_done = true;
            gn_save.light_theme = true;
            gn_save.light_theme_explicit = true;
            if (core::save_ide_editor_settings(ed_save, nullptr, cfg_utf8) &&
                core::save_ide_general_settings(gn_save, nullptr, cfg_utf8)) {
                const auto ed_back = core::load_ide_editor_settings(cfg_utf8);
                const auto gn_back = core::load_ide_general_settings(cfg_utf8);
                settings_rt_ok = ed_back.visual_interaction_preset() == 1 &&
                                 ed_back.param_expand_style == 1 &&
                                 ed_back.hover_tip_style == 1 &&
                                 ed_back.auto_signature_help &&
                                 gn_back.onboarding_done &&
                                 gn_back.light_theme;
            }
            std::filesystem::remove(tmp_cfg, ec);
        }

        app.editor_settings = orig_es;
        app.general_settings = orig_gs;
        app.light_theme = orig_lt;
        apply_ide_theme(app);
        apply_code_editor_settings(app);
        req(zd_fr && zd_fr2 && skip_rollback_ok && commit_modern_ok && settings_rt_ok,
            "首次启动外观与交互风格向导实时预览、跳过回滚、传统/现代联动（独立于程序树图标）及设置落盘");
    }
}

} // namespace easycore_ide::selftest_detail