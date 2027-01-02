#include "ide_debugger_ui_internal.hpp"
#include "dialogs_debug.h"
#include "dialogs_ide.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide {

// 调试器的行号和组件 ID 绑定到启动时的工程快照。暂停和单步期间仍保持只读。
void set_debug_readonly(IdeApp& app, bool locked) {
    auto& dbg = ensure_debug_subsystem(app);
    if (dbg.readonly == locked) return;
    dbg.readonly = locked;
    if (locked) {
        app.intellisense.hide();
        app.sig_help.hide();
        app.hover_tip.hide();
        disarm_toolbox_tool(app, true);
        if (app.prop_grid) algui_prop_grid_cancel_edit(app.prop_grid);
    }
    for (const auto& tab : app.doc_list) {
        if (tab.editor) algui_code_editor_set_readonly(tab.editor, locked || app.safe_view_only);
        if (tab.canvas) {
            auto* st = static_cast<DesignerCanvasState*>(alg_widget_user_data(tab.canvas));
            if (locked && st && st->magic == kDesignerMagic) {
                st->drag_handle = -1;
                st->drag_active = false;
                st->drag_preview_rects.clear();
                st->drag_group_start.clear();
            }
            alg_widget_invalidate(tab.canvas);
        }
    }
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, locked || app.safe_view_only);
    if (app.tb_list) alg_widget_set_enabled(app.tb_list, !locked);
    for (const auto& [menu, id] : app.edit_menu_items) {
        const int flags = algui_menu_item_flags(menu, id);
        algui_menu_set_item_flags(menu, id, locked ? flags | ALGUI_MENU_ITEM_DISABLED
                                                   : flags & ~ALGUI_MENU_ITEM_DISABLED);
    }
    if (app.fne_host.core_loaded()) {
        populate_fne_property_grid(app, app.selected_live_unit);
    } else if (app.prop_grid) {
        alg_widget_set_enabled(app.prop_grid, !locked);
    }
    sync_toolbar_state(app);
}

bool launch_debug_session(IdeApp& app, const core::DebugStartOptions& opts, std::string& error) {
    auto& dbg = ensure_debug_subsystem(app);
    if (!dbg.session.start(opts, error)) return false;
    reset_debug_telemetry(app, dbg.session.process_id(), true);
    poll_debug_telemetry(app, 500.0f);
    set_debug_readonly(app, true);
    arm_debug_ticker(app);
    return true;
}

void arm_debug_ticker(IdeApp& app) {
    auto* dbg = find_debug_subsystem(app);
    if (!dbg || !dbg->debug_ticker) return;
    dbg->debug_ticker_armed = true;
    alg_widget_request_frame(dbg->debug_ticker, 30.0f);
}


