#include "ide_selftest_common.hpp"
#include "ide_hint_table.hpp"
#include "ide_core/ide_git_service.hpp"
#include "ide_core/ide_lib_hint_table.hpp"
#include "ide_core/ide_user_hint_table.hpp"
#include "ide_ai_panel.hpp"
#include "ide_universal_designer.hpp"
#include <chrono>
#include <fstream>
#include <thread>
#ifdef _WIN32
#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include "../fne_bridge/fne_bridge_protocol.hpp"
#endif

namespace easycore_ide {

int run_self_test(IdeApp& app) {
    app.suppress_mru_persist = true;
    selftest_detail::IdeSelfTestContext ctx{app};
    auto& req = ctx;
#ifdef _WIN32
    // 默认 ERT 启动仅挂载核心库；Windows UI 回归需补挂 win32.fne 并刷新演示设计窗体
    if (app.fne_host.core_loaded() &&
        app.fne_host.find_scanned_index("win32") != static_cast<size_t>(-1)) {
        (void)apply_support_library_selection(
            app, {app.fne_host.core_stem(), "win32"}, false, false, nullptr, false);
        attach_native_form(app);
    }
    ctx.has_windows_designer = app.fne_host.core_loaded() && !app.fne_host.live_units().empty();
#else
    ctx.has_windows_designer = false;
#endif

    // 外壳布局、组件箱模式/搜索/显隐、桥接帧缓冲与状态栏
    alg_rect pane_r{}, t_prog{}, gr{};
    req(app.decl_zero_diag && algui_tab_count(app.doc_tabs) == 2 &&
        algui_dock_pane_rect(app.dock, app.slot_prog, &pane_r) == 1 &&
        algui_dock_tab_rect(app.dock, app.slot_prog, &t_prog) == 1 &&
        t_prog.y >= pane_r.y + pane_r.h - 25.0f &&
        algui_status_bar_grip_rect(app.statusbar, &gr) == 1 && gr.w >= 12.0f &&
        app.icon(CompIcon::Pointer) != 0 && app.fne_host.core_loaded() && app.sdk_meta.has_live_lib_info(0u),
        "声明式面板零诊断、底部页签布局、状态栏与实载核心库元数据");

#ifdef _WIN32
    select_doc_tab(app, 0);
    cycle_toolbox_mode(app);
    const bool tb_icon = algui_list_view_view_mode(app.tb_list) == ALG_LIST_VIEW_ICON;
    cycle_toolbox_mode(app);
    const bool tb_tile = algui_list_view_view_mode(app.tb_list) == ALG_LIST_VIEW_TILE;
    cycle_toolbox_mode(app);
    alg_widget_set_text(app.tb_search, "滚动条");
    rebuild_toolbox(app);
    const int32_t tb_flt = algui_list_view_row_count(app.tb_list);
    alg_widget_set_text(app.tb_search, "");
    rebuild_toolbox(app);
    select_doc_tab(app, 1);
    alg_rect tb_r{};
    const bool tb_hide = algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb_r) == 0;
    select_doc_tab(app, 0);
    const bool tb_show = algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb_r) == 1;
    req(tb_icon && tb_tile && tb_flt == 2 && tb_hide && tb_show,
        "组件箱视图模式切换、搜索过滤与按页签上下文显隐");

    if (app.fne_host.is_bridged() && ctx.has_windows_designer) {
        const alg_size fsz = app.designer_frame_img ? alg_image_size(app.designer_frame_img) : alg_size{};
        req(alg_widget_is_visible(app.native_host) == 0 && app.fne_host.bridge_sandboxed() &&
            app.designer_frame_img != 0 && std::fabs(fsz.w - static_cast<float>(app.form_w)) < 1.0f,
            "64 位 Skia 桥接离屏渲染 32 位 FNE 窗体帧缓冲");
    }
#else
    alg_rect tb_r{};
    req(is_doc_tab_hidden(app, 0) && algui_tab_selected(app.doc_tabs) == 1 &&
        algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb_r) == 0,
        "Linux 默认隐藏 WinForm 设计页与组件箱");
