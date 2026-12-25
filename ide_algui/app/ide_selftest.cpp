#include "ide_selftest_common.hpp"
#include "ide_ai_panel.hpp"
#include "ide_universal_designer.hpp"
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
        "menu_editor", "sys_config", "program_config", "compile_cond",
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
        const bool sig_p2 = app.sig_help.is_visible() && app.sig_help.current().active_param == 2;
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
            const bool sp_exp = lx && std::string_view(lx) == "信息框 (, 0, , )" && app.sig_help.is_visible();
            alg_window_inject_text(app.window, "\"测试\"");
            // TODO(code_editor): algui auto_paren_commit 仅认 tail_sv==")"，预填 `, 0, , )` 后在首参位直接按 Enter 会拆行
            alg_window_inject_key_ex(app.window, ALG_KEY_END, 0, 0, 0);
            alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
            const char* c_ent = algui_code_editor_cell_text(app.code_editor, r0, 0);
            const bool ent_exp = c_ent && std::string_view(c_ent) == "信息框 (\"测试\", 0, , )";
            algui_code_editor_focus_cell(app.code_editor, r0 + 1, 0, 1);
            algui_code_editor_set_active_text(app.code_editor, "");
            alg_window_inject_text(app.window, "信息框");
            algui_code_editor_focus_cell(app.code_editor, r0, 0, 0);
            const char* c_blur = algui_code_editor_cell_text(app.code_editor, r0 + 1, 0);
            const bool blur_exp = c_blur && std::string_view(c_blur) == "信息框 (, 0, , )";
            req(sp_exp && ent_exp && blur_exp, "精准匹配 xxk 空格/回车/失焦自动补齐参数槽与默认值");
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
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--self-test") == 0) run_ui = true;
        else if (std::strcmp(argv[i], "--verify-ide-e2e") == 0) run_e2e = true;
        else if (std::strcmp(argv[i], "--skip-clipboard") == 0) test_clipboard = false;
        else if (std::strcmp(argv[i], "--verify-nonwin") == 0) {
            run_nonwin = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') nonwin_shots = argv[++i];
        } else if (std::strcmp(argv[i], "--verify-e-dir") == 0 && i + 1 < argc) {
            verify_e_dir = argv[++i];
        } else if (std::strcmp(argv[i], "--all") == 0) {
            run_ui = run_e2e = run_nonwin = true;
        }
    }
    if (!run_ui && !run_e2e && !run_nonwin && !verify_e_dir) run_ui = true;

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
    reg_cls("easycore.sig_tip", sizeof(easycore_ide::SignatureTipState), 0, &easycore_ide::signature_tip_proc);
    reg_cls("easycore.hover_tip", sizeof(easycore_ide::HoverTipState), 0, &easycore_ide::hover_tip_proc);
    reg_cls("easycore.debug_ticker", sizeof(easycore_ide::DebugTickerState), 0, &easycore_ide::debug_ticker_proc);
    reg_cls("easycore.debug_telemetry", sizeof(easycore_ide::DebugTelemetryWidgetState),
            ALG_WCF_INTERACTIVE, &easycore_ide::debug_telemetry_proc);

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
        if (rc == 0 && run_ui) rc = easycore_ide::run_self_test(app);
        if (rc == 0 && run_e2e) rc = easycore_ide::run_ide_e2e_verify(app, test_clipboard);
        if (rc == 0 && run_nonwin) rc = easycore_ide::run_nonwin_projects_verify(app, nonwin_shots);
    }

    easycore_ide::shutdown_ai_panel(app);
    easycore_ide::stop_mouse_gesture_timer(app);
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