void poll_debug_session_events(IdeApp& app) {
    // 应用启动时的断点可能先于 ADB 启动确认到达。
    const bool android = app.android_build.active();
    if (android) poll_android_build(app);
    auto* dbg = find_debug_subsystem(app);
    if (!dbg) return;
    std::vector<core::DebugEvent> evs;
    dbg->session.poll_events(evs);
    if (!android && dbg->readonly && !dbg->session.is_active() && !app.run_session.is_alive()) {
        (void)app.run_session.stop(); // 进程已结束，释放句柄和本次调试的临时文件。
        set_debug_readonly(app, false);
        sync_status_and_title(app, "调试结束");
    }

    for (auto& ev : evs) {
        switch (ev.kind) {
            case core::DebugEvent::Kind::Output:
                log_out(app, ev.is_error ? ALG_CONSOLE_ERROR : ALG_CONSOLE_INFO, ev.text);
                if (ev.runtime_error && dbg->exec_handler) {
                    dbg->err_handler = dbg->exec_handler;
                    dbg->err_source = dbg->exec_source;
                }
                break;
            case core::DebugEvent::Kind::ProgramOutput: {
                // 一行一条日志；调试输出可能包含多行文本，拆开分别输出便于选择与滚动。
                size_t pos = 0;
                const std::string& t = ev.text;
                while (pos <= t.size()) {
                    const size_t nl = t.find('\n', pos);
                    const size_t end = nl == std::string::npos ? t.size() : nl;
                    std::string line = t.substr(pos, end - pos);
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    log_out(app, ALG_CONSOLE_NORMAL, line);
                    if (nl == std::string::npos) break;
                    pos = nl + 1;
                }
                break;
            }
            case core::DebugEvent::Kind::Stack: {
                const bool switched = dbg->view_tid && dbg->view_tid != ev.selected_tid;
                dbg->stop_tid = ev.stopped_tid;
                dbg->view_tid = ev.selected_tid;
                dbg->threads = std::move(ev.threads);
                dbg->frames = std::move(ev.frames);
                refresh_debug_stack_panel(app);
                if (switched && dbg->session.is_paused()) {
                    app.hover_tip.hide();
                    algui_list_view_set_selected(dbg->var_list, -1);
                    locate_view_frame(app);
                }
                break;
            }
            case core::DebugEvent::Kind::Variables: {
                const bool switched = ev.frame_index != dbg->view_frame;
                const auto* selected = switched ? nullptr : debug_row(app, algui_list_view_selected(dbg->var_list));
                dbg->view_frame = ev.frame_index;
                if (dbg->stk_list && (switched || ev.is_error)) {
                    const auto row = static_cast<int32_t>(ev.frame_index);
                    algui_list_view_set_selected(dbg->stk_list, row);
                    algui_list_view_scroll_to_row(dbg->stk_list, row);
                }
                if (switched && dbg->session.is_paused()) {
                    app.hover_tip.hide();
                    locate_view_frame(app);
                }
                dbg->variables.swap(ev.variables);
                refresh_debug_variables_panel(app, selected);
                refresh_debug_watches_panel(app);
                if (ev.is_error) {
                    sync_thread_selector(app);
                    log_out(app, ALG_CONSOLE_ERROR, ev.text);
                    show_ide_toast(app, ev.text, 2);
                }
                break;
            }
            case core::DebugEvent::Kind::Locate:
                if (ev.handler_id != 0u) {
                    // 若刚命中「执行到光标处」临时断点，且原行无持久断点，则自动撤销临时断点
                    if (dbg->target.rtc_handler == ev.handler_id && dbg->target.rtc_source == ev.stmt_offset) {
                        if (!dbg->target.rtc_keep_bp) {
                            (void)dbg->session.bind_breakpoint(dbg->target.rtc_handler, dbg->target.rtc_source, false);
                        }
                        dbg->target = {};
                    }
                    (void)locate_debug_source(app, ev.handler_id, ev.stmt_offset, true);
                    std::string sub_nm;
                    if (app.has_loaded_project) {
                        if (const auto* h = app.project_doc.raw.program.FindHandler(ev.handler_id)) sub_nm = h->name;
                    }
                    if (dbg->threads.size() > 1)
                        sub_nm = "线程 " + std::to_string(dbg->stop_tid) + "  ·  " + sub_nm;
                    sync_status_and_title(app, ("调试暂停: " + (sub_nm.empty() ? "源码断点" : sub_nm) +
                                                " (F5 继续 / F8 单步 / Shift+F8 步入 / Ctrl+F5 终止)").c_str());
                } else {
                    clear_all_exec_markers(app);
                    dbg->exec_handler = 0u;
                    dbg->exec_source = 0u;
                }
                break;
            case core::DebugEvent::Kind::State:
                if (ev.finished) {
                    clear_all_exec_markers(app);
                    dbg->exec_handler = 0u;
                    dbg->exec_source = 0u;
                    dbg->target = {};
                    clear_debug_stack(app);
                    dbg->variables.clear();
                    refresh_debug_variables_panel(app);
                    refresh_debug_watches_panel(app);
                    finish_debug_telemetry_session(app);
                    if (!android && effective_build_arch(app) != core::BuildArch::LinuxX64)
                        sync_status_and_title(app, ("调试结束 (退出码 " + std::to_string(ev.exit_code) + ")").c_str());
                } else if (ev.paused) {
                    dbg->telemetry.paused = true;
                    sync_variable_actions(app);
                    refresh_debug_watches_panel(app);
                    refresh_debug_telemetry_panel(app);
                } else if (ev.active) {
                    if (!dbg->frames.empty() || !dbg->threads.empty()) clear_debug_stack(app);
                    dbg->telemetry.paused = false;
                    sync_variable_actions(app);
                    if (dbg->telemetry.target_pid == 0u) {
                        dbg->telemetry.target_pid = dbg->session.process_id();
                    }
                    refresh_debug_watches_panel(app);
                    refresh_debug_telemetry_panel(app);
                    sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
                }
                break;
        }
    }
}