#endif

    // 全部 47 个声明式对话框零诊断构建 + 关键对话框内容 + 日夜主题开关无窗口泄漏
    static constexpr const char* kAllDlgs[] = {
        "file_open", "file_save", "find", "find_replace", "font", "about", "deps_ask",
        "menu_editor", "sys_config", "first_run_setup", "program_config", "compile_cond",
        "phrase_editor", "lib_config", "global_search", "missing_var", "new_variable",
        "missing_const", "eval_expr", "cond_breakpoint", "runtime_error_loc", "bookmark_jump",
        "lib_module_search", "module_manager", "module_info",
        "module_tree_info", "missing_module", "standalone_deps", "batch_compile", "code_sign",
        "image_res_prop", "sound_res_prop", "image_group", "image_slice", "image_browser",
        "image_prop", "new_folder", "folder_organize", "long_text", "password_input",
        "list_select", "install_lib", "loading_tip", "print_status", "print_preview_bar",
        "print_progress", "dialog_gallery", "android_settings",
    };
    bool all_dlgs_ok = true;
    for (const char* name : kAllDlgs) {
        bool zd = false;
        auto sess = open_dialog_by_name(app, name, false, &zd);
        if (!sess || !sess->win || !zd) {
            std::printf("[easycore_ide] FAIL: dialog %s\n", name);
            all_dlgs_ok = false;
        }
        if (sess && std::strcmp(name, "lib_module_search") == 0 && sess->on_command) {
            if (auto q = sess->find("lms_query")) alg_widget_set_text(q, "xxk");
            sess->on_command(*sess, "search", "");
            const char* det = sess->find("lms_detail") ? alg_widget_get_text(sess->find("lms_detail")) : "";
            req(det && std::strstr(det, "信息框") != nullptr, "支持库查找框按拼音 xxk 命中信息框");
        }
    }
    req(all_dlgs_ok, "全部 47 个对话框零诊断构建");

    if (app.theme_switch) {
        const alg_rect sw = alg_widget_get_bounds(app.theme_switch);
        const bool before = app.light_theme;
        alg_window_inject_mouse(app.window, 1, sw.x + sw.w * 0.5f, sw.y + sw.h * 0.5f);
        alg_window_inject_mouse(app.window, 2, sw.x + sw.w * 0.5f, sw.y + sw.h * 0.5f);
        alg_window_inject_tick(app.window, 50.0f);
        const bool toggled = app.light_theme == !before;
        alg_window_inject_mouse(app.window, 1, sw.x + sw.w * 0.5f, sw.y + sw.h * 0.5f);
        alg_window_inject_mouse(app.window, 2, sw.x + sw.w * 0.5f, sw.y + sw.h * 0.5f);
        alg_window_inject_tick(app.window, 400.0f);
        req(toggled && app.light_theme == before && alg_engine_window_count(app.engine) == 1,
            "标题栏日夜开关双向热切主题且对话框无窗口泄漏");
    }

    // 代码编辑器核心交互：折行/退格、IntelliSense 未选不劫持 Enter vs Down/Space/精准展开、数组列校验、SigHelp、快捷键、自动格式化与拆行连续撤销
    {
        select_doc_tab(app, 1);
        ctx.saved_src = export_code_editor_source_utf8(app.code_editor);
        req(algui_code_editor_row_count(app.code_editor) >= 20 &&
            (algui_code_editor_row_flags(app.code_editor, 9) & ALGUI_CODE_ROW_BREAKPOINT) != 0 &&
            algui_code_editor_toggle_fold(app.code_editor, 3) == 1 &&
            algui_code_editor_toggle_fold(app.code_editor, 3) == 1,
            "代码页断点标记与子程序折叠展开");

        int32_t err_l = 0;
        const char* edit_src =
            ".版本 2\n\n.程序集 程序集1\n\n.子程序 _测试\n.局部变量 甲, 整数型\n\n甲 ＝ 1\n返回 ()\n";
        algui_code_editor_load_source(app.code_editor, edit_src, &err_l);
        const int32_t base_r = algui_code_editor_row_count(app.code_editor);
        alg_widget_set_focus(app.code_editor);
        for (int i = 0; i < 3; ++i) alg_window_inject_key_ex(app.window, ALG_KEY_DOWN, 0, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0); // 进入 "甲 ＝ 1" 行尾编辑
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool ins_ok = algui_code_editor_row_count(app.code_editor) == base_r + 1;
        alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        req(ins_ok && algui_code_editor_row_count(app.code_editor) == base_r,
            "语句行 Enter 新开空行与 Backspace 回收空行");

        // IntelliSense 未按 Down 直接 Enter 保留输入；按 Down+Enter 上屏；Ctrl+L/Ctrl+Z
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        int32_t plain_r = -1, plain_c = 0;
        algui_code_editor_active_cell(app.code_editor, &plain_r, &plain_c);
        alg_window_inject_text(app.window, "xx");
        const bool pop_unsel = app.intellisense.is_visible() && !app.intellisense.keyboard_engaged &&
                               app.intellisense.selected_index == -1;
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const char* c_plain_p = algui_code_editor_cell_text(app.code_editor, plain_r, 0);
        const std::string plain_txt = c_plain_p ? c_plain_p : "";
        alg_window_inject_text(app.window, "xx");
        alg_window_inject_key_ex(app.window, ALG_KEY_DOWN, 0, 0, 0);
        const std::string chosen = (app.intellisense.selected_index >= 0)
            ? app.intellisense.items[static_cast<size_t>(app.intellisense.selected_index)].insert_text : "";
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        alg_widget fw = alg_window_focused_widget(app.window);
        const std::string acc = (fw && alg_widget_get_text(fw)) ? alg_widget_get_text(fw) : "";
        const int32_t b_loc = algui_code_editor_row_count(app.code_editor);
        alg_window_inject_text_ex(app.window, "\x0C", 0, 1, 0); // Ctrl+L
        const bool l_ins = algui_code_editor_row_count(app.code_editor) == b_loc + 1;
        alg_window_inject_text_ex(app.window, "\x1A", 0, 1, 0); // Ctrl+Z
        req(pop_unsel && plain_txt == "xx" &&
            !chosen.empty() && acc.find(chosen) != std::string::npos &&
            l_ins && algui_code_editor_row_count(app.code_editor) == b_loc,
            "IntelliSense 未选不劫持 Enter、Down+Enter 上屏及 Ctrl+L/Z");

        // 数组列校验（全角逗号归一、拒绝字母）+ 实时未保存 Ctrl+L/类型列/裸#/裸./SigHelp
        int32_t loc_r = -1;
        for (int32_t r = 0; r < algui_code_editor_row_count(app.code_editor); ++r)
            if (algui_code_editor_row_decl_kind(app.code_editor, r) == ALGUI_CODE_DECL_LOCAL) { loc_r = r; break; }
        auto edit_arr = [&](const char* s) {
            algui_code_editor_focus_cell(app.code_editor, loc_r, 3, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, s);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* t = algui_code_editor_cell_text(app.code_editor, loc_r, 3);
            return t ? std::string(t) : std::string{};
        };
        req(loc_r >= 0 && edit_arr("2，3") == "2,3" && edit_arr("abc").empty() && edit_arr("1a,2b") == "1,2",
            "声明表数组列归一全角逗号并拒绝非法字母");
        (void)edit_arr("");

        // 实时 Ctrl+L 局部变量 + 裸 # / 实时变量 / 裸 . 结构体成员 + SigHelp 推进
        const int32_t st_r = selftest_detail::find_editor_stmt_row(app.code_editor, "甲");
        algui_code_editor_focus_cell(app.code_editor, st_r, 0, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'L', 0, 1, 0);
        int32_t nlr = -1, nlc = -1;
        algui_code_editor_active_cell(app.code_editor, &nlr, &nlc);
        algui_code_editor_set_active_text(app.code_editor, "实时变量");
        alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
        const bool type_silent = !app.intellisense.is_visible();
        alg_window_inject_text(app.window, "pt");
        const bool type_pt = app.intellisense.is_visible() && selftest_detail::intellisense_has_label(app, "平台整数型");
        app.intellisense.hide();
        algui_code_editor_set_active_text(app.code_editor, "系统时间结构");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);

        const int32_t sr2 = selftest_detail::find_editor_stmt_row(app.code_editor, "甲");
        algui_code_editor_focus_cell(app.code_editor, sr2, 0, 1);
        algui_code_editor_set_active_text(app.code_editor, "");
        alg_window_inject_text(app.window, "#");
        const bool bare_hash = app.intellisense.is_visible() && selftest_detail::intellisense_has_label(app, "#换行符");
        algui_code_editor_set_active_text(app.code_editor, "");
        alg_window_inject_text(app.window, "实时变量.");
        const bool bare_dot = app.intellisense.is_visible() && selftest_detail::intellisense_has_label(app, "年");
        app.intellisense.hide();
        algui_code_editor_set_active_text(app.code_editor, "");
        alg_window_inject_text(app.window, "信息框 (\"hi\", 0, ");
        core::CompletionRequest sig_req;
        sig_req.sdk = &app.sdk_meta;
        sig_req.project = &app.project_doc.raw;
        const char* draft = algui_code_editor_active_text(app.code_editor);
        sig_req.line_utf8 = draft ? draft : "";
        sig_req.caret_byte = sig_req.line_utf8.size();
        const auto signature = core::resolve_signature_help(sig_req);
        const bool sig_p2 = signature.active && signature.active_param == 2 && !app.sig_help.is_visible();
        alg_window_inject_text(app.window, ")");
        req(type_silent && type_pt && bare_hash && bare_dot && sig_p2 && !app.sig_help.is_visible(),
            "实时未保存局部变量结构体成员补全、裸 # 与 SigHelp 参数推进");
        alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);

        // 快捷键 F9 / Ctrl+F2 / F2 / Ctrl+/ / Ctrl+G / Ctrl+U
        algui_code_editor_focus_cell(app.code_editor, sr2, 0, 0);
        const uint32_t bp0 = algui_code_editor_row_flags(app.code_editor, sr2);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xFFC6, 0, 0, 0); // F9
        const bool bp_on = ((algui_code_editor_row_flags(app.code_editor, sr2) ^ bp0) & ALGUI_CODE_ROW_BREAKPOINT) != 0;
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xFFC6, 0, 0, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 0xFFBF, 0, 1, 0); // Ctrl+F2
        const bool bm_on = (algui_code_editor_row_flags(app.code_editor, sr2) & ALGUI_CODE_ROW_BOOKMARK) != 0;
        const std::string pre_c = algui_code_editor_cell_text(app.code_editor, sr2, 0) ? algui_code_editor_cell_text(app.code_editor, sr2, 0) : "";
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '/', 0, 1, 0);
        const bool cmt_on = std::string(algui_code_editor_cell_text(app.code_editor, sr2, 0)) != pre_c;
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, '/', 0, 1, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'G', 0, 1, 0);
        const bool g_open = app.doc_list[static_cast<size_t>(algui_tab_selected(app.doc_tabs))].key == "code:globals";
        while (algui_tab_count(app.doc_tabs) > 2) {
            algui_tab_close_page(app.doc_tabs, algui_tab_count(app.doc_tabs) - 1);
            if (app.doc_list.size() > 2) app.doc_list.pop_back();
        }
        select_doc_tab(app, 1);
        req(bp_on && bm_on && cmt_on && g_open, "F9 断点、Ctrl+F2 书签、Ctrl+/ 注释与 Ctrl+G 全局表");

        // 自动格式化、0x08 不弹替换、流控关键字拆行与连续 Ctrl+Z + 精准匹配 xxk 展开
        const char* fmt_src = ".版本 2\n\n.程序集 程序集1\n\n.子程序 _测\n.局部变量 甲, 整数型\n\n甲 ＝ 0\n";
        algui_code_editor_load_source(app.code_editor, fmt_src, &err_l);
        const int32_t fr = algui_code_editor_row_count(app.code_editor) - 1;
        algui_code_editor_focus_cell(app.code_editor, fr, 0, 1);
        alg_window_inject_text_ex(app.window, "\x08", 0, 1, 0);
        const bool no_find = alg_engine_window_count(app.engine) == 1;
        algui_code_editor_set_active_text(app.code_editor, "甲=1+2*3");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool f1 = std::string_view(algui_code_editor_cell_text(app.code_editor, fr, 0)) == "甲 ＝ 1 ＋ 2 × 3";
        algui_code_editor_set_active_text(app.code_editor, "甲=-5");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool f2 = std::string_view(algui_code_editor_cell_text(app.code_editor, fr + 1, 0)) == "甲 ＝ -5";
        algui_code_editor_set_active_text(app.code_editor, "如果真");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        alg_window_inject_text(app.window, "甲>0且甲<>9");
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool f3 = std::string_view(algui_code_editor_cell_text(app.code_editor, fr + 2, 0)) == "如果真 (甲 ＞ 0 且 甲 ≠ 9)";
        req(no_find && f1 && f2 && f3, "0x08 通道隔离、算术/一元负号/块条件自动格式化");

        // `并|发 ()` 拆行 -> 删除 -> 连续两次 Ctrl+Z 还原
        algui_code_editor_load_source(app.code_editor,
            ".版本 2\n\n.程序集 程序集1\n\n.子程序 _并发\n.并发 ()\n    \n.并发结束\n", &err_l);
        const int32_t cr = selftest_detail::find_editor_stmt_row(app.code_editor, "并发");
        algui_code_editor_focus_cell(app.code_editor, cr, 0, 1);
        algui_code_editor_set_active_text_ex(app.code_editor, "并发 ()", 3);
        alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
        const bool sp_ok = std::string_view(algui_code_editor_cell_text(app.code_editor, cr, 0)) == "并" &&
                           std::string_view(algui_code_editor_cell_text(app.code_editor, cr + 1, 0)) == "发 ()";
        algui_code_editor_focus_cell(app.code_editor, cr, 0, 0);
        alg_window_inject_key_ex(app.window, ALG_KEY_DOWN, 1, 0, 0);
        algui_code_editor_delete_selection(app.code_editor);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'Z', 0, 1, 0);
        alg_window_inject_key_code(app.window, ALG_KEY_NONE, 'Z', 0, 1, 0);
        req(sp_ok && std::string_view(algui_code_editor_cell_text(app.code_editor, cr, 0)) == "并发 ()",
            "流控词中间回车拆分、删除与连续 Ctrl+Z 焦点保持还原");

        // 精准匹配 `xxk` + Space/Enter/blur -> `信息框 (, 0, , )` 与非可视组件箱
        if (app.sdk_meta.find_command("信息框", false)) {
            algui_code_editor_load_source(app.code_editor,
                ".版本 2\n\n.程序集 程序集1\n\n.子程序 _精准\n    \n    \n' 占位\n", &err_l);
            int32_t r0 = -1;
            for (int32_t rr = 0; rr < algui_code_editor_row_count(app.code_editor); ++rr)
                if (algui_code_editor_row_decl_kind(app.code_editor, rr) == ALGUI_CODE_DECL_NONE) { r0 = rr; break; }
            algui_code_editor_focus_cell(app.code_editor, r0, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "xxk");
            alg_window_inject_key_ex(app.window, ALG_KEY_SPACE, 0, 0, 0);
            alg_window_inject_text(app.window, " ");
            const char* lx = algui_code_editor_active_text(app.code_editor);
            const bool sp_exp = lx && std::string_view(lx) == "信息框 (, 0, , )" && !app.sig_help.is_visible() && !hint_table_overlay_visible(app);
            alg_window_inject_text(app.window, "\"测试\"");
            // 首参位输入完毕后直接按 Enter，自动提交整行（不把 `, 0, , )` 拆到下一行）
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* c_ent = algui_code_editor_cell_text(app.code_editor, r0, 0);
            const bool ent_exp = c_ent && std::string_view(c_ent) == "信息框 (\"测试\", 0, , )";
            const char* c_next = algui_code_editor_cell_text(app.code_editor, r0 + 1, 0);
            const bool no_split = c_next && std::string_view(c_next).empty();
            // 再测一次：首参输入后按 Tab 跳至第二参数槽并改写，直接按 Enter 同样不拆行
            algui_code_editor_focus_cell(app.code_editor, r0 + 1, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "xxk");
            alg_window_inject_key_ex(app.window, ALG_KEY_SPACE, 0, 0, 0);
            alg_window_inject_text(app.window, "\"甲\"");
            alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
            alg_window_inject_text(app.window, "1");
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* c_tab_ent = algui_code_editor_cell_text(app.code_editor, r0 + 1, 0);
            const bool tab_ent_exp = c_tab_ent && std::string_view(c_tab_ent) == "信息框 (\"甲\", 1, , )";
            algui_code_editor_focus_cell(app.code_editor, r0 + 2, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "信息框");
            algui_code_editor_focus_cell(app.code_editor, r0, 0, 0);
            const char* c_blur = algui_code_editor_cell_text(app.code_editor, r0 + 2, 0);
            const bool blur_exp = c_blur && std::string_view(c_blur) == "信息框 (, 0, , )";
            req(sp_exp && ent_exp && no_split && tab_ent_exp && blur_exp,
                "精准匹配 xxk 空格/首参直接回车/Tab跳参直接回车/失焦自动补齐参数槽与默认值");

            // 边界1：已有 `信息框 ()`，手动将光标点入括号中间 `信息框 (|)` 后按回车，必须对齐原版拆成两行 `信息框 (` + `)`
            algui_code_editor_load_source(app.code_editor,
                ".版本 2\n\n.程序集 程序集1\n\n.子程序 _对齐\n    信息框 ()\n    \n", &err_l);
            int32_t rm = -1;
            for (int32_t rr = 0; rr < algui_code_editor_row_count(app.code_editor); ++rr)
                if (algui_code_editor_row_decl_kind(app.code_editor, rr) == ALGUI_CODE_DECL_NONE) { rm = rr; break; }
            algui_code_editor_focus_cell(app.code_editor, rm, 0, 1);
            // 手动移动光标到 `)` 前（清除自动补全尾缀态），模拟鼠标点入既有 `信息框 (|)`
            alg_window_inject_key_ex(app.window, ALG_KEY_END, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_LEFT, 0, 0, 0);
            const bool not_auto_tail = (algui_code_editor_edit_state(app.code_editor) & ALGUI_CODE_IN_AUTO_CLOSE_TAIL) == 0;
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* sp_l = algui_code_editor_cell_text(app.code_editor, rm, 0);
            const char* sp_r = algui_code_editor_cell_text(app.code_editor, rm + 1, 0);
            const bool manual_split_ok = not_auto_tail &&
                                         sp_l && std::string_view(sp_l) == "信息框 (" &&
                                         sp_r && std::string_view(sp_r) == ")";

            // 边界2：`xxk` + Space -> 键入 `"`（自动闭合）-> 键入 `测试` -> 按右方向键 `→` 跨过 `"` -> 按 Enter 不拆行；
            // 以及直接按 Enter（未按 `→`）同样不拆行
            algui_code_editor_load_source(app.code_editor,
                ".版本 2\n\n.程序集 程序集1\n\n.子程序 _对齐2\n    \n    \n    \n", &err_l);
            int32_t r2 = -1;
            for (int32_t rr = 0; rr < algui_code_editor_row_count(app.code_editor); ++rr)
                if (algui_code_editor_row_decl_kind(app.code_editor, rr) == ALGUI_CODE_DECL_NONE) { r2 = rr; break; }
            algui_code_editor_focus_cell(app.code_editor, r2, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "xxk");
            alg_window_inject_key_ex(app.window, ALG_KEY_SPACE, 0, 0, 0);
            alg_window_inject_text(app.window, "\"");
            alg_window_inject_text(app.window, "测试");
            alg_window_inject_key_ex(app.window, ALG_KEY_RIGHT, 0, 0, 0);
            const bool still_auto_tail = (algui_code_editor_edit_state(app.code_editor) & ALGUI_CODE_IN_AUTO_CLOSE_TAIL) != 0;
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* q_line_raw = algui_code_editor_cell_text(app.code_editor, r2, 0);
            const char* q_next_raw = algui_code_editor_cell_text(app.code_editor, r2 + 1, 0);
            const std::string q_line = q_line_raw ? q_line_raw : "";
            const std::string q_next = q_next_raw ? q_next_raw : "";
            // 再测直接 Enter（不按 `→`）
            algui_code_editor_focus_cell(app.code_editor, r2 + 1, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "xxk");
            alg_window_inject_key_ex(app.window, ALG_KEY_SPACE, 0, 0, 0);
            alg_window_inject_text(app.window, "\"");
            alg_window_inject_text(app.window, "直提交");
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* q2_raw = algui_code_editor_cell_text(app.code_editor, r2 + 1, 0);
            const std::string q2_line = q2_raw ? q2_raw : "";
            const bool quote_right_ok = still_auto_tail &&
                                        q_line == "信息框 (\"测试\", 0, , )" &&
                                        q_next.empty() &&
                                        q2_line == "信息框 (\"直提交\", 0, , )";

            // 选区自动包裹（Shift+Home 选中当前格内文本后键入引号与括号）
            algui_code_editor_focus_cell(app.code_editor, r2 + 2, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "hello");
            alg_window_inject_key_ex(app.window, ALG_KEY_HOME, 1, 0, 0);
            alg_window_inject_text(app.window, "\"");
            const char* wrapped_q_raw = algui_code_editor_active_text(app.code_editor);
            const std::string wrapped_q = wrapped_q_raw ? wrapped_q_raw : "";
            alg_window_inject_text(app.window, "(");
            const char* wrapped_p_raw = algui_code_editor_active_text(app.code_editor);
            const std::string wrapped_p = wrapped_p_raw ? wrapped_p_raw : "";
            const bool wrap_ok = (wrapped_q == "\"hello\"") && (wrapped_p == "\"(hello)\"");
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);

            // 复合赋值/自增/0x 语句格式化不拆分
            algui_code_editor_focus_cell(app.code_editor, r2 + 2, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "计数+=0x1A");
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* fmt_c1_raw = algui_code_editor_cell_text(app.code_editor, r2 + 2, 0);
            const std::string fmt_c1 = fmt_c1_raw ? fmt_c1_raw : "";
            algui_code_editor_focus_cell(app.code_editor, r2 + 3, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "计数++");
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* fmt_c2_raw = algui_code_editor_cell_text(app.code_editor, r2 + 3, 0);
            const std::string fmt_c2 = fmt_c2_raw ? fmt_c2_raw : "";
            const bool sugar_fmt_ok = fmt_c1 == "计数 += 0x1A" && fmt_c2 == "计数++";

            // 顶栏「模块」快捷下拉面板开关、右键菜单（含分组/占位/空白区）与搜索过滤
            toggle_module_quick_dropdown(app);
            const bool mod_pop_open = module_quick_dropdown_is_open(app);
            const int32_t mod_nodes = module_quick_dropdown_node_count_for_test(app);
            const int32_t fav_ph_id = module_quick_dropdown_find_node_by_key_for_test(app, "placeholder:fav");
            const bool mod_ctx_group_ok = module_quick_dropdown_open_context_for_test(
                app, fav_ph_id >= 0 ? fav_ph_id : 0);
            const bool mod_ctx_blank_ok = module_quick_dropdown_open_context_for_test(app, -1);
            set_module_quick_dropdown_query_for_test(app, "不存在的模块关键字_xyz");
            close_module_quick_dropdown(app);
            const bool mod_pop_closed = !module_quick_dropdown_is_open(app);

            req(manual_split_ok, "信息框(|)手动点入括号中间按回车对齐原版拆行");
            req(quote_right_ok, "xxk 空格后键入引号与右方向键跨过引号再按回车不拆行");
            req(wrap_ok, "代码编辑器选区键入引号与括号自动包裹");
            req(sugar_fmt_ok, "复合赋值 +=、自增 ++ 与十六进制 0x1A 语句格式化不拆分");
            req(mod_pop_open && mod_nodes >= 3 && mod_ctx_group_ok && mod_ctx_blank_ok && mod_pop_closed,
                "顶栏模块快捷下拉开关、分组/空白右键菜单与过滤渲染");
        }
        if (ctx.has_windows_designer) {
            bool cd = false, tm = false, pr = false;
            for (const auto& ti : app.toolbox_items) {
                if (ti.name == "通用对话框") cd = true;
                if (ti.name == "时钟") tm = true;
                if (ti.name == "打印机") pr = true;
            }
            req(cd && tm && pr, "组件箱包含通用对话框/时钟/打印机非可视组件");
        }

        // 还原展示代码页与标记
        app.intellisense.hide();
        app.sig_help.hide();
        if (!ctx.saved_src.empty()) {
            algui_code_editor_load_source(app.code_editor, ctx.saved_src.c_str(), &err_l);
            algui_code_editor_set_row_flags(app.code_editor, 9, ALGUI_CODE_ROW_BREAKPOINT);
            algui_code_editor_set_row_flags(app.code_editor, 10, ALGUI_CODE_ROW_EXEC);
            algui_code_editor_set_row_flags(app.code_editor, 15, ALGUI_CODE_ROW_BOOKMARK);
        }
    }

    selftest_detail::run_selftest_workspace_panels(ctx);
    selftest_detail::run_selftest_editor_ux(ctx);
    selftest_detail::run_selftest_editor_flow_and_waves(ctx);
    selftest_detail::run_selftest_designer_and_project(ctx);

    {
        const char* baseline = algui_dock_export_layout(app.dock);
        const std::string base_json = baseline ? baseline : "";
        const bool base_ok = !base_json.empty() &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &pane_r) == 1;
        const char* custom =
            "{\"version\":1,\"root\":{\"horizontal\":true,\"fraction\":0.32,"
            "\"a\":{\"tabs\":[\"prog\",\"lib\"],\"selected\":\"lib\"},"
            "\"b\":{\"horizontal\":false,\"fraction\":0.62,"
            "\"a\":{\"tabs\":[\"hint\",\"output\"],\"selected\":\"output\"},"
            "\"b\":{\"tabs\":[\"toolbox\"]}}},"
            "\"parked\":[],\"edgeTabs\":[],"
            "\"floats\":[{\"x\":180,\"y\":160,\"w\":360,\"h\":280,\"compact\":false,"
            "\"tree\":{\"tabs\":[\"ai\"]},"
            "\"return\":{\"side\":0,\"outer\":false,\"fraction\":0.5,\"index\":0,"
            "\"anchor\":\"prog\",\"siblings\":[\"prog\",\"lib\"]}}]}";
        const bool imp_ok = algui_dock_import_layout(app.dock, custom) == 1;
        const bool floated = imp_ok && alg_widget_window(app.slot_ai) != app.window;
        alg_rect lib_r{}, prog_custom{}, hint_r{}, out_r{}, tb_custom_r{};
        const bool grouped_ok = imp_ok &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &prog_custom) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_lib, &lib_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_hint, &hint_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_output, &out_r) == 1 &&
            algui_dock_pane_rect(app.dock, app.slot_toolbox, &tb_custom_r) == 1 &&
            std::fabs(lib_r.w - prog_custom.w) < 2.0f &&
            std::fabs(hint_r.w - out_r.w) < 2.0f &&
            std::fabs(hint_r.w - tb_custom_r.w) < 2.0f &&
            tb_custom_r.y > hint_r.y + 10.0f;
        const bool back_ok = !base_json.empty() &&
            algui_dock_import_layout(app.dock, base_json.c_str()) == 1;
        alg_rect prog_after{};
        const bool restored = back_ok &&
            algui_dock_pane_rect(app.dock, app.slot_prog, &prog_after) == 1 &&
            std::fabs(prog_after.w - pane_r.w) < 2.0f &&
            alg_widget_window(app.slot_ai) == app.window;
        req(base_ok && imp_ok && floated && grouped_ok && restored,
            "停靠布局快照导出/恢复（分组/分割/悬浮窗口与回归主窗口）");
    }

    // 提示面板表格化：结构化解析（命令 / 常量 / 成员 / 数据类型 / 支持库根 / 兜底）
    {
        const auto cd = build_hint_table_doc(
            "    调用格式： 〈整数型〉 取文本长度 （文本型 文本，［整数型 起始位置］） - 系统核心支持库->文本操作\n"
            "    英文名称：Len\n"
            "    \n"
            "    返回文本长度。本命令为初级命令。\n"
            "    参数<1>的名称为“文本”，类型为“文本型”，提供参数数据时只能提供变量。要取长度的文本。\n"
            "    参数<2>的名称为“起始位置”，类型为“整数型（int）”，可以被省略。起始位置。\n"
            "\n    操作系统需求： Windows\n");
        const bool cmd_ok = cd.segs.size() == 3 &&
            cd.segs[0].weights.size() == 4 &&
            cd.segs[0].rows.size() == 2 &&
            cd.segs[0].rows[0].cells.size() == 3 &&
            cd.segs[0].rows[0].cells[0].text == "子程序名" &&
            cd.segs[0].rows[0].cells[2].span == 2 &&
            cd.segs[0].rows[1].cells[0].text == "取文本长度" &&
            cd.segs[0].rows[1].cells[1].text == "整数型" &&
            cd.segs[1].rows[1].cells[0].text == "Len" &&
            cd.segs[1].rows[1].cells[2].text == "系统核心支持库->文本操作" &&
            cd.segs[2].rows.size() == 3 &&
            cd.segs[2].rows[1].cells[0].text == "文本" &&
            cd.segs[2].rows[1].cells[2].text.empty() &&
            cd.segs[2].rows[2].cells[0].text == "起始位置" &&
            cd.segs[2].rows[2].cells[1].text == "整数型" &&
            cd.segs[2].rows[2].cells[2].text == "√" &&
            cd.segs[2].rows[2].cells[3].text == "起始位置。";

        const auto kd = build_hint_table_doc(
            "    名称：逻辑真    英文名称：LogicalTrue\n    逻辑真常量。\n    类型：逻辑型    值：真\n");
        const bool const_ok = kd.segs.size() == 1 && kd.segs[0].rows.size() == 2 &&
            kd.segs[0].rows[1].cells.size() == 5 &&
            kd.segs[0].rows[1].cells[0].text == "逻辑真" &&
            kd.segs[0].rows[1].cells[1].text == "逻辑型" &&
            kd.segs[0].rows[1].cells[2].text == "真" &&
            kd.segs[0].rows[1].cells[3].text == "LogicalTrue";

        const auto pd = build_hint_table_doc(
            "    成员属性“左边”所在数据类型为“窗口”，英文名称为“left”，类型为“整数型”。\n"
            "    本属性只可读。\n    左边位置。\n");
        const bool prop_ok = pd.segs.size() == 1 && pd.segs[0].rows.size() == 2 &&
            pd.segs[0].rows[1].cells.size() == 5 &&
            pd.segs[0].rows[1].cells[0].text == "左边" &&
            pd.segs[0].rows[1].cells[1].text == "整数型" &&
            pd.segs[0].rows[1].cells[2].text == "窗口" &&
            pd.segs[0].rows[1].cells[3].text == "left" &&
            pd.segs[0].rows[1].cells[4].text.find("只可读") != std::string::npos;

        const auto dd = build_hint_table_doc(
            "    数据类型名称：窗口    英文名称：Form\n"
            "    本数据类型为窗口组件型，共包含 3 个成员命令， 2 个成员属性， 1 个组件事件。\n"
            "    操作系统需求： Windows\n"
            "    窗口说明。\n"
            "    成员属性<1>的中文名称为“左边”，英文名称为“left”，类型为“整数型”。\n"
            "    本属性只可读。\n"
            "    左边位置。\n"
            "    组件事件列表：\n"
            "事件 1 ：\n"
            "    事件名称：_创建完毕\n"
            "    创建完毕事件。\n"
            "    此事件的用户处理子程序不需要返回数据。\n"
            "    事件参数<1>的名称为“来源”，类型为“整数型（int）”。来源标识。\n");
        const bool dt_ok = dd.segs.size() == 4 &&
            dd.segs[0].rows.size() == 2 && dd.segs[0].rows[1].kind == 3 &&
            dd.segs[0].rows[1].cells[0].text == "窗口" &&
            dd.segs[0].rows[1].cells[2].text == "Form" &&
            dd.segs[0].rows[1].cells[3].text.find("窗口组件型") != std::string::npos &&
            dd.segs[1].rows.size() == 2 &&
            dd.segs[1].rows[1].cells[0].text == "左边" &&
            dd.segs[1].rows[1].cells[1].text == "整数型" &&
            dd.segs[2].rows.size() == 2 &&
            dd.segs[2].rows[1].kind == 3 &&
            dd.segs[2].rows[1].cells[0].text == "_创建完毕" &&
            dd.segs[3].rows.size() == 2 &&
            dd.segs[3].rows[1].cells[0].text == "　　来源" &&
            dd.segs[3].rows[1].cells[1].text == "整数型";

        const auto rd = build_hint_table_doc(
            "    支持库名称及版本：系统核心支持库 （5.9版）\n"
            "    所支持语言：中文(GBK)\n"
            "    核心库说明\n"
            "    本库为易语言系统的基本库之一，需要易系统5.9版本的支持。\n"
            "    操作系统需求： Windows\n"
            "    数字签名 (GUID)： {1234}\n"
            "    支持库文件名： krnln.fne\n"
            "----- 支持库的作者信息 -----\n"
            "作者姓名：张三\n");
        const bool root_ok = rd.segs.size() == 1 && rd.segs[0].rows.size() >= 6 &&
            rd.segs[0].rows[1].cells[0].text == "支持库名称" &&
            rd.segs[0].rows[1].cells[1].text == "系统核心支持库" &&
            rd.segs[0].rows[2].cells[0].text == "版本" &&
            rd.segs[0].rows[2].cells[1].text == "5.9" &&
            rd.segs[0].rows.back().cells[0].text == "作者姓名" &&
            rd.segs[0].rows.back().cells[1].text == "张三";

        const auto gd = build_hint_table_doc("    随便一段不认识的多行文本\n    第二行\n");
        const bool gen_ok = gd.segs.size() == 1 && gd.segs[0].rows.size() == 2;

        req(cmd_ok, "提示表格化：命令提示解析为三段四列表格（子程序/所属/参数）");
        req(const_ok, "提示表格化：常量提示解析为五列表格");
        req(prop_ok, "提示表格化：成员属性提示解析为五列表格");
        req(dt_ok, "提示表格化：数据类型提示解析为摘要/成员/事件段");
        req(root_ok, "提示表格化：支持库根提示解析为两列表格");
        req(gen_ok, "提示表格化：未知文本回退整行保留");

        // 真实结构构建（SignatureHelpResult → 三段四列，参数来自结构字段，不靠文本解析）
        core::SignatureHelpResult sig;
        sig.active = true;
        sig.callee_name = "计算单向棋形和得分";
        sig.return_type = "单向棋形";
        sig.kind_tag = "子程序";
        core::SignatureParam p0;
        p0.name = "参棋形数组";
        p0.type_name = "整数型";
        p0.flags = "数组";
        p0.remark = "棋盘上的棋形数组";
        core::SignatureParam p1;
        p1.name = "左";
        p1.type_name = "整数型";
        p1.optional = true;
        sig.params.push_back(p0);
        sig.params.push_back(p1);
        const auto sd = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集",
                                                   "计算棋步在棋盘上的某一方向上的得分", /*is_public=*/true);
        // 动态列：无参考、有可空/数组、公开 → 参数列 参数名|类型|可空|数组|备注；子程序行 子程序名|返回值类型|公开|备注(跨2列)
        const bool sig_ok = sd.fixed_cols == 4 && sd.segs.size() == 3 &&
            sd.segs[0].rows.size() == 2 &&
            sd.segs[0].rows[0].cells.size() == 4 &&
            sd.segs[0].rows[0].cells[0].text == "子程序名" &&
            sd.segs[0].rows[0].cells[2].text == "公开" &&
            sd.segs[0].rows[0].cells[3].span == 2 &&
            sd.segs[0].rows[1].cells[0].text == "计算单向棋形和得分" &&
            sd.segs[0].rows[1].cells[1].text == "单向棋形" &&
            sd.segs[0].rows[1].cells[2].text == "√" &&
            sd.segs[1].rows[1].cells[0].text == "—" &&
            sd.segs[1].rows[1].cells[2].text == "程序集: 启动窗口程序集" &&
            sd.segs[1].rows[1].cells[2].span == 3 &&
            sd.segs[2].rows.size() == 3 &&
            sd.segs[2].rows[0].cells.size() == 5 &&
            sd.segs[2].rows[0].cells[2].text == "可空" &&
            sd.segs[2].rows[0].cells[3].text == "数组" &&
            sd.segs[2].rows[1].cells[0].text == "参棋形数组" &&
            sd.segs[2].rows[1].cells[1].text == "整数型" &&
            sd.segs[2].rows[1].cells[2].text.empty() &&
            sd.segs[2].rows[1].cells[3].text == "√" &&
            sd.segs[2].rows[1].cells[4].text == "棋盘上的棋形数组。" &&
            sd.segs[2].rows[2].cells[0].text == "左" &&
            sd.segs[2].rows[2].cells[2].text == "√" &&
            sd.segs[2].rows[2].cells[3].text.empty();
        req(sig_ok, "提示表格化：签名结构动态列（公开/可空/数组，无参考列）");
        // 属性名/属性值列：有值才出现；公开且无参数属性列时单独占一个属性列
        sig.attr_name = "隐藏";
        sig.attr_value = "真";
        sig.params[0].attr_name = "列";
        sig.params[0].attr_value = "2";
        const auto sd2 = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集", "说明", /*is_public=*/false);
        const bool attr_ok = sd2.fixed_cols == 6 && sd2.segs[0].rows[0].cells.size() == 5 &&
            sd2.segs[0].rows[0].cells[2].text == "属性名" &&
            sd2.segs[0].rows[0].cells[3].text == "属性值" &&
            sd2.segs[0].rows[0].cells[4].span == 3 &&
            sd2.segs[0].rows[1].cells[2].text == "隐藏" &&
            sd2.segs[0].rows[1].cells[3].text == "真" &&
            sd2.segs[2].rows[0].cells.size() == 7 &&
            sd2.segs[2].rows[0].cells[4].text == "属性名" &&
            sd2.segs[2].rows[0].cells[5].text == "属性值" &&
            sd2.segs[2].rows[1].cells[4].text == "列" &&
            sd2.segs[2].rows[1].cells[5].text == "2" &&
            sd2.segs[2].rows[1].cells[6].text == "棋盘上的棋形数组。" &&
            sd2.segs[2].rows[2].cells[4].text.empty();
        req(attr_ok, "提示表格化：属性名/属性值列按真实数据出现");
        // 无公开、无参数属性列：子程序行 子程序名|返回值类型|备注(跨剩余列)
        sig.attr_name.clear(); sig.attr_value.clear();
        sig.params[0].attr_name.clear(); sig.params[0].attr_value.clear();
        const auto sd3 = core::build_sig_hint_table(sig, "程序集: 启动窗口程序集", "说明", /*is_public=*/false);
        const bool bare_ok = sd3.fixed_cols == 4 && sd3.segs[0].rows[0].cells.size() == 3 &&
            sd3.segs[0].rows[0].cells[1].text == "返回值类型" &&
            sd3.segs[0].rows[0].cells[2].text == "备注" &&
            sd3.segs[0].rows[0].cells[2].span == 3 &&
            sd3.segs[0].rows[1].cells.size() == 3 &&
            sd3.segs[0].rows[1].cells[2].span == 3;
        // 工程自定义符号表格：变量/参数、常量、数据类型（真实结构生成）
        {
            core::UserVarInfo vi;
            vi.name = "参棋形数组"; vi.type_text = "整数型"; vi.tag = "子程序参数";
            vi.owner_label = "子程序: 启动窗口程序集"; vi.is_ref = true; vi.is_array = true;
            vi.attr_name = "列"; vi.attr_value = "2"; vi.remark = "棋盘上的棋形数组。";
            const auto vd = core::build_user_var_table(vi);
            const bool var_ok = vd.fixed_cols == 6 && vd.segs.size() == 2 &&
                vd.segs[0].rows[0].cells.size() == 7 &&
                vd.segs[0].rows[0].cells[2].text == "参考" &&
                vd.segs[0].rows[0].cells[3].text == "数组" &&
                vd.segs[0].rows[0].cells[4].text == "属性名" &&
                vd.segs[0].rows[1].cells[2].text == "√" &&
                vd.segs[0].rows[1].cells[4].text == "列" &&
                vd.segs[0].rows[1].cells[6].text == "棋盘上的棋形数组。" &&
                vd.segs[1].rows.size() == 2 &&
                vd.segs[1].weights == vd.segs[0].weights &&
                vd.segs[1].rows[0].cells[0].text == "类型" &&
                vd.segs[1].rows[0].cells[1].text == "子程序参数" &&
                vd.segs[1].rows[0].cells[1].span == 6 &&
                vd.segs[1].rows[1].cells[0].text == "来源" &&
                vd.segs[1].rows[1].cells[1].text == "子程序: 启动窗口程序集" &&
                vd.segs[1].rows[1].cells[1].span == 6;
            req(var_ok, "提示表格化：工程变量/参数表格动态列");
            core::UserConstInfo ci;
            ci.name = "MAX_N"; ci.value = "100"; ci.is_public = true; ci.remark = "上限";
            ci.tag = "工程常量";
            const auto cd = core::build_user_constant_table(ci);
            const bool const_ok = cd.fixed_cols == 4 && cd.segs.size() == 2 &&
                cd.segs[0].rows[0].cells.size() == 5 &&
                cd.segs[0].rows[0].cells[1].text == "类型" &&
                cd.segs[0].rows[1].cells[1].text == "数值型" &&
                cd.segs[0].rows[1].cells[3].text == "√" &&
                cd.segs[0].rows[1].cells[4].text == "上限";
            req(const_ok, "提示表格化：工程常量表格（类型/值/公开/备注）");
            core::UserTypeInfo ti;
            ti.name = "棋步"; ti.remark = "一步棋"; ti.is_public = true; ti.tag = "自定义数据类型";
            core::UserTypeMember m1; m1.name = "横"; m1.type_text = "整数型"; m1.remark = "横坐标";
            core::UserTypeMember m2; m2.name = "纵"; m2.type_text = "整数型"; m2.is_array = true;
            ti.members = {m1, m2};
            const auto td = core::build_user_datatype_table(ti);
            const bool type_ok = td.fixed_cols == 3 && td.segs.size() == 2 &&
                td.segs[0].rows[1].cells[0].text == "棋步" &&
                td.segs[0].rows[1].cells[1].text == "√" &&
                td.segs[1].rows.size() == 3 &&
                td.segs[1].rows[1].cells[0].text == "横" &&
                td.segs[1].rows[2].cells[2].text == "√";
            req(type_ok, "提示表格化：自定义数据类型表格（摘要+成员）");
            // 真实路径：声明行请求（子程序/参数含属性名/属性值列）
            core::HoverTipRequest hr;
            hr.decl_kind = core::HoverDeclKind::Sub;
            hr.column = 0;
            hr.row_cells = {"计算单向棋形和得分", "单向棋形", "√", "启用条件", "123",
                            "计算棋步在棋盘上的某一方向上的得分"};
            const auto hrres = core::resolve_ide_hover_tip(hr);
            bool has_attr_col = false, attr_val_ok = false;
            if (!hrres.table_doc.segs.empty() && hrres.table_doc.segs[0].rows.size() >= 2) {
                const auto& h0 = hrres.table_doc.segs[0].rows[0];
                const auto& d0 = hrres.table_doc.segs[0].rows[1];
                for (size_t ci = 0; ci + 1 < h0.cells.size(); ++ci) {
                    if (h0.cells[ci].text == "属性名" && h0.cells[ci + 1].text == "属性值") {
                        has_attr_col = true;
                        attr_val_ok = d0.cells.size() > ci + 1 && d0.cells[ci].text == "启用条件" &&
                                      d0.cells[ci + 1].text == "123";
                    }
                }
            }
            req(has_attr_col && attr_val_ok, "提示表格化：子程序声明行属性名/属性值列进入提示表格");
            core::HoverTipRequest hr2;
            hr2.decl_kind = core::HoverDeclKind::Sub;
            hr2.column = 0;
            hr2.row_cells = {"获取用户详情", "JSON", "√", "异步", "真", "获取用户详情。"};
            hr2.sub_attrs = {{"异步", "真"}, {"可错误", "真"}};
            const auto hr2res = core::resolve_ide_hover_tip(hr2);
            bool two_attrs_ok = false;
            if (!hr2res.table_doc.segs.empty() && hr2res.table_doc.segs[0].rows.size() >= 3) {
                const auto& seg = hr2res.table_doc.segs[0];
                const auto& h0 = seg.rows[0];
                int attr_col = -1;
                for (size_t ci = 0; ci + 1 < h0.cells.size(); ++ci) {
                    if (h0.cells[ci].text == "属性名" && h0.cells[ci + 1].text == "属性值") attr_col = (int)ci;
                }
                if (attr_col >= 0) {
                    const auto& r1 = seg.rows[1];
                    const auto& r2 = seg.rows[2];
                    two_attrs_ok = r1.cells[(size_t)attr_col].text == "异步" && r1.cells[(size_t)attr_col + 1].text == "真" &&
                                   r2.cells[(size_t)attr_col].text == "可错误" && r2.cells[(size_t)attr_col + 1].text == "真";
                }
            }
            req(two_attrs_ok, "提示表格化：子程序多条属性（异步/可错误）逐行绘制");
            core::HoverTipRequest pr;
            pr.decl_kind = core::HoverDeclKind::Param;
            pr.column = 0;
            pr.row_cells = {"参棋步", "棋步", "", "列", "2", "棋盘上的一步棋"};
            const auto prres = core::resolve_ide_hover_tip(pr);
            bool pattr_ok = false;
            if (!prres.table_doc.segs.empty() && prres.table_doc.segs[0].rows.size() >= 2) {
                const auto& h0 = prres.table_doc.segs[0].rows[0];
                const auto& d0 = prres.table_doc.segs[0].rows[1];
                for (size_t ci = 0; ci + 1 < h0.cells.size(); ++ci) {
                    if (h0.cells[ci].text == "属性名" && h0.cells[ci + 1].text == "属性值") {
                        pattr_ok = d0.cells.size() > ci + 1 && d0.cells[ci].text == "列" &&
                                   d0.cells[ci + 1].text == "2";
                    }
                }
            }
            req(pattr_ok, "提示表格化：参数声明行属性名/属性值列进入提示表格");
            const auto compd = core::build_user_component_table("海龟画板", "图形组件", "_启动窗口", "窗口内的可视化组件。");
            const bool comp_ok = compd.fixed_cols == 3 && compd.segs.size() == 1 &&
                compd.segs[0].rows[0].cells.size() == 4 &&
                compd.segs[0].rows[1].cells[0].text == "海龟画板" &&
                compd.segs[0].rows[1].cells[2].text == "_启动窗口";
            req(comp_ok, "提示表格化：窗口组件表格（组件名/类型/所属窗口/备注）");
            core::UserVarInfo vi2;
            vi2.name = "id"; vi2.type_text = "整数型"; vi2.tag = "子程序参数"; vi2.remark = "备注";
            vi2.attrs = {{"路径参数", "id"}, {"请求头", "\"123123213\""}};
            const auto v2d = core::build_user_var_table(vi2);
            bool multi_var_attr_ok = false;
            if (!v2d.segs.empty() && v2d.segs[0].rows.size() >= 3) {
                const auto& h0 = v2d.segs[0].rows[0];
                const auto& r1 = v2d.segs[0].rows[1];
                const auto& r2 = v2d.segs[0].rows[2];
                for (size_t ci = 0; ci + 1 < h0.cells.size(); ++ci) {
                    if (h0.cells[ci].text == "属性名" && h0.cells[ci + 1].text == "属性值") {
                        multi_var_attr_ok = r1.cells[ci].text == "路径参数" && r1.cells[ci + 1].text == "id" &&
                                            r2.cells[ci].text == "请求头" && r2.cells[ci + 1].text == "\"123123213\"";
                    }
                }
            }
            req(multi_var_attr_ok, "提示表格化：参数多条属性逐行绘制（路径参数/请求头）");
            const auto atd = core::build_user_attr_table("可错误", "真");
            req(atd.fixed_cols == 1 && atd.segs.size() == 1 && atd.segs[0].rows.size() == 2 &&
                atd.segs[0].rows[0].cells[0].text == "属性名" && atd.segs[0].rows[0].cells[1].text == "属性值" &&
                atd.segs[0].rows[1].cells[0].text == "可错误" && atd.segs[0].rows[1].cells[1].text == "真",
                "提示表格化：单条属性表格（属性名|属性值）");
        }

        // 支持库树双击仅展开/折叠 + 程序树 .ec 模块公开符号子树与表格提示
        {
            namespace fs = std::filesystem;
            const fs::path real_jy = core::utf8_to_fs_path("ecom/精易模块[v11.1.5].ec");
            if (fs::is_regular_file(real_jy)) {
                IdeApp& a = app;
                const bool prev_loaded = a.has_loaded_project;
                const bool prev_empty = a.empty_workspace;
                const auto prev_doc = a.project_doc;
                core::IdeProjectDoc fresh_doc;
                (void)core::create_new_project(core::ProjectTemplateKind::WinForm, "模块树自检", {}, fresh_doc);
                a.project_doc = std::move(fresh_doc);
                a.has_loaded_project = true;
                a.empty_workspace = false;
                std::string merr;
                const bool added = core::add_module_reference(
                    a.project_doc.raw, core::fs_path_to_utf8(fs::absolute(real_jy)), "", merr);
                populate_program_tree(a);
                int32_t mod_root_id = -1;
                for (int32_t i = 0; i < static_cast<int32_t>(a.prog_model.nodes.size()); ++i) {
                    const auto& n = a.prog_model.nodes[static_cast<size_t>(i)];
                    if (n.node_kind == TreeNodeKind::ModuleRef && mod_root_id < 0) mod_root_id = i;
                }
                core::HintTableDoc d_root;
                const bool ok_root = mod_root_id >= 0 &&
                    a.prog_model.nodes[static_cast<size_t>(mod_root_id)].kids.empty() &&
                    a.prog_model.nodes[static_cast<size_t>(mod_root_id)].label.find(".ec") != std::string::npos &&
                    build_prog_module_node_doc(a, a.prog_model.nodes[static_cast<size_t>(mod_root_id)], &d_root);
                a.project_doc = prev_doc;
                a.has_loaded_project = prev_loaded;
                a.empty_workspace = prev_empty;
                populate_program_tree(a);
                req(added && ok_root,
                    "程序树 .ec 易模块仅保留模块节点、显示完整文件名与结构化表格提示");
            }
        }
    }

    // 属性框（非编辑态与行内编辑态）及长文本/常量导入对话框右键复制回归
    {
        auto read_clip = [](alg_window w) -> std::string {
            if (!w) return {};
            const int32_t n = alg_clipboard_get_text(w, nullptr, 0);
            if (n <= 0) return {};
            std::string s(static_cast<size_t>(n), '\0');
            const int32_t got = alg_clipboard_get_text(w, s.data(), n + 1);
            if (got <= 0) return {};
            s.resize(static_cast<size_t>(got));
            return s;
        };

        // 1) 属性框右键：非编辑态右键复制属性值 + 行内编辑态右键保持编辑框打开 + Esc 归还焦点
        if (app.prop_grid && algui_prop_grid_row_count(app.prop_grid) > 0) {
            select_doc_tab(app, 0);
            algui_dock_select(app.dock, app.slot_prop);
            alg_window_inject_tick(app.window, 16.0f);
            algui_prop_grid_set_selected(app.prop_grid, 0);
            alg_rect rr{};
            bool prop_ctx_ok = algui_prop_grid_row_rect(app.prop_grid, 0, &rr) != 0;
            if (prop_ctx_ok) {
                (void)alg_clipboard_set_text(app.window, "__EMPTY__");
                alg_window_inject_right_click(app.window, rr.x + 24.0f, rr.y + rr.h * 0.5f);
                const bool menu_open = algui_popup_top() != 0 && app.ctx_menu != 0 &&
                                       algui_menu_item_count(app.ctx_menu) >= 3 &&
                                       std::strcmp(algui_menu_item_text(app.ctx_menu, 0), "复制属性值") == 0;
                // 第一项即“复制属性值”并默认高亮，回车触发复制
                alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
                const std::string copied = read_clip(app.window);
                const bool copied_ok = !copied.empty() && copied != "__EMPTY__" && algui_popup_top() == 0;

                // 行内编辑态右键菜单：不得因失焦提前提交关闭 edit_box，Esc 后焦点归还给 edit_box
                const bool began = algui_prop_grid_begin_edit(app.prop_grid, 0) != 0;
                alg_widget ed = algui_prop_grid_edit_box(app.prop_grid);
                bool inline_ok = began && ed != 0 && algui_prop_grid_editing_row(app.prop_grid) == 0;
                if (inline_ok) {
                    algui_edit_box_select_all(ed);
                    const alg_rect eb = alg_widget_get_bounds(ed);
                    alg_window_inject_right_click(app.window, eb.x + 12.0f, eb.y + eb.h * 0.5f);
                    const bool inline_open = algui_popup_top() != 0 &&
                                             algui_prop_grid_editing_row(app.prop_grid) == 0;
                    alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
                    const bool esc_restored = algui_popup_top() == 0 &&
                                              algui_prop_grid_editing_row(app.prop_grid) == 0 &&
                                              alg_window_focused_widget(app.window) == ed;
                    inline_ok = inline_open && esc_restored;
                    algui_prop_grid_cancel_edit(app.prop_grid);
                }
                prop_ctx_ok = menu_open && copied_ok && inline_ok;
            }
            req(prop_ctx_ok, "属性框右键菜单复制属性值、行内编辑保活与 Esc 归还焦点");
        }

        // 2) 长文本输入对话框（DLG 592）右键弹出于对话框自身窗口并支持复制选中文本
        {
            auto sess = open_long_text_dialog(app, false, nullptr, "长文本右键复制\n第二行");
            alg_widget memo = sess ? sess->find("lt_memo") : 0;
            bool lt_ok = sess && sess->win && memo != 0;
            if (lt_ok) {
                alg_window_inject_tick(sess->win, 16.0f);
                algui_edit_box_focus(memo);
                algui_edit_box_select_all(memo);
                (void)alg_clipboard_set_text(sess->win, "__BEFORE_LT__");
                const alg_rect mb = alg_widget_get_bounds(memo);
                alg_window_inject_right_click(sess->win, mb.x + 20.0f, mb.y + 20.0f);
                alg_widget top = algui_popup_top();
                const bool in_dlg_win = top != 0 && alg_widget_window(top) == sess->win;
                auto mit = app.win_ctx_menus.find(sess->win);
                const bool has_copy_all = mit != app.win_ctx_menus.end() && mit->second.menu != 0 &&
                                          algui_menu_item_count(mit->second.menu) >= 9;
                // 触发“复制”条目（通过导航到启用项后回车，或直接检查菜单存在并复制）
                if (in_dlg_win && has_copy_all) {
                    // 撤销(禁)/重做(禁)/分隔/剪切(启用,默认lead)/复制(下一项) -> Down + Enter
                    alg_window_inject_key_ex(sess->win, ALG_KEY_DOWN, 0, 0, 0);
                    alg_window_inject_key_ex(sess->win, ALG_KEY_ENTER, 0, 0, 0);
                }
                const std::string copied = read_clip(sess->win);
                if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());
                lt_ok = in_dlg_win && has_copy_all && copied == "长文本右键复制\n第二行" &&
                        alg_window_focused_widget(sess->win) == memo;
            }
            req(lt_ok, "长文本输入对话框右键菜单归属对话框窗口并支持复制");
        }

        // 3) 常量增强编辑对话框右键菜单（与自动编码导入共用对话框）
        {
            if (app.code_editor && algui_code_editor_row_count(app.code_editor) > 0) {
                auto csess = open_enhanced_constant_editor_dialog(app, app.code_editor, 0, false);
                alg_widget ed = csess ? csess->find("ce_text") : 0;
                bool ce_ok = csess && csess->win && ed != 0;
                if (ce_ok) {
                    alg_window_inject_tick(csess->win, 16.0f);
                    alg_widget_set_text(ed, "常量右键测试文本");
                    algui_edit_box_focus(ed);
                    algui_edit_box_select_all(ed);
                    (void)alg_clipboard_set_text(csess->win, "__BEFORE_CE__");
                    const alg_rect eb = alg_widget_get_bounds(ed);
                    alg_window_inject_right_click(csess->win, eb.x + 20.0f, eb.y + 20.0f);
                    alg_widget top = algui_popup_top();
                    const bool in_dlg_win = top != 0 && alg_widget_window(top) == csess->win;
                    if (in_dlg_win) {
                        // 默认高亮“剪切”，Down 一步到“复制”，Enter 触发复制
                        alg_window_inject_key_ex(csess->win, ALG_KEY_DOWN, 0, 0, 0);
                        alg_window_inject_key_ex(csess->win, ALG_KEY_ENTER, 0, 0, 0);
                    }
                    const std::string copied = read_clip(csess->win);
                    if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());
                    ce_ok = in_dlg_win && copied == "常量右键测试文本" &&
                            alg_window_focused_widget(csess->win) == ed;
                }
                req(ce_ok, "常量长文本编辑对话框右键菜单支持复制并归还焦点");
            }
        }
    }

    // 25. 支持库树点击子节点展开箭头不得误收起已选父节点，也不得点击自选子节点箭头后立刻回弹
    if (app.dock && app.slot_lib && app.lib_tree && app.window) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_lib, true).select(app.slot_lib);
        alg_window_inject_tick(app.window, 16.0f);
        int32_t parent_id = -1;
        int32_t child_id = -1;
        for (size_t i = 0; i < app.lib_model.nodes.size(); ++i) {
            const int32_t nid = static_cast<int32_t>(i);
            if (app.lib_model.nodes[i].parent == -1 && algui_tree_child_count(app.lib_tree, nid) > 0) {
                for (size_t j = 0; j < app.lib_model.nodes.size(); ++j) {
                    const int32_t cid = static_cast<int32_t>(j);
                    if (app.lib_model.nodes[j].parent == nid && algui_tree_child_count(app.lib_tree, cid) > 0) {
                        parent_id = nid;
                        child_id = cid;
                        break;
                    }
                }
                if (child_id >= 0) break;
            }
        }
        bool lib_chevron_ok = false;
        if (parent_id >= 0 && child_id >= 0) {
            algui_tree_collapse_all(app.lib_tree);
            algui_tree_expand(app.lib_tree, parent_id, 1);
            algui_tree_expand(app.lib_tree, child_id, 0);
            algui_tree_set_selected(app.lib_tree, parent_id);
            alg_window_inject_tick(app.window, 16.0f);
            alg_rect cb{};
            if (algui_tree_expand_rect(app.lib_tree, child_id, &cb)) {
                const float mx = cb.x + cb.w * 0.5f;
                const float my = cb.y + cb.h * 0.5f;
                alg_window_inject_mouse(app.window, 0, mx, my);
                alg_window_inject_mouse(app.window, 1, mx, my);
                alg_window_inject_mouse(app.window, 2, mx, my);
                const bool step1 = algui_tree_is_expanded(app.lib_tree, parent_id) == 1 &&
                                   algui_tree_is_expanded(app.lib_tree, child_id) == 1 &&
                                   algui_tree_selected(app.lib_tree) == parent_id;
                // 选中该子分类后点它自己的展开箭头应稳定收起，不再因 mouse-up activate 立刻回弹展开
                algui_tree_set_selected(app.lib_tree, child_id);
                alg_window_inject_tick(app.window, 16.0f);
                algui_tree_expand_rect(app.lib_tree, child_id, &cb);
                const float mx2 = cb.x + cb.w * 0.5f;
                const float my2 = cb.y + cb.h * 0.5f;
                alg_window_inject_mouse(app.window, 0, mx2, my2);
                alg_window_inject_mouse(app.window, 1, mx2, my2);
                alg_window_inject_mouse(app.window, 2, mx2, my2);
                const bool step2 = algui_tree_is_expanded(app.lib_tree, parent_id) == 1 &&
                                   algui_tree_is_expanded(app.lib_tree, child_id) == 0;
                lib_chevron_ok = step1 && step2;
            }
        }
        req(lib_chevron_ok, "支持库树点击子分类展开箭头不误折叠已选父节点且不回弹");
    }

    // 26. 代码编辑器中修改子程序/局部变量声明名时，所有同作用域引用自动同步更新
    if (app.code_editor && app.window) {
        select_doc_tab(app, 1);
        const std::string saved_src = export_code_editor_utf8(app.code_editor);
        const char* rename_src =
            ".版本 2\n"
            ".程序集 同步测试集\n"
            ".子程序 旧辅助函数, 整数型\n"
            ".参数 入参, 整数型\n"
            ".局部变量 旧局, 整数型\n"
            "旧局 ＝ 入参 ＋ 1\n"
            "返回 (旧局)\n"
            ".子程序 主调\n"
            ".局部变量 旧局, 整数型\n"
            "旧局 ＝ 旧辅助函数 (10)\n"
            "调试输出 (“旧辅助函数”, 旧局) ' 旧辅助函数 (99)\n";
        int32_t r_err = 0;
        bool sync_rename_ok = false;
        if (algui_code_editor_load_source(app.code_editor, rename_src, &r_err)) {
            int32_t sub_row = -1;
            int32_t loc_row = -1;
            const int32_t rc = algui_code_editor_row_count(app.code_editor);
            for (int32_t r = 0; r < rc; ++r) {
                const int32_t dk = algui_code_editor_row_decl_kind(app.code_editor, r);
                const char* ct = algui_code_editor_cell_text(app.code_editor, r, 0);
                if (dk == ALGUI_CODE_DECL_SUB && ct && std::strcmp(ct, "旧辅助函数") == 0) sub_row = r;
                if (dk == ALGUI_CODE_DECL_LOCAL && loc_row < 0 && ct && std::strcmp(ct, "旧局") == 0) loc_row = r;
            }
            if (sub_row >= 0 && loc_row >= 0) {
                // 改名子程序：旧辅助函数 -> 新辅助函数
                algui_code_editor_focus_cell(app.code_editor, sub_row, 0, 1);
                algui_code_editor_set_active_text(app.code_editor, "新辅助函数");
                alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
                const std::string after_sub = export_code_editor_utf8(app.code_editor);
                const bool sub_synced =
                    after_sub.find("旧局 ＝ 新辅助函数 (10)") != std::string::npos &&
                    after_sub.find("“旧辅助函数”") != std::string::npos &&
                    after_sub.find("' 旧辅助函数 (99)") != std::string::npos;

                // 改名第一个子程序的局部变量：旧局 -> 临时和（不影响“主调”里的同名旧局）
                algui_code_editor_focus_cell(app.code_editor, loc_row, 0, 1);
                algui_code_editor_set_active_text(app.code_editor, "临时和");
                alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
                const std::string after_loc = export_code_editor_utf8(app.code_editor);
                const bool loc_synced =
                    after_loc.find("临时和 ＝ 入参 ＋ 1") != std::string::npos &&
                    after_loc.find("返回 (临时和)") != std::string::npos &&
                    after_loc.find("旧局 ＝ 新辅助函数 (10)") != std::string::npos;
                sync_rename_ok = sub_synced && loc_synced;
            }
            if (!saved_src.empty()) {
                (void)algui_code_editor_load_source(app.code_editor, saved_src.c_str(), &r_err);
            }
        }
        req(sync_rename_ok, "代码页修改子程序/局部变量名时自动同步同作用域引用并保护字符串与注释");
    }

    // 27. 设计器右键「查看数据类型定义」精准定位左侧支持库树并自动展开该数据类型节点
    // 前序用例末尾关闭了无窗 Linux 工程回到空工作区，这里重新创建窗口工程以恢复完整工作区与 win32.fne
