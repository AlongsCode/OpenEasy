#include "ide_selftest_common.hpp"
#ifdef _WIN32
#include <windows.h>
#include "../fne_bridge/fne_bridge_protocol.hpp"
#endif

namespace easycore_ide {

#ifdef _WIN32
static bool verify_idle_designer_paint(IdeApp& app) {
    const auto pid = app.fne_host.bridge_pid();
    auto sink = static_cast<HWND>(alg_window_native_handle(app.window));
    if (!pid || !sink) return false;
    HWND host = nullptr;
    while ((host = ::FindWindowExW(nullptr, host, L"EasyCoreFneOffscreenHost", nullptr))) {
        DWORD owner = 0;
        ::GetWindowThreadProcessId(host, &owner);
        if (owner == pid) break;
    }
    HWND form = host ? ::GetWindow(host, GW_CHILD) : nullptr;
    if (!form) return false;
    constexpr UINT dirty = fne_bridge::kDesignerFrameDirty;
    MSG msg{};
    while (::PeekMessageW(&msg, sink, dirty, dirty, PM_REMOVE)) {}
    refresh_designer_frame(app);
    const auto before = app.designer_frame_img;
    for (int i = 0; i < 4; ++i) ::InvalidateRect(form, nullptr, FALSE);
    const auto deadline = ::GetTickCount64() + 1500;
    while (!::PeekMessageW(&msg, sink, dirty, dirty, PM_REMOVE)) {
        const auto now = ::GetTickCount64();
        if (now >= deadline) return false;
        ::MsgWaitForMultipleObjectsEx(0, nullptr, static_cast<DWORD>(deadline - now), QS_POSTMESSAGE, 0);
    }
    if (msg.wParam != pid || static_cast<uint32_t>(msg.lParam) != app.fne_host.active_form_id()) return false;
    ::DispatchMessageW(&msg);
    alg_window_inject_tick(app.window, 16.0f);
    const auto after = app.designer_frame_img;
    alg_window_inject_tick(app.window, 16.0f);
    return before && after && before != after && after == app.designer_frame_img &&
           !::PeekMessageW(&msg, sink, dirty, dirty, PM_REMOVE);
}
#endif

int run_ide_e2e_verify(IdeApp& app, bool test_clipboard) {
    namespace fs = std::filesystem;
    selftest_detail::IdeVerifyContext ctx{"[verify-ide-e2e]"};
    auto& req = ctx;
    std::error_code ec;
    const fs::path temp_dir = fs::temp_directory_path(ec) / "easy_ide_algui_e2e";
    fs::remove_all(temp_dir, ec);
    fs::create_directories(temp_dir, ec);

    auto enabled = [&](int cmd) { return toolbar_command_enabled(cmd >= 101 ? app.align_toolbar : app.std_toolbar, cmd); };
    auto click_std = [&](int cmd) {
        for (int i = 0; i < algui_toolbar_count(app.std_toolbar); ++i) {
            if (algui_toolbar_item_command(app.std_toolbar, i) != cmd) continue;
            alg_rect r{};
            if (!algui_toolbar_item_rect(app.std_toolbar, i, &r)) return false;
            alg_window_inject_mouse(app.window, 1, r.x + r.w / 2, r.y + r.h / 2);
            alg_window_inject_mouse(app.window, 2, r.x + r.w / 2, r.y + r.h / 2);
            return true;
        }
        return false;
    };
    auto set_code = [&](const char* src) {
        int32_t ln = 0;
        if (!algui_code_editor_load_source(app.code_editor, src, &ln)) return false;
        mark_code_editor_unsaved(app, app.code_editor);
        return true;
    };

    // 空工作区工具条门控 -> 新建 WinForm -> 离屏重绘合并 -> 放置/复制/对齐/锁/调试只读/保存重载/32位桥崩溃自愈
    enter_empty_workspace(app);
    req(alg_widget_get_state(app.build_run_btn) == ALG_STATE_DISABLED && !enabled(3) && !enabled(13),
        "无工程时禁用构建与编辑工具条");

    const bool created_wf = create_new_project_in_workspace(app, core::ProjectTemplateKind::WinForm, "E2E窗口");
    req(created_wf && !app.project_doc.dirty && app.fne_host.live_units().size() == 1,
        "新建 WinForm 并挂载实时 32 位窗体");
#ifdef _WIN32
    req(verify_idle_designer_paint(app), "空闲沙盒合并多次重绘并仅刷新设计器一次");
#endif

    place_component_from_toolbox(app, "按钮");
    select_designer_units(app, {1}, 1);
    const bool cp_aln = click_std(5) && app.designer_clipboard.size() == 1 && enabled(6);
    execute_standard_toolbar_command(app, 6);
    select_designer_units(app, {1, 2}, 1);
    const bool aln2 = enabled(102) && !enabled(110);
    execute_standard_toolbar_command(app, 8);
    set_selected_units_locked(app, true);
    const bool lock_blk = !enabled(4) && click_std(4) && app.fne_host.live_units().size() == 2;
    set_selected_units_locked(app, false);
    set_debug_readonly(app, true);
    const bool dbg_ro = !enabled(4) && !enabled(6) && !nudge_selected_designer_units(app, 8, 0, false);
    set_debug_readonly(app, false);
    req(cp_aln && aln2 && lock_blk && dbg_ro, "设计器工具条复制粘贴、对齐门控、锁定与调试只读拦截");

    std::vector<FnePropertyItem> props;
    app.fne_host.read_unit_properties(1, props);
    for (const auto& p : props)
        if (p.name == "标题" && p.kind == edk::abi::PropertyKind::Text) {
            (void)app.fne_host.set_unit_property(1, p.index, "E2E确认按钮", ALGUI_PROP_COLOR_UNSET);
            break;
        }
    app.project_doc.raw.userInfo.author = "E2E作者";
    const std::string wf_e = core::fs_path_to_utf8(temp_dir / "e2e_winform.e");
    req(save_current_project(app, false, wf_e), "保存 WinForm .e");
    request_open_eproject(app, wf_e, false);
    bool cap_ok = false;
    if (app.fne_host.live_units().size() == 2) {
        props.clear(); app.fne_host.read_unit_properties(1, props);
        for (const auto& p : props) if (p.name == "标题" && p.value_utf8 == "E2E确认按钮") cap_ok = true;
    }
    req(cap_ok && app.project_doc.raw.userInfo.author == "E2E作者", "重载 .e 还原控件标题与工程元数据");

    if (app.fne_host.is_bridged()) {
        const uint32_t old_pid = app.fne_host.bridge_pid();
        std::string rerr;
        const bool rec = app.fne_host.simulate_bridge_crash_and_recover(rerr);
        refresh_designer_frame(app);
        bool survived = false;
        if (rec && app.fne_host.live_units().size() == 2) {
            props.clear(); app.fne_host.read_unit_properties(1, props);
            for (const auto& p : props) if (p.name == "标题" && p.value_utf8 == "E2E确认按钮") survived = true;
        }
        req(rec && app.fne_host.bridge_pid() != old_pid && app.fne_host.crash_recovery_count() >= 1 && survived,
            "32 位 FNE 桥崩溃隔离与无损自愈");
    }

    // easycl 动态/静态编译 WinForm + 新增控件免保存直接编译 + 10044 错误标红 + pending 事件保存/重载/预保存 + 实时 E1002/E1004 标红
    req(!core::resolve_easycl_path().empty(), "解析 easycl 路径");
    const auto r_wf_dyn = build_current_project(app, core::BuildMode::Dynamic, core::fs_path_to_utf8(temp_dir / "wf_dyn.exe"));
    const auto r_wf_sta = build_current_project(app, core::BuildMode::Static, core::fs_path_to_utf8(temp_dir / "wf_sta.exe"));
    req(r_wf_dyn.ok && r_wf_sta.ok, "WinForm 动态与静态编译均成功");

    open_default_unit_event(app, 1);
    select_doc_tab(app, 0);
    place_component_from_toolbox(app, "编辑框");
    select_doc_tab(app, 1);
    const bool fresh_ok = set_code(
        ".程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n"
        ".如果 (取文本右边 (编辑框1.内容, 3) ＝ “txt”)\n    信息框 (“对”)\n.否则\n    信息框 (“错”)\n.如果结束\n") &&
        build_current_project(app, core::BuildMode::Dynamic, core::fs_path_to_utf8(temp_dir / "win64" / "fresh.exe"), 1).ok;
    req(fresh_ok, "拖入新控件未先保存即可在 Win64 编译事件");

    (void)apply_support_library_selection(app, {app.fne_host.core_stem(), "spec"}, false, true, nullptr, false);
    set_code(".程序集 窗口程序集_启动窗口\n\n.子程序 __启动窗口_创建完毕\n.局部变量 字符串, 整数型\n字符串 ＝ “ABCD”\n调试输出 (取文本左边 (字符串, 2))\n");
    const auto inv = build_current_project(app, core::BuildMode::Dynamic, core::fs_path_to_utf8(temp_dir / "win64" / "bad.exe"), 1);
    const auto mm = std::find_if(inv.diagnostics.begin(), inv.diagnostics.end(), [](const auto& d) { return d.code == "10044"; });
    req(!inv.ok && mm != inv.diagnostics.end() && mm->line >= 1 &&
        (algui_code_editor_row_flags(app.code_editor, mm->line - 1) & ALGUI_CODE_ROW_ERROR) != 0,
        "类型不匹配产出 10044 并标红赋值行");
    (void)apply_support_library_selection(app, {app.fne_host.core_stem(), "win32"}, false, true, nullptr, false);

    // pending 事件保存/重载/编译前自动保存 + 实时信息框槽展开与非阻塞标红消除
    const auto draft_p = core::fs_path_to_utf8(temp_dir / "pending.e");
    set_code(".程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n.如果 (取文本右边 (编辑框2.内容, 3) ＝ “txt”)\n    信息框 (“对”)\n.否则\n    写到一半 (\n.如果结束\n");
    select_doc_tab(app, 0);
    const bool psaved = save_current_project(app, true, draft_p);
    request_open_eproject(app, draft_p, false);
    select_doc_tab(app, 1);
    const auto pfail = build_current_project(app, core::BuildMode::Dynamic, core::fs_path_to_utf8(temp_dir / "win64" / "p.exe"), 1);
    const bool old_auto = app.general_settings.save_before_build;
    app.general_settings.save_before_build = true;
    set_code(".程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n尚未完成 (123\n");
    (void)build_current_project(app, core::BuildMode::Dynamic);
    app.general_settings.save_before_build = old_auto;
    core::IdeProjectDoc on_disk; std::string lerr;
    req(psaved && !pfail.ok &&
        core::load_project_from_file(draft_p, "", on_disk, lerr) &&
        ec::core::format_assembly_source(on_disk.raw, 0, &app.sdk_meta).find("尚未完成 (123") != std::string::npos,
        "pending 语法错误事件可保存重载且构建前自动保存不丢稿");

    clear_error_list_cmd(app);
    set_code(".程序集 窗口程序集_启动窗口\n\n.子程序 _按钮1_被单击\n\n    \n    \n    \n    \n");
    const int32_t br = selftest_detail::find_editor_stmt_row(app.code_editor, "");
    algui_code_editor_focus_cell(app.code_editor, br, 0, 1);
    algui_code_editor_set_active_text(app.code_editor, "不存在命令 ()");
    alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
    const uint32_t f_err = algui_code_editor_row_flags(app.code_editor, br);
    algui_code_editor_focus_cell(app.code_editor, br, 0, 1);
    algui_code_editor_set_active_text(app.code_editor, "信息框 (\"a\", 0, , )");
    alg_window_inject_key_ex(app.window, ALG_KEY_ENTER, 0, 0, 0);
    const uint32_t f_clr = algui_code_editor_row_flags(app.code_editor, br);
    req((f_err & ALGUI_CODE_ROW_ERROR) != 0 && (f_clr & (ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING)) == 0,
        "实时非阻塞标红并在修正语句后自动清除");

    // WinConsole 编译运行验证 E2E_RESULT=42 + 全流程 Win32 交互调试器 E2E
    create_new_project_in_workspace(app, core::ProjectTemplateKind::WinConsole, "E2E控制台");
    auto load_tab = [&](const char* key, const char* src) {
        open_doc_by_key(app, key);
        if (alg_widget ed = app.active_code_editor()) {
            int32_t el = 0; algui_code_editor_load_source(ed, src, &el);
            for (auto& d : app.doc_list) if (d.editor == ed) d.dirty = true;
        }
    };
    load_tab("code:constants", ".版本 2\n.常量 基准增量, 10, 公开\n");
    load_tab("code:globals", ".版本 2\n.全局变量 全局偏置, 整数型, 公开\n");
    select_doc_tab(app, 1);
    set_code(
        ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 结果, 整数型\n"
        "全局偏置 ＝ 2\n结果 ＝ 计算和 (15, 15)\n"
        ".如果 (结果 ＝ 42)\n    标准输出 (1, \"E2E_RESULT=\" ＋ 到文本 (结果))\n.否则\n    标准输出 (1, \"WRONG\")\n.如果结束\n返回 (0)\n\n"
        ".子程序 计算和, 整数型, 公开\n.参数 甲, 整数型\n.参数 乙, 整数型\n.局部变量 合计, 整数型\n"
        "合计 ＝ 甲 ＋ 乙 ＋ #基准增量 ＋ 全局偏置\n返回 (合计)\n");
    const std::string con_e = core::fs_path_to_utf8(temp_dir / "e2e_con.e");
    const std::string con_exe = core::fs_path_to_utf8(temp_dir / "e2e_con.exe");
    req(save_current_project(app, false, con_e), "编译写回并保存控制台 .e");
    request_open_eproject(app, con_e, false);
    const auto r_con = build_current_project(app, core::BuildMode::Dynamic, con_exe);
    int32_t run_rc = -1; std::string run_out;
    const bool ran = r_con.ok && ec::platform::run_process_capture(
        con_exe, {}, core::fs_path_to_utf8(temp_dir), [&](const std::string& l) { run_out += l; }, run_rc);
    req(ran && run_rc == 0 && run_out.find("E2E_RESULT=42") != std::string::npos,
        "控制台 .e 编译运行产出 E2E_RESULT=42");

#ifdef _WIN32
    select_doc_tab(app, 1);
    const auto r_dbg = build_current_project(app, core::BuildMode::Debug);
    const int32_t call_r = selftest_detail::find_editor_stmt_row(app.code_editor, "计算和 (15, 15)");
    req(r_dbg.ok && call_r >= 0, "easycl --debug 生成可执行文件与 .debug.bin");
    if (r_dbg.ok && call_r >= 0) {
        algui_code_editor_focus_cell(app.code_editor, call_r, 0, 0);
        execute_standard_toolbar_command(app, 20); // 断点
        core::DebugStartOptions dopts;
        dopts.source_path_utf8 = app.project_doc.path_utf8;
        dopts.snapshot_path_utf8 = r_dbg.snapshot_path_utf8;
        dopts.executable_utf8 = r_dbg.output_path_utf8;
        dopts.working_dir_utf8 = project_working_directory_utf8(app);
        dopts.payload_path_utf8 = r_dbg.debug_payload_path_utf8;
        dopts.new_console = false;
        collect_all_ide_breakpoints(app, dopts.initial_breakpoints);
        std::string derr;
        const bool started = launch_debug_session(app, dopts, derr);
        if (started) {
            const bool p1 = app.debug_session.wait_for_paused(8000);
            poll_debug_session_events(app);
            const auto g_val = app.debug_session.evaluate("全局偏置");
            const auto w_val = app.debug_session.evaluate("全局偏置 + 40");
            const bool ro_ok = app.debug_readonly && algui_code_editor_readonly(app.code_editor) &&
                               !algui_code_editor_set_active_text(app.code_editor, "禁写");

            const bool p2 = debug_step_cmd(app, core::DebugStepMode::Into) && app.debug_session.wait_for_paused(8000);
            poll_debug_session_events(app);
            const bool in_callee = p2 && app.debug_frames.size() >= 2 && app.debug_frames[0].handler_name == "计算和" &&
                                   app.debug_session.evaluate("甲 + 乙 + 全局偏置").value_text == "32";

            // 切到调用方栈帧修改局部变量并拒绝过期快照
            select_debug_frame(app, 1);
            const auto deadline = ::GetTickCount64() + 2000;
            while (app.debug_view_frame != 1 && ::GetTickCount64() < deadline) { ::Sleep(2); poll_debug_session_events(app); }
            auto it_res = std::find_if(app.debug_variables.begin(), app.debug_variables.end(),
                [](const auto& v) { return v.name == "结果" && v.group == 2; });
            bool frame_write = false;
            if (it_res != app.debug_variables.end() && it_res->editable) {
                const auto snap_v = *it_res;
                frame_write = app.debug_session.set_variable(snap_v, "17", derr);
                const auto dl2 = ::GetTickCount64() + 2000;
                while (frame_write && (app.debug_variables.empty() || app.debug_variables.front().revision == snap_v.revision) &&
                       ::GetTickCount64() < dl2) { ::Sleep(2); poll_debug_session_events(app); }
                frame_write = frame_write && app.debug_session.evaluate("结果").value_text == "17" &&
                              !app.debug_session.set_variable(snap_v, "18", derr);
            }

            const bool p3 = debug_step_cmd(app, core::DebugStepMode::Over) && app.debug_session.wait_for_paused(8000);
            poll_debug_session_events(app);
            const bool over_ok = p3 && app.debug_session.evaluate("合计").value_text == "42";
            const bool p4 = debug_step_cmd(app, core::DebugStepMode::Out) && app.debug_session.wait_for_paused(8000);
            poll_debug_session_events(app);
            const bool out_ok = p4 && !app.debug_frames.empty() && app.debug_frames[0].handler_name == "_启动子程序" &&
                                app.debug_session.evaluate("结果").value_text == "42";
            const bool exited = run_current_project(app) && app.debug_session.wait_for_exit(8000);
            poll_debug_session_events(app);
            req(p1 && ro_ok && g_val.value_text == "2" && w_val.value_text == "42" &&
                in_callee && frame_write && over_ok && out_ok && exited && app.debug_session.exit_code() == 0 && !app.debug_readonly,
                "交互调试完整流程（断点/只读保护/求值/步入/改写调用帧/步过/步出/继续退出）");

            // break_at_entry + Ctrl+F5 强停
            core::DebugStartOptions sopts = dopts;
            sopts.initial_breakpoints.clear(); sopts.break_at_entry = true; sopts.stage_dir_to_cleanup = r_dbg.stage_dir_utf8;
            const bool s2 = launch_debug_session(app, sopts, derr) && app.debug_session.wait_for_paused(8000);
            poll_debug_session_events(app);
            stop_running_project(app);
            req(s2 && !app.debug_session.is_active() && !app.debug_readonly, "入口中断与 Ctrl+F5 强停清理");
        } else {
            req(false, "启动交互调试会话");
        }
        clear_all_breakpoints_cmd(app, app.code_editor);
    }
#endif

    if (test_clipboard) {
        alg_clipboard_set_text(app.window, "EasyCore_Clipboard_UTF8_测试");
        char cb[128]{};
        const int32_t n = alg_clipboard_get_text(app.window, cb, sizeof(cb));
        req(n > 0 && std::string_view(cb, n) == "EasyCore_Clipboard_UTF8_测试", "剪贴板 UTF-8 往返");
    }

    fs::remove_all(temp_dir, ec);
    std::printf("[verify-ide-e2e] RESULT=%s\n", ctx.ok ? "PASS" : "FAIL");
    return ctx.ok ? 0 : 1;
}

} // namespace easycore_ide