std::vector<std::string> split_debug_command_args(std::string_view cmd_utf8) {
    std::vector<std::string> out;
    size_t i = 0;
    const size_t n = cmd_utf8.size();
    auto is_ws = [](char c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    };
    while (i < n) {
        while (i < n && is_ws(cmd_utf8[i])) ++i;
        if (i >= n) break;
        std::string cur;
        bool in_quotes = false;
        bool saw_token = false;
        while (i < n) {
            const char c = cmd_utf8[i];
            if (!in_quotes && is_ws(c)) break;
            saw_token = true;
            if (c == '\\') {
                size_t bs = 0;
                while (i < n && cmd_utf8[i] == '\\') {
                    ++bs;
                    ++i;
                }
                if (i < n && cmd_utf8[i] == '"') {
                    cur.append(bs / 2u, '\\');
                    if ((bs & 1u) != 0u) {
                        cur.push_back('"');
                    } else {
                        in_quotes = !in_quotes;
                    }
                    ++i;
                } else {
                    cur.append(bs, '\\');
                }
            } else if (c == '"') {
                in_quotes = !in_quotes;
                ++i;
            } else {
                cur.push_back(c);
                ++i;
            }
        }
        if (saw_token) out.push_back(std::move(cur));
    }
    return out;
}

// .e-relative data files must resolve from the project directory, including
// while debugging an image staged under debug_out/session-*.
std::string project_working_directory_utf8(const IdeApp& app) {
    if (app.project_doc.path_utf8.empty()) return {};
    std::error_code ec;
    auto project_path = core::utf8_to_fs_path(app.project_doc.path_utf8);
    if (!project_path.is_absolute()) {
        const auto abs_path = std::filesystem::absolute(project_path, ec);
        if (!ec) project_path = abs_path;
        ec.clear();
    }
    if (!project_path.has_parent_path()) return {};
    const auto parent = project_path.parent_path();
    if (!std::filesystem::is_directory(parent, ec) || ec) return {};
    return core::fs_path_to_utf8(parent);
}