#ifdef _WIN32
    create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "自检窗口工程");
#else
    create_new_project_in_workspace(app, core::ProjectTemplateKind::LinuxConsole, "自检控制台工程");
#endif
    alg_window_inject_tick(app.window, 16.0f);

    if (app.dock && app.slot_lib && app.lib_tree && app.window) {
        std::string target_type = "窗口";
        if (!app.sdk_meta.find_type_by_name(target_type)) {
            for (const auto& nd : app.lib_model.nodes) {
                if (nd.hint_kind == 4 && !nd.kids.empty() && !nd.label.empty()) {
                    target_type = nd.label;
                    break;
                }
            }
        }
        algui::DockPane(app.dock).select(app.slot_prog);
        algui_tree_collapse_all(app.lib_tree);
        const bool loc_ok = locate_data_type_in_lib_tree(app, 0u, target_type);
        const int32_t sel_id = algui_tree_selected(app.lib_tree);
        const bool exp_ok = (sel_id >= 0 && algui_tree_is_expanded(app.lib_tree, sel_id) == 1);
        const bool dock_ok = (algui_dock_selected(app.dock, app.slot_lib) == app.slot_lib);
        const bool node_ok =
            loc_ok && sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size() &&
            app.lib_model.nodes[static_cast<size_t>(sel_id)].label == target_type &&
            app.lib_model.nodes[static_cast<size_t>(sel_id)].hint_kind == 4 &&
            exp_ok && dock_ok;
        if (!node_ok) {
            std::printf("  [diag #27] target=%s loc_ok=%d sel_id=%d label=%s hk=%d exp=%d dock_ok=%d\n",
                        target_type.c_str(), loc_ok ? 1 : 0, sel_id,
                        (sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size())
                            ? app.lib_model.nodes[static_cast<size_t>(sel_id)].label.c_str() : "<none>",
                        (sel_id >= 0 && static_cast<size_t>(sel_id) < app.lib_model.nodes.size())
                            ? app.lib_model.nodes[static_cast<size_t>(sel_id)].hint_kind : -1,
                        exp_ok ? 1 : 0, dock_ok ? 1 : 0);
        }
        req(node_ok, "设计器查看数据类型定义自动切到支持库树、选中并展开对应数据类型节点");
    }

    // 28. 原生 Diff 差异对比页签与 Git 云端配置/发布/克隆对话框无头挂载校验
    if (app.doc_tabs && app.window) {
        const size_t before_tabs = app.doc_list.size();
        DiffTabRequest dreq;
        dreq.key = "diff:selftest:demo";
        dreq.tab_title = "差异测试 · 主程序.ez";
        dreq.left_label = "HEAD (旧版)";
        dreq.right_label = "工作区 (新版)";
        dreq.left_text = ".版本 2\n.程序集 主程序\n调试输出 (“旧”)\n";
        dreq.right_text = ".版本 2\n.程序集 主程序\n调试输出 (“新”)\n";
        dreq.side_by_side = true;
        open_or_update_diff_tab(app, dreq);
        alg_window_inject_tick(app.window, 16.0f);
        const int32_t diff_idx = algui_tab_selected(app.doc_tabs);
        const bool diff_open_ok =
            app.doc_list.size() == before_tabs + 1 && diff_idx >= 0 &&
            static_cast<size_t>(diff_idx) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(diff_idx)].kind == DocTabInfo::Kind::Diff;
        // 同 key 原地刷新不重复新建页签
        dreq.side_by_side = false;
        open_or_update_diff_tab(app, dreq);
        const bool diff_reuse_ok = (app.doc_list.size() == before_tabs + 1);
        const bool diff_close_ok = close_doc_tab_at(app, diff_idx) && app.doc_list.size() == before_tabs;

        auto dlg_acc = open_git_accounts_dialog(app, false);
        auto dlg_pub = open_git_publish_dialog(app, false);
        auto dlg_cln = open_git_clone_dialog(app, false);
        const bool dlgs_ok =
            dlg_acc && dlg_acc->decl_doc.ok() && dlg_acc->decl_doc.warning_count() == 0 &&
            dlg_pub && dlg_pub->decl_doc.ok() && dlg_pub->decl_doc.warning_count() == 0 &&
            dlg_cln && dlg_cln->decl_doc.ok() && dlg_cln->decl_doc.warning_count() == 0;
        if (!(diff_open_ok && diff_reuse_ok && diff_close_ok && dlgs_ok)) {
            std::printf("  [diag #28] empty=%d open=%d reuse=%d close=%d diff_idx=%d tabs=%zu acc=%d(%d) pub=%d(%d) cln=%d(%d)\n",
                        app.empty_workspace ? 1 : 0, diff_open_ok ? 1 : 0, diff_reuse_ok ? 1 : 0,
                        diff_close_ok ? 1 : 0, diff_idx, app.doc_list.size(),
                        dlg_acc && dlg_acc->decl_doc.ok() ? 1 : 0, dlg_acc ? dlg_acc->decl_doc.warning_count() : -1,
                        dlg_pub && dlg_pub->decl_doc.ok() ? 1 : 0, dlg_pub ? dlg_pub->decl_doc.warning_count() : -1,
                        dlg_cln && dlg_cln->decl_doc.ok() ? 1 : 0, dlg_cln ? dlg_cln->decl_doc.warning_count() : -1);
        }
        req(diff_open_ok && diff_reuse_ok && diff_close_ok && dlgs_ok,
            "原生 Diff 对比页签开关/刷新与 GitHub/Gitee 云端对话框零诊断挂载");
    }
    app.project_doc.dirty = false;
    clear_all_doc_tabs_unsaved(app);
    close_current_project_cmd(app);

    std::printf("[easycore_ide] %s\n", ctx.ok ? "self-test OK" : "self-test FAILED");
    return ctx.ok ? 0 : 1;
}