static bool launch_built_debug_target(IdeApp& app, const core::BuildResult& res) {
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(tgt)) {
        const bool is_harmony = (tgt == CT::HarmonyNativeApp);
        const std::string msg = is_harmony
            ? ("鸿蒙原生编译完成 (实验性)，输出 ArkTS 源码：" + res.output_path_utf8 +
               "（移动原生工程不支持桌面 F5 直接运行，请在 DevEco Studio 中打开并运行）")
            : ("安卓原生编译完成 (实验性)，输出 Kotlin 源码：" + res.output_path_utf8 +
               "（移动原生工程不支持桌面 F5 直接运行，请在 Android Studio 中打开并运行）");
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, (std::string("移动原生编译完成: ") + res.output_path_utf8).c_str());
        return true;
    }
    const std::vector<std::string> debug_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!debug_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "调试命令行参数 (" + std::to_string(debug_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }

    const bool is_console =
        tgt == CT::WindowsConsole ||
        tgt == CT::LinuxConsole ||
        (tgt == CT::WindowsDll && app.project_doc.raw.resource.forms.empty());
    // A running project opens its data files relative to the original .e, not
    // the temporary debug_out/session-* directory that holds the built image.
    const std::string project_working_dir = project_working_directory_utf8(app);
    const std::string working_dir = project_working_dir.empty()
        ? res.stage_dir_utf8 : project_working_dir;

    if (effective_build_arch(app) == core::BuildArch::LinuxX64) {
        auto opts = prepare_source_debug(app);
        opts.linux_target = true;
        std::string error, token;
        uint16_t port = 0;
        std::vector<std::string> args;
#ifdef _WIN32
        wchar_t system_dir[MAX_PATH]{};
        const auto size = GetSystemDirectoryW(system_dir, MAX_PATH);
        if (!size || size >= MAX_PATH) error = "无法定位 WSL 启动程序。";
        const auto launcher = core::fs_path_to_utf8(std::filesystem::path(system_dir) / L"wsl.exe");
        args = {"--cd", res.stage_dir_utf8, "--exec", "/usr/bin/env"};
#else
        const std::string launcher = "/usr/bin/env";
        std::error_code ec;
        std::filesystem::permissions(core::utf8_to_fs_path(res.output_path_utf8),
            std::filesystem::perms::owner_exec, std::filesystem::perm_options::add, ec);
        if (ec) error = "无法设置 Linux 程序的执行权限。";
#endif
        auto& dbg = ensure_debug_subsystem(app);
        if (error.empty() && dbg.session.start_remote(opts, app.project_doc.raw, port, token, error)) {
            const auto image = core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).filename());
            args.insert(args.end(), {"OE_DEBUG_TOKEN=" + token, "OE_DEBUG_PORT=" + std::to_string(port), "./" + image});
            args.insert(args.end(), debug_args.begin(), debug_args.end());
            if (app.run_session.start(launcher, res.stage_dir_utf8, is_console, res.stage_dir_utf8, error, args)) {
                check_initial_breakpoints(app, opts);
                set_debug_readonly(app, true);
                arm_debug_ticker(app);
                sync_status_and_title(app, "正在连接 Linux 源码调试器…");
                return true;
            }
            dbg.session.stop();
        }
        std::error_code ignored;
        std::filesystem::remove_all(core::utf8_to_fs_path(res.stage_dir_utf8), ignored);
        log_out(app, ALG_CONSOLE_ERROR, "启动 Linux 源码调试失败：" + error);
        sync_status_and_title(app, "Linux 调试启动失败");
        return false;
    }

    // 存在 easycl --debug 生成的 .debug.bin 时，启动完整源码级交互调试会话
#ifdef _WIN32
    if (!res.debug_payload_path_utf8.empty()) {
        auto opts = prepare_source_debug(app);
        opts.snapshot_path_utf8 = res.snapshot_path_utf8;
        opts.executable_utf8 = res.output_path_utf8;
        opts.working_dir_utf8 = working_dir;
        opts.payload_path_utf8 = res.debug_payload_path_utf8;
        opts.stage_dir_to_cleanup = res.stage_dir_utf8;
        opts.new_console = is_console;
        opts.args_utf8 = debug_args;

        std::string dbg_err;
        if (!launch_debug_session(app, opts, dbg_err)) {
            log_out(app, ALG_CONSOLE_ERROR, "启动源码调试器失败: " + dbg_err);
            sync_status_and_title(app, ("调试启动失败: " + dbg_err).c_str());
            return false;
        }
        check_initial_breakpoints(app, opts);
        log_out(app, ALG_CONSOLE_INFO,
                "已启动源码调试会话 (PID=" + std::to_string(ensure_debug_subsystem(app).session.process_id()) +
                ", 断点=" + std::to_string(opts.initial_breakpoints.size()) + "): " + res.output_path_utf8);
        sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
        return true;
    }
#endif
    std::string run_err;
    if (!app.run_session.start(res.output_path_utf8, working_dir, is_console,
                               res.stage_dir_utf8, run_err, debug_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动调试目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    set_debug_readonly(app, true);
    arm_debug_ticker(app);
    log_out(app, ALG_CONSOLE_INFO, "正在运行目标程序: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
}


bool start_debug_session_internal(IdeApp& app, bool break_at_entry,
                                  uint32_t rtc_handler, uint32_t rtc_source) {
    if (app.android_build.active()) {
        sync_status_and_title(app, "Android 任务运行中，按 Ctrl+F5 停止");
        return false;
    }
    if (is_desktop_build_active(app)) {
        log_out(app, ALG_CONSOLE_WARN, "正在编译工程，请等待当前编译完成。");
        return false;
    }
    auto& dbg = ensure_debug_subsystem(app);
    (void)dbg.session.stop();
    (void)app.run_session.stop();
    set_debug_readonly(app, false);
    if (app.general_settings.auto_clear_output_on_debug && app.out_console) {
        algui::Console(app.out_console).clear();
    }
    clear_all_exec_markers(app);
    dbg.err_handler = 0u;
    dbg.err_source = 0u;
    dbg.target = {break_at_entry, rtc_handler, rtc_source};

    // F5 可以在单元格或属性编辑框仍有焦点时触发。先提交输入，再生成快照。
    commit_active_input(app);
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (tgt == CT::WindowsModule) {
        log_out(app, ALG_CONSOLE_INFO, "易模块调试模式：将通过 Win32 调试载体编译并运行（保留 _临时子程序）。");
    } else if (tgt == CT::WindowsDll) {
        log_out(app, ALG_CONSOLE_INFO, "DLL 调试模式：将通过 Win32 调试载体编译并运行 _启动子程序。");
    }
    const auto project_guid = app.project_doc.raw.program.programGuid;
    const std::string project_path = app.project_doc.path_utf8;
    core::BuildResult res = build_current_project(app, core::BuildMode::Debug, {}, -1,
        [&app, break_at_entry, rtc_handler, rtc_source] {
            (void)start_debug_session_internal(app, break_at_entry, rtc_handler, rtc_source);
        },
        {},
        [&app, project_guid, project_path](const core::BuildResult& build_res) {
            if (!build_res.ok) return;
            if (!app.project_doc.loaded ||
                app.project_doc.raw.program.programGuid != project_guid ||
                app.project_doc.path_utf8 != project_path) {
                return;
            }
            (void)launch_built_debug_target(app, build_res);
        });
    if (res.queued) return true;
    if (!res.ok) return false;
    return launch_built_debug_target(app, res);
}


bool run_current_project(IdeApp& app) {
    auto& dbg = ensure_debug_subsystem(app);
    if (dbg.session.is_paused()) {
        if (dbg.session.resume()) {
            log_out(app, ALG_CONSOLE_INFO, "调试: 继续执行 (F5)");
            sync_status_and_title(app, "调试运行中 (Ctrl+F5 终止)");
            arm_debug_ticker(app);
            return true;
        }
        return false;
    }
    if (dbg.session.is_active()) {
        sync_status_and_title(app, "调试会话正在运行中（按 Ctrl+F5 终止）");
        return true;
    }
    return start_debug_session_internal(app, false);
}


static bool launch_built_linux_run_target(IdeApp& app, const core::BuildResult& res) {
#ifdef _WIN32
    log_out(app, ALG_CONSOLE_INFO,
            "Linux x64 交叉编译完成（按 F5 可通过 WSL 调试）: " +
            res.output_path_utf8);
    sync_status_and_title(app, ("Linux x64 交叉编译完成: " + res.output_path_utf8).c_str());
    return true;
#else
    std::string run_err;
    const std::vector<std::string> run_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!run_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "运行命令行参数 (" + std::to_string(run_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }
    std::string work_dir = project_working_directory_utf8(app);
    if (work_dir.empty()) {
        work_dir = core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).parent_path());
    }
    if (!app.run_session.start(res.output_path_utf8, work_dir, true, "", run_err, run_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动 Linux ELF 目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    log_out(app, ALG_CONSOLE_INFO, "已编译并启动 Linux x64 ELF: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
#endif
}

static bool launch_built_desktop_run_target(IdeApp& app, const core::BuildResult& res) {
    using CT = eobjparse::sections::CompileTarget;
    const auto tgt = app.project_doc.raw.systemInfo.target;
    if (eobjparse::sections::IsMobileNativeTarget(tgt)) {
        log_out(app, ALG_CONSOLE_INFO,
                "移动原生编译完成 (实验性)，输出源码：" + res.output_path_utf8);
        return true;
    }
    if (tgt == CT::WindowsDll || tgt == CT::WindowsModule || tgt == CT::LinuxModule) {
        log_out(app, ALG_CONSOLE_INFO,
                "快速编译完成（非调试编译产物为模块/DLL；如需调试运行请切换「调试」模式或按 F5）: " +
                res.output_path_utf8);
        return true;
    }
    const bool is_console = (tgt == CT::WindowsConsole || tgt == CT::LinuxConsole);
    const std::vector<std::string> run_args =
        split_debug_command_args(app.project_doc.raw.program.debugCommand);
    if (!run_args.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                "运行命令行参数 (" + std::to_string(run_args.size()) + "): " +
                app.project_doc.raw.program.debugCommand);
    }
    std::string run_err;
    std::string work_dir = project_working_directory_utf8(app);
    if (work_dir.empty())
        work_dir = !res.stage_dir_utf8.empty()
            ? res.stage_dir_utf8
            : core::fs_path_to_utf8(core::utf8_to_fs_path(res.output_path_utf8).parent_path());
    if (!app.run_session.start(res.output_path_utf8, work_dir, is_console, res.stage_dir_utf8, run_err, run_args)) {
        log_out(app, ALG_CONSOLE_ERROR, "启动编译目标失败: " + run_err);
        sync_status_and_title(app, ("启动失败: " + run_err).c_str());
        return false;
    }
    log_out(app, ALG_CONSOLE_INFO, "快速编译并启动目标程序: " + res.output_path_utf8);
    sync_status_and_title(app, ("运行中: " + res.output_path_utf8).c_str());
    return true;
}

bool run_with_build_toolbar(IdeApp& app) {
    if (is_debug_session_active(app)) return run_current_project(app);
    if (is_desktop_build_active(app)) {
        log_out(app, ALG_CONSOLE_WARN, "正在编译工程，请等待当前编译完成。");
        return false;
    }
    const auto resume_run = [&app] { (void)run_with_build_toolbar(app); };
    const core::BuildArch eff_arch = effective_build_arch(app);
    if (core::is_android_arch(eff_arch) || app.android_build.active() ||
        app.build_toolbar_mode == core::BuildMode::Debug) return run_current_project(app);
    const auto project_guid = app.project_doc.raw.program.programGuid;
    const std::string project_path = app.project_doc.path_utf8;
    if (eff_arch == core::BuildArch::LinuxX64) {
        (void)stop_debug_session(app);
        (void)app.run_session.stop();
        set_debug_readonly(app, false);
        const core::BuildResult res = build_current_project(app, core::BuildMode::Static, {}, 2, resume_run, {},
            [&app, project_guid, project_path](const core::BuildResult& build_res) {
                if (!build_res.ok) return;
                if (!app.project_doc.loaded ||
                    app.project_doc.raw.program.programGuid != project_guid ||
                    app.project_doc.path_utf8 != project_path) {
                    return;
                }
                (void)launch_built_linux_run_target(app, build_res);
            });
        if (res.queued) return true;
        if (!res.ok) return false;
        return launch_built_linux_run_target(app, res);
    }
    (void)stop_debug_session(app);
    (void)app.run_session.stop();
    set_debug_readonly(app, false);
    if (app.general_settings.auto_clear_output_on_debug && app.out_console) {
        algui::Console(app.out_console).clear();
    }
    const core::BuildResult res = build_current_project(app, app.build_toolbar_mode, {}, -1, resume_run, {},
        [&app, project_guid, project_path](const core::BuildResult& build_res) {
            if (!build_res.ok) return;
            if (!app.project_doc.loaded ||
                app.project_doc.raw.program.programGuid != project_guid ||
                app.project_doc.path_utf8 != project_path) {
                return;
            }
            (void)launch_built_desktop_run_target(app, build_res);
        });
    if (res.queued) return true;
    if (!res.ok) return false;
    return launch_built_desktop_run_target(app, res);
}


bool compile_with_build_toolbar(IdeApp& app) {
    if (core::is_android_arch(effective_build_arch(app)))
        return build_current_project(app, core::BuildMode::Static).queued;
    if (effective_build_arch(app) == core::BuildArch::LinuxX64) {
        const auto res = build_current_project(app, core::BuildMode::Static, {}, 2);
        return res.ok || res.queued;
    }
    const core::BuildMode mode = (app.build_toolbar_mode == core::BuildMode::Debug)
        ? core::BuildMode::Dynamic : app.build_toolbar_mode;
    const auto res = build_current_project(app, mode);
    return res.ok || res.queued;
}


void stop_running_project(IdeApp& app) {
    if (app.android_build.active()) {
        if (app.android_build.request_stop()) {
            arm_debug_ticker(app);
            sync_status_and_title(app, "正在停止 Android 任务…");
        } else {
            log_out(app, ALG_CONSOLE_ERROR, "无法写入 Android 停止信号，请检查临时目录。");
        }
        return;
    }
    auto& dbg = ensure_debug_subsystem(app);
    const bool stopped_dbg = dbg.session.stop();
    const bool stopped_run = app.run_session.stop();
    set_debug_readonly(app, false);
    const bool was_running = stopped_dbg || stopped_run;
    dbg.debug_ticker_armed = false;
    dbg.exec_handler = 0u;
    dbg.exec_source = 0u;
    dbg.target = {};
    clear_all_exec_markers(app);
    clear_debug_stack(app);
    dbg.variables.clear();
    refresh_debug_variables_panel(app);
    refresh_debug_watches_panel(app);
    finish_debug_telemetry_session(app);
    log_out(app, ALG_CONSOLE_INFO, was_running ? "调试: 已终止正在运行的目标进程" : "调试: 当前无运行中的进程");
    sync_status_and_title(app, was_running ? "已终止调试目标" : "就绪");
}


bool debug_step_cmd(IdeApp& app, core::DebugStepMode mode) {
    auto& dbg = ensure_debug_subsystem(app);
    if (dbg.session.can_step()) {
        const bool ok = dbg.session.step(mode);
        if (ok) {
            const char* label = (mode == core::DebugStepMode::Into) ? "单步跟踪进入 (Shift+F8)"
                              : (mode == core::DebugStepMode::Out)  ? "跟踪返回 (Ctrl+Shift+F8)"
                                                                    : "单步跟踪 (F8)";
            sync_status_and_title(app, label);
            arm_debug_ticker(app);
        }
        return ok;
    }
    if (!dbg.session.is_active() && mode != core::DebugStepMode::Out && app.has_loaded_project) {
        return start_debug_session_internal(app, true);
    }
    sync_status_and_title(app, "当前未暂停在源码位置，无法执行单步跟踪");
    return false;
}


bool debug_run_to_cursor_cmd(IdeApp& app) {
    alg_widget ed = app.active_code_editor();
    if (!ed || !app.has_loaded_project) {
        sync_status_and_title(app, "请先将光标定位到可执行的代码语句行");
        return false;
    }
    int32_t r = -1, c = 0;
    algui_code_editor_active_cell(ed, &r, &c);
    uint32_t hid = 0u, off = 0u;
    if (!resolve_code_row_to_source(app, ed, r, hid, off)) {
        sync_status_and_title(app, "当前光标行不是可执行语句，无法执行到光标处");
        return false;
    }
    auto& dbg = ensure_debug_subsystem(app);
    if (dbg.session.is_active()) {
        if (!dbg.session.can_step()) {
            sync_status_and_title(app, "程序未暂停，无法执行到光标处");
            return false;
        }
        const uint32_t mapped = check_debug_binding(app, hid, off);
        if (mapped == 0xFFFFFFFFu || !dbg.session.bind_breakpoint(hid, mapped, true)) {
            sync_status_and_title(app, "光标所在语句没有对应的可执行机器码");
            return false;
        }
        dbg.target.rtc_handler = hid;
        dbg.target.rtc_source = mapped;
        dbg.target.rtc_keep_bp = (algui_code_editor_row_flags(ed, r) & ALGUI_CODE_ROW_BREAKPOINT) != 0u;
        if (dbg.session.resume()) {
            sync_status_and_title(app, "执行到光标处...");
            arm_debug_ticker(app);
            return true;
        }
        return false;
    }
    return start_debug_session_internal(app, false, hid, off);
}


bool debug_goto_error_location_cmd(IdeApp& app) {
    uint32_t err_handler = 0u, err_source = 0u;
    get_debug_last_error_location(app, err_handler, err_source);
    if (err_handler == 0u) {
        sync_status_and_title(app, "当前会话没有运行时错误位置记录");
        return false;
    }
    return locate_debug_source(app, err_handler, err_source, false);
}


} // namespace easycore_ide