int verify_e_directory(alg_widget editor, const char* dir_utf8) {
    namespace fs = std::filesystem;
    const fs::path root = core::utf8_to_fs_path(dir_utf8);
    if (!fs::exists(root)) return 1;
    int total = 0, parsed_ok = 0, editor_fail = 0;
    for (const auto& entry : fs::recursive_directory_iterator(root)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".e") continue;
        ++total;
        core::IdeProjectDoc doc;
        std::string err;
        if (!core::load_project_from_file(core::fs_path_to_utf8(entry.path()), "", doc, err)) continue;
        ++parsed_ok;
        auto check_page = [&](const std::string& src) {
            int32_t err_line = 0;
            if (!algui_code_editor_load_source(editor, src.c_str(), &err_line)) ++editor_fail;
        };
        for (size_t i = 0; i < doc.raw.program.assemblies.size(); ++i)
            check_page(ec::core::format_assembly_source(doc.raw, i));
        if (!doc.raw.program.globals.empty()) check_page(ec::core::format_globals_source(doc.raw));
        if (!doc.raw.program.dataTypes.empty()) check_page(ec::core::format_datatypes_source(doc.raw));
        if (!doc.raw.program.dllCommands.empty()) check_page(ec::core::format_dll_commands_source(doc.raw));
        if (!doc.raw.resource.constants.empty())
            check_page(ec::core::format_constants_source(doc.raw, edk::ids::ResourceKind::Constant));
    }
    std::printf("[verify-e] total=%d parsed_ok=%d editor_fail=%d\n", total, parsed_ok, editor_fail);
    return (total > 0 && parsed_ok == total && editor_fail == 0) ? 0 : 1;
}

int capture_feature_showcase_frames(IdeApp& app, const char* out_dir_utf8) {
    namespace fs = std::filesystem;
    if (!out_dir_utf8 || !out_dir_utf8[0] || !app.window) return 1;
    std::error_code ec;
    const fs::path out_dir = core::utf8_to_fs_path(out_dir_utf8);
    fs::create_directories(out_dir, ec);

    auto shot = [&](const char* name) {
        for (int i = 0; i < 3; ++i) alg_window_inject_tick(app.window, 16.0f);
        const std::string p = core::fs_path_to_utf8(out_dir / name);
        (void)alg_window_render_to_png(app.window, p.c_str(), 0, 0);
    };

#ifdef _WIN32
    if (app.fne_host.core_loaded() &&
        app.fne_host.find_scanned_index("win32") != static_cast<size_t>(-1)) {
        (void)apply_support_library_selection(
            app, {app.fne_host.core_stem(), "win32"}, false, false, nullptr, false);
        attach_native_form(app);
    }
#endif
    create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "OpenEasy26_Demo");
    app.light_theme = false;
    apply_ide_theme(app);
    apply_hint_view_mode(app, true, false);

    // ---- 1) e26 现代语法代码页 + 拼音智能提示 + 符号自动重命名同步 + 日夜主题 ----
    const char* e26_src =
        ".版本 2\n"
        ".程序集 订单服务\n"
        "    .属性 路由前缀, /api/v1\n\n"
        ".子程序 查询订单, JSON, 公开, 异步拉取订单明细\n"
        "    .属性 异步, 真\n"
        "    .属性 可错误, 真\n"
        ".参数 uid, 整数型\n"
        "    .属性 路径参数, id\n"
        "如果真 (uid ≤ 0)\n"
        "    返回错误 (“无效的用户编号”, 400)\n"
        "如果真结束\n"
        "异步延时 (30)\n"
        "返回 ({ \"uid\": uid, \"status\": \"ok\" })\n\n"
        ".子程序 后台写审计\n"
        "    .属性 异步, 真\n"
        ".参数 uid, 整数型\n"
        "异步延时 (10)\n\n"
        ".子程序 获取用户看板, JSON, 公开, 结构化并发聚合看板\n"
        "    .属性 异步, 真\n"
        "    .属性 可错误, 真\n"
        ".参数 uid, 整数型\n"
        ".局部变量 订单, JSON\n"
        ".局部变量 日志, 文本型\n"
        ".尝试\n"
        "    .并发 (3000)\n"
        "        订单 ＝ 查询订单 (uid)\n"
        "    .并发结束\n"
        "    异步 后台写审计 (uid)\n"
        "    日志 += “订单看板已就绪”\n"
        ".出错 (错误)\n"
        "    标准错误行 (错误.到文本 ())\n"
        ".尝试结束\n"
        "返回 (订单)\n";
    if (alg_widget ce = open_or_focus_code_tab(app, "code:e26_demo", "订单服务", CompIcon::CodeFile, e26_src, -1)) {
        if (app.dock && app.slot_prog) algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
        if (app.dock && app.slot_hint) algui::DockPane(app.dock).set_pane_visible(app.slot_hint, true).select(app.slot_hint);
        show_ide_hint(app, "e26 现代语法：@异步 无栈协程 · .并发 (3000) 结构化并发 · @可错误 / .尝试 .出错 · 一等 JSON 字面量 · 通用属性系统 (.属性)", false, true);
        shot("e26_01_code.png");

        // 在“日志 +=”下方演示拼音智能提示（yb -> 异步 / 异步延时）
        int32_t log_row = -1;
        int32_t sub_row = -1;
        const int32_t rc = algui_code_editor_row_count(ce);
        for (int32_t r = 0; r < rc; ++r) {
            const int32_t dk = algui_code_editor_row_decl_kind(ce, r);
            const char* ct = algui_code_editor_cell_text(ce, r, 0);
            if (dk == ALGUI_CODE_DECL_SUB && ct && std::strcmp(ct, "查询订单") == 0) sub_row = r;
            if (ct && std::strstr(ct, "日志 +=") != nullptr) log_row = r;
        }
        if (log_row >= 0) {
            algui_code_editor_focus_cell(ce, log_row, 0, 1);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            alg_window_inject_text(app.window, "yb");
            shot("e26_02_intellisense.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_DOWN, 0, 0, 0);
            shot("e26_03_intellisense_sel.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_ESCAPE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_BACKSPACE, 0, 0, 0);
        }
        // 自动同作用域符号重命名同步：查询订单 -> 拉取订单明细
        if (sub_row >= 0) {
            algui_code_editor_focus_cell(ce, sub_row, 0, 1);
            algui_code_editor_set_active_text(ce, "拉取订单明细");
            shot("e26_04_rename_edit.png");
            alg_window_inject_key_ex(app.window, ALG_KEY_TAB, 0, 0, 0);
            shot("e26_05_rename_synced.png");
        }
        // 亮色主题一镜对照
        app.light_theme = true;
        apply_ide_theme(app);
        shot("e26_06_light.png");
        app.light_theme = false;
        apply_ide_theme(app);
    }

    // ---- 2) 内置 Git 面板（真实本地仓库状态）+ 原生并排 / 行内 Diff 对比器 ----
    const fs::path demo_repo = out_dir / "_demo_git_repo";
    {
        fs::remove_all(demo_repo, ec);
        fs::create_directories(demo_repo / "src", ec);
        const std::string left_code =
            ".版本 2\n"
            ".程序集 订单服务\n\n"
            ".子程序 查询订单, 文本型, 公开\n"
            ".参数 uid, 整数型\n"
            "延时 (500)\n"
            "返回 (“旧同步实现”)\n\n"
            ".子程序 获取用户看板, 文本型, 公开\n"
            ".参数 uid, 整数型\n"
            ".局部变量 订单, 文本型\n"
            "订单 ＝ 查询订单 (uid)\n"
            "返回 (订单)\n";
        const std::string right_code =
            ".版本 2\n"
            ".程序集 订单服务\n"
            "    .属性 路由前缀, /api/v1\n\n"
            ".子程序 拉取订单明细, JSON, 公开\n"
            "    .属性 异步, 真\n"
            "    .属性 可错误, 真\n"
            ".参数 uid, 整数型\n"
            "    .属性 路径参数, id\n"
            "如果真 (uid ≤ 0)\n"
            "    返回错误 (“无效的用户编号”, 400)\n"
            "如果真结束\n"
            "异步延时 (30)\n"
            "返回 ({ \"uid\": uid, \"status\": \"ok\" })\n\n"
            ".子程序 获取用户看板, JSON, 公开\n"
            "    .属性 异步, 真\n"
            "    .属性 可错误, 真\n"
            ".参数 uid, 整数型\n"
            ".局部变量 订单, JSON\n"
            ".尝试\n"
            "    .并发 (3000)\n"
            "        订单 ＝ 拉取订单明细 (uid)\n"
            "    .并发结束\n"
            "    异步 后台写审计 (uid)\n"
            ".出错 (错误)\n"
            "    标准错误行 (错误.到文本 ())\n"
            ".尝试结束\n"
            "返回 (订单)\n";
        auto write_text = [](const fs::path& p, const std::string& s) {
            std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
            ofs.write(s.data(), static_cast<std::streamsize>(s.size()));
        };
        write_text(demo_repo / "OpenEasy26_Demo.eproj", "{\"schema\":1,\"name\":\"OpenEasy26_Demo\",\"target\":\"WinForm\"}\n");
        write_text(demo_repo / "src" / core::utf8_to_fs_path("订单服务.ez"), left_code);
        write_text(demo_repo / "src" / core::utf8_to_fs_path("主窗口.ui.ez"), "@后端: win32\n窗口 _启动窗口 {\n    标题: \"OpenEasy26_Demo\"\n}\n");
        const std::string repo_utf8 = core::fs_path_to_utf8(demo_repo);
        (void)core::git_init_repo(repo_utf8, true, "main");
        (void)core::git_set_identity(repo_utf8, false, "OpenEasy", "dev@openeasy.local");
        (void)core::git_stage_all(repo_utf8);
        (void)core::git_commit(repo_utf8, "初始化 e26 订单服务工程");
        (void)core::git_set_remote(repo_utf8, "origin", "https://gitee.com/AlongsCode/OpenEasy26-Demo.git");
        (void)core::git_set_remote(repo_utf8, "github", "https://github.com/AlongsCode/OpenEasy26-Demo.git");
        // 制造工作区未暂存修改，供 Git 面板实时展示更改文件与双推按钮
        write_text(demo_repo / "src" / core::utf8_to_fs_path("订单服务.ez"), right_code);
        write_text(demo_repo / "src" / core::utf8_to_fs_path("用户类型.type.ez"),
                   ".版本 2\n.数据类型 用户, 公开\n    .成员 姓名, 文本型\n        .属性 JSON名, user_name\n");

        const std::string saved_proj_path = app.project_doc.path_utf8;
        const auto saved_proj_fmt = app.project_doc.project_format;
        app.project_doc.path_utf8 = core::fs_path_to_utf8(demo_repo / "OpenEasy26_Demo.eproj");
        app.project_doc.project_format = core::ProjectFormat::EzDir;

        if (app.dock && app.slot_git) {
            show_git_panel(app);
            refresh_git_panel_status(app, true);
            for (int i = 0; i < 40; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                alg_engine_pump(app.engine, nullptr);
                alg_window_inject_tick(app.window, 16.0f);
            }
            shot("git_01_panel.png");
        }
        if (app.doc_tabs) {
            DiffTabRequest dreq;
            dreq.key = "diff:showcase:order";
            dreq.tab_title = "差异对比 · 订单服务.ez";
            dreq.left_label = "HEAD (main) · src/订单服务.ez";
            dreq.right_label = "工作区 (未暂存) · src/订单服务.ez";
            dreq.left_text = left_code;
            dreq.right_text = right_code;
            dreq.side_by_side = true;
            dreq.on_apply_right_text = [](const std::string&) { return true; };
            dreq.on_revert_whole_file = []() {};
            open_or_update_diff_tab(app, dreq);
            shot("git_02_diff_sbs.png");

            // 切至行内统一对比模式
            dreq.side_by_side = false;
            open_or_update_diff_tab(app, dreq);
            shot("git_03_diff_inline.png");

            // 亮色主题并排对比
            dreq.side_by_side = true;
            open_or_update_diff_tab(app, dreq);
            app.light_theme = true;
            apply_ide_theme(app);
            shot("git_04_diff_light.png");

            const int32_t diff_idx = algui_tab_selected(app.doc_tabs);
            (void)close_doc_tab_at(app, diff_idx);
            app.light_theme = false;
            apply_ide_theme(app);
        }
        app.project_doc.path_utf8 = saved_proj_path;
        app.project_doc.project_format = saved_proj_fmt;
        fs::remove_all(demo_repo, ec);
    }

    // ---- 3) 窗体设计器右键「A.查看数据类型定义」→ 支持库树精准定位展开 + 底部表格提示 + .ui.ez 实时同步 ----
#ifdef _WIN32
    if (app.dock && app.slot_lib && app.slot_prog && app.designer_canvas) {
        select_doc_tab(app, 0);
        sync_win32_dsl_panel(app, true);
        algui::DockPane(app.dock).set_pane_visible(app.slot_prog, true).select(app.slot_prog);
        algui_tree_collapse_all(app.lib_tree);
        shot("loc_01_designer.png");

        // 在设计器画布中心弹出真实右键菜单（展示「A.查看数据类型定义  F1」）
        const alg_rect db = alg_widget_get_bounds(app.designer_canvas);
        alg_window_inject_right_click(app.window, db.x + db.w * 0.42f, db.y + db.h * 0.38f);
        shot("loc_02_rclick_menu.png");
        if (algui_popup_top() != 0) algui_popup_close(algui_popup_top());

        // 定位“窗口”数据类型并展开
        (void)locate_data_type_in_lib_tree(app, 0u, "窗口");
        shot("loc_03_located_form.png");

        // 定位“按钮”数据类型并展开
        (void)locate_data_type_in_lib_tree(app, 0u, "按钮");
        shot("loc_04_located_button.png");
    }
#endif

    app.project_doc.dirty = false;
    clear_all_doc_tabs_unsaved(app);
    close_current_project_cmd(app);
    std::printf("[capture-feature-frames] DONE -> %s\n", out_dir_utf8);
    return 0;
}

int verify_diag_projects(IdeApp& app, const std::string& paths) {
    app.suppress_mru_persist = false;
    auto pump = [&](int ms) {
        const int step = 25;
        for (int t = 0; t < ms; t += step) {
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            alg_engine_pump(app.engine, nullptr);
            alg_window_inject_tick(app.window, 16.0f);
        }
    };
    const std::vector<std::string> preferred_targets = {
        "窗口程序集_启动窗口", "窗口程序集_窗口_图标提取", "电脑配置", "窗口程序集_窗口6"
    };
    int failures = 0, tested_err = 0, tested_warn = 0, tested_jump = 0, token_ok = 0, token_bad = 0;
    size_t start = 0;
    std::vector<std::string> proj_paths;
    while (start <= paths.size()) {
        size_t bar = paths.find('|', start);
        if (bar == std::string::npos) bar = paths.size();
        if (bar > start) proj_paths.push_back(paths.substr(start, bar - start));
        start = bar + 1;
    }
    for (const auto& proj : proj_paths) {
        request_open_eproject(app, proj, false);
        for (int i = 0; i < 600 && !(app.project_doc.loaded && app.doc_tabs); ++i) pump(25);
        if (!app.project_doc.loaded) {
            ++failures;
            continue;
        }
        const auto& asms = app.project_doc.raw.program.assemblies;
        bool has_preferred = false;
        for (const auto& a : asms) {
            if (std::find(preferred_targets.begin(), preferred_targets.end(), a.name) != preferred_targets.end()) {
                has_preferred = true;
                break;
            }
        }
        for (size_t ai = 0; ai < asms.size(); ++ai) {
            const std::string aname = asms[ai].name;
            if (has_preferred &&
                std::find(preferred_targets.begin(), preferred_targets.end(), aname) == preferred_targets.end()) {
                continue;
            }
            const std::string key = (ai == 0) ? "code:main" : ("code:asm:" + std::to_string(ai));
            open_doc_by_key(app, key, static_cast<int32_t>(ai));
            pump(300);
            const DocTabInfo* tab = nullptr;
            for (const auto& dt : app.doc_list) {
                if (dt.kind == DocTabInfo::Kind::Code && dt.editor && dt.title == aname) { tab = &dt; break; }
            }
            if (!tab) {
                for (const auto& dt : app.doc_list) {
                    if (dt.kind == DocTabInfo::Kind::Code && dt.editor && dt.asm_index == static_cast<int32_t>(ai)) {
                        tab = &dt;
                        break;
                    }
                }
            }
            if (!tab) { ++failures; continue; }
            const std::string title = tab->title;
            refresh_code_tab_compile_diagnostics(app, *tab);
            bool got = false;
            const int wait_ticks = 500;
            for (int i = 0; i < wait_ticks; ++i) {
                pump(100);
                for (const auto& d : app.build_diagnostics) {
                    if (d.file == title && d.kind == 0) { got = true; break; }
                }
                if (got) break;
            }
            if (got) pump(300);
            else {
                for (const auto& d : app.build_diagnostics) if (d.file == title) got = true;
            }
            rebuild_error_list(app);
            int cnt_tab_e = 0, cnt_tab_w = 0, cnt_tab_jump = 0, cnt_tab_bad = 0;
            const int32_t rows = algui_list_view_row_count(app.err_list);
            for (int32_t r = 0; r < rows; ++r) {
                if (static_cast<size_t>(r) >= app.visible_diag_indices.size()) break;
                const size_t di = app.visible_diag_indices[static_cast<size_t>(r)];
                if (di >= app.build_diagnostics.size()) continue;
                const auto& d = app.build_diagnostics[di];
                if (d.file != title) continue;
                if (d.kind == 0) ++cnt_tab_e;
                else if (d.kind == 1) ++cnt_tab_w;
                const bool jumped = jump_to_error_diag(app, static_cast<size_t>(r), true);
                ++tested_jump;
                const int32_t sel = algui_tab_selected(app.doc_tabs);
                bool pos_ok = false;
                std::string cell;
                if (jumped && sel >= 0 && static_cast<size_t>(sel) < app.doc_list.size()) {
                    const auto& cur = app.doc_list[static_cast<size_t>(sel)];
                    if (cur.title == title && cur.editor) {
                        int32_t rr = -1, cc = -1;
                        algui_code_editor_active_cell(cur.editor, &rr, &cc);
                        const int32_t dl = error_diag_display_line(app, d);
                        pos_ok = (dl > 0 && rr == dl - 1);
                        if (const char* t = algui_code_editor_cell_text(cur.editor, rr, 0)) cell = t;
                        if (pos_ok) ++cnt_tab_jump;
                    }
                }
                if (!pos_ok) {
                    ++cnt_tab_bad;
                }
                // 内容校验：消息里任一“xxx”标识符应出现在目标行
                bool any_tok = false, tok_hit = false;
                for (size_t qp = d.message.find("\xE2\x80\x9C"); qp != std::string::npos;
                     qp = d.message.find("\xE2\x80\x9C", qp + 3)) {
                    const size_t qe = d.message.find("\xE2\x80\x9D", qp + 3);
                    if (qe == std::string::npos || qe <= qp + 3) break;
                    const std::string tok = d.message.substr(qp + 3, qe - qp - 3);
                    if (tok.find("窗口程序集") == 0 || tok == "标题") continue;
                    any_tok = true;
                    if (!cell.empty() && cell.find(tok) != std::string::npos) { tok_hit = true; break; }
                }
                if (any_tok) {
                    if (tok_hit) ++token_ok;
                    else {
                        ++token_bad;
                    }
                }
            }
            tested_err += cnt_tab_e; tested_warn += cnt_tab_w;
            failures += cnt_tab_bad;
        }
    }
    return failures == 0 && tested_jump > 0 ? 0 : 1;
}

} // namespace easycore_ide

#ifdef _WIN32
static LRESULT CALLBACK selftest_designer_frame_proc(HWND window, UINT msg, WPARAM wp, LPARAM lp,
                                                     UINT_PTR id, DWORD_PTR context) {
    if (msg == easycore_ide::fne_bridge::kDesignerFrameDirty) {
        auto& app = *reinterpret_cast<easycore_ide::IdeApp*>(context);
        if (!app.debug_ticker || !wp || wp != app.fne_host.bridge_pid()) return 0;
        easycore_ide::defer_ui_task(app, [&app, wp, form = static_cast<uint32_t>(lp)] {
            const auto index = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
            if (wp == app.fne_host.bridge_pid() && form == app.fne_host.active_form_id() &&
                index >= 0 && static_cast<size_t>(index) < app.doc_list.size() &&
                app.doc_list[index].kind == easycore_ide::DocTabInfo::Kind::Form)
                easycore_ide::refresh_designer_frame(app);
        });
        return 0;
    }
    if (msg == WM_NCDESTROY) ::RemoveWindowSubclass(window, selftest_designer_frame_proc, id);
    return ::DefSubclassProc(window, msg, wp, lp);
}
#endif

int main(int argc, char** argv) {
#ifdef _WIN32
    int count = 0;
    auto** wide = ::CommandLineToArgvW(::GetCommandLineW(), &count);
    std::vector<std::string> utf8_args;
    std::vector<char*> utf8_argv;
    if (wide) {
        for (int i = 0; i < count; ++i) utf8_args.push_back(easycore_ide::core::fs_path_to_utf8(wide[i]));
        ::LocalFree(wide);
        for (auto& a : utf8_args) utf8_argv.push_back(a.data());
        utf8_argv.push_back(nullptr);
        argc = count;
        argv = utf8_argv.data();
    }
#endif
    bool run_ui = false, run_e2e = false, run_nonwin = false, test_clipboard = true;
    const char* nonwin_shots = nullptr;
    const char* verify_e_dir = nullptr;
    const char* verify_diag = nullptr;
    const char* capture_frames_dir = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--self-test") == 0) run_ui = true;
        else if (std::strcmp(argv[i], "--verify-ide-e2e") == 0) run_e2e = true;
        else if (std::strcmp(argv[i], "--skip-clipboard") == 0) test_clipboard = false;
        else if (std::strcmp(argv[i], "--verify-nonwin") == 0) {
            run_nonwin = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') nonwin_shots = argv[++i];
        } else if (std::strcmp(argv[i], "--verify-e-dir") == 0 && i + 1 < argc) {
            verify_e_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--verify-diag-projects") == 0 && i + 1 < argc) {
            verify_diag = argv[++i];
        } else if (std::strcmp(argv[i], "--capture-feature-frames") == 0 && i + 1 < argc) {
            capture_frames_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--all") == 0) {
            run_ui = run_e2e = run_nonwin = true;
        }
    }
    if (!run_ui && !run_e2e && !run_nonwin && !verify_e_dir && !verify_diag && !capture_frames_dir) run_ui = true;

    alg_engine_desc ed{};
    ed.struct_size = sizeof(ed);
    ed.default_font_utf8 = ALGUI_EC_BODY_FONT_UTF8;
    ed.default_font_size = 12.0f;
    alg_engine engine = alg_engine_create(&ed);
    if (!engine) return 2;
    algui::Extras extras(engine);
    if (!extras.ok()) { alg_engine_destroy(engine); return 2; }

    auto reg_cls = [&](const char* name, size_t ud, uint32_t flags, alg_widget_proc proc) {
        alg_widget_class cls{sizeof(cls), name, static_cast<uint32_t>(ud), flags, ALG_CURSOR_ARROW, proc};
        alg_widget_class_register(engine, &cls);
    };
    reg_cls("easycore.designer", sizeof(easycore_ide::DesignerCanvasState),
            ALG_WCF_INTERACTIVE | ALG_WCF_FOCUSABLE, &easycore_ide::designer_canvas_proc);
    reg_cls("easycore.hint_table", sizeof(easycore_ide::HintTableState), 0, &easycore_ide::hint_table_proc);
    reg_cls("easycore.sig_tip", sizeof(easycore_ide::SignatureTipState), 0, &easycore_ide::signature_tip_proc);
    reg_cls("easycore.hover_tip", sizeof(easycore_ide::HoverTipState), 0, &easycore_ide::hover_tip_proc);
    reg_cls("easycore.debug_ticker", sizeof(easycore_ide::DebugTickerState), 0, &easycore_ide::debug_ticker_proc);
    reg_cls("easycore.debug_telemetry", sizeof(easycore_ide::DebugTelemetryWidgetState),
            ALG_WCF_INTERACTIVE, &easycore_ide::debug_telemetry_proc);
    {
        alg_widget_class cls{sizeof(cls), "easycore.theme_worm",
                             static_cast<uint32_t>(sizeof(easycore_ide::ThemeWormSwitcherState)),
                             ALG_WCF_INTERACTIVE, ALG_CURSOR_HAND, &easycore_ide::theme_worm_proc};
        alg_widget_class_register(engine, &cls);
    }

    alg_window_desc wd{};
    wd.struct_size = sizeof(wd);
    wd.width = 1360; wd.height = 760;
    wd.title_utf8 = "EasyLens SelfTest";
    wd.flags = ALG_WINDOW_RESIZABLE;
    alg_window win = alg_window_create(engine, &wd);
    if (!win) { alg_engine_destroy(engine); return 2; }

    easycore_ide::IdeApp app{};
    app.engine = engine;
    app.window = win;
    app.suppress_mru_persist = true;
#ifdef _WIN32
    if (auto hwnd = static_cast<HWND>(alg_window_native_handle(win));
        hwnd && ::SetWindowSubclass(hwnd, selftest_designer_frame_proc, 1, reinterpret_cast<DWORD_PTR>(&app))) {
        app.fne_host.set_designer_notify_window(reinterpret_cast<uintptr_t>(hwnd));
    }
#endif
    easycore_ide::build_ide(app, false, false, false);

    int rc = 0;
    if (!app.fne_host.core_loaded()) {
        std::fprintf(stderr, "[easy_ide_selftest] FATAL: 缺少 ERT 运行时: %s\n",
                     app.fne_init_error.empty() ? "未找到核心支持库" : app.fne_init_error.c_str());
        rc = 3;
    } else {
        if (verify_e_dir) rc = easycore_ide::verify_e_directory(app.code_editor, verify_e_dir);
        if (rc == 0 && verify_diag) rc = easycore_ide::verify_diag_projects(app, verify_diag);
        if (rc == 0 && capture_frames_dir) rc = easycore_ide::capture_feature_showcase_frames(app, capture_frames_dir);
        if (rc == 0 && run_ui) rc = easycore_ide::run_self_test(app);
        if (rc == 0 && run_e2e) rc = easycore_ide::run_ide_e2e_verify(app, test_clipboard);
        if (rc == 0 && run_nonwin) rc = easycore_ide::run_nonwin_projects_verify(app, nonwin_shots);
    }

    easycore_ide::shutdown_ai_panel(app);
    easycore_ide::shutdown_git_panel(app);
    easycore_ide::stop_mouse_gesture_timer(app);
    easycore_ide::stop_async_live_check(app);
    easycore_ide::stop_async_desktop_build(app);
    easycore_ide::stop_plugin_tool_host(app);
    easycore_ide::stop_async_probe_libraries(app);
    if (app.auto_save_timer) alg_timer_cancel(engine, app.auto_save_timer);
    (void)app.debug_session.stop();
    (void)app.run_session.stop();
    (void)app.android_build.request_stop();
    easycore_ide::universal::reset(app);
    app.fne_host.destroy_all_forms();
    if (app.designer_frame_img) alg_image_destroy(app.designer_frame_img);
    if (app.design_form) ec_design_form_destroy(app.design_form);
    app.decl_docs.clear();
    easycore_ide::destroy_code_backdrop_resources(app);
    alg_window_destroy(win);
    for (alg_image img : app.icons) if (img) alg_image_destroy(img);
    for (alg_image img : app.icons_light) if (img) alg_image_destroy(img);
    if (app.toolbar_atlas) alg_image_destroy(app.toolbar_atlas);
    alg_engine_destroy(engine);
    return rc;
}
