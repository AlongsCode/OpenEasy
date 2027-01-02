#include "ide_ai_panel.hpp"
#include "ide_chrome_internal.hpp"
#include "dialogs_assets.h"
#include "dialogs_config.h"
#include "dialogs_debug.h"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_core/ide_text_utils.hpp"

#include <algorithm>
#include <filesystem>
#include <thread>

namespace easycore_ide {

struct IdeApp::PluginToolHostState {
    std::mutex mtx;
    bool       alive = true;
    IdeApp*    app = nullptr;
    alg_engine engine = 0;
};

void stop_plugin_tool_host(IdeApp& app) {
    if (!app.plugin_tool_host) return;
    std::lock_guard<std::mutex> lk(app.plugin_tool_host->mtx);
    app.plugin_tool_host->alive = false;
    app.plugin_tool_host->app = nullptr;
    app.plugin_tool_host->engine = 0;
}

namespace {

std::string build_plugin_tool_file_filter(std::string_view raw_ext, std::string& out_default_ext) {
    out_default_ext.clear();
    std::string ext = core::trim_ascii_str(raw_ext);
    while (!ext.empty() && (ext.front() == '*' || ext.front() == '.')) {
        ext.erase(ext.begin());
    }
    if (ext.empty()) {
        return "所有文件 (*.*)|*.*";
    }
    std::string lower_ext = core::to_lower_ascii(ext);
    out_default_ext = lower_ext;
    std::string label_prefix = lower_ext;
    if (!label_prefix.empty() &&
        label_prefix.front() >= 'a' && label_prefix.front() <= 'z') {
        label_prefix.front() = static_cast<char>(label_prefix.front() - 'a' + 'A');
    }
    return label_prefix + " 文件 (*." + lower_ext + ")|*." + lower_ext + "|所有文件 (*.*)|*.*";
}

void post_plugin_tool_ui(const std::weak_ptr<IdeApp::PluginToolHostState>& weak_host,
                         std::function<void(IdeApp&)> task) {
    if (!task) return;
    auto h = weak_host.lock();
    if (!h) return;
    std::lock_guard<std::mutex> lk(h->mtx);
    if (!h->alive || !h->engine) return;

    struct Payload {
        std::weak_ptr<IdeApp::PluginToolHostState> host;
        std::function<void(IdeApp&)>               fn;
    };
    auto* payload = new Payload{weak_host, std::move(task)};
    auto exec = [](void* u) {
        auto* pl = static_cast<Payload*>(u);
        auto locked = pl->host.lock();
        if (!locked) return;
        IdeApp* app_ptr = nullptr;
        {
            std::lock_guard<std::mutex> lk2(locked->mtx);
            if (!locked->alive || !locked->app) return;
            app_ptr = locked->app;
        }
        defer_ui_task(*app_ptr, [weak = pl->host, fn = std::move(pl->fn)]() mutable {
            auto locked2 = weak.lock();
            if (!locked2) return;
            IdeApp* a2 = nullptr;
            {
                std::lock_guard<std::mutex> lk3(locked2->mtx);
                if (!locked2->alive || !locked2->app) return;
                a2 = locked2->app;
            }
            if (fn) fn(*a2);
        });
    };
    auto release = [](void* u) { delete static_cast<Payload*>(u); };
    if (!alg_engine_post_ex(h->engine, exec, payload, release)) {
        delete payload;
    }
}

void launch_plugin_tool_exec(IdeApp& app,
                             const core::IdePluginToolEntry& entry,
                             const std::string& input_file_path) {
    const std::string app_root_dir = ec::platform::executable_dir();
    const std::string support_lib_dir = app.fne_host.lib_dir_utf8();
    const std::string project_file_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};

    core::IdePluginToolExecPlan plan;
    std::string err;
    if (!core::resolve_plugin_tool_exec_plan(
            entry, app_root_dir, support_lib_dir, project_file_path, input_file_path, plan, err)) {
        log_out(app, ALG_CONSOLE_ERROR,
                "[支持库插件] " + entry.tool.label + " 解析失败: " + err);
        show_ide_toast(app, err, 2);
        return;
    }

    std::string cmd_summary = plan.exe_path;
    for (const auto& a : plan.args) {
        cmd_summary += ' ';
        if (a.find(' ') != std::string::npos || a.find('\t') != std::string::npos) {
            cmd_summary += '"' + a + '"';
        } else {
            cmd_summary += a;
        }
    }
    log_out(app, ALG_CONSOLE_INFO,
            "[支持库插件] 启动 " + entry.lib_display_name + " / " + entry.tool.label +
                ": " + cmd_summary);

    if (!app.plugin_tool_host) {
        app.plugin_tool_host = std::make_shared<IdeApp::PluginToolHostState>();
    }
    {
        std::lock_guard<std::mutex> lk(app.plugin_tool_host->mtx);
        app.plugin_tool_host->alive = true;
        app.plugin_tool_host->app = &app;
        app.plugin_tool_host->engine = app.engine;
    }
    std::weak_ptr<IdeApp::PluginToolHostState> weak_host = app.plugin_tool_host;
    const std::string tool_label = entry.tool.label;
    const bool has_write_project = std::any_of(
        entry.tool.permissions.begin(), entry.tool.permissions.end(),
        [](const std::string& p) { return core::ascii_iequal(core::trim_ascii_sv(p), "writeProject"); });
    const std::string launched_project_path = project_file_path;
    const std::string out_dir_note = plan.out_dir;

    std::thread([weak_host, plan = std::move(plan), tool_label, has_write_project,
                 launched_project_path, out_dir_note]() mutable {
        std::vector<const char*> argv;
        argv.reserve(plan.args.size() + 1u);
        for (const auto& a : plan.args) argv.push_back(a.c_str());
        argv.push_back(nullptr);

        struct LineCtx {
            std::weak_ptr<IdeApp::PluginToolHostState> host;
            std::string                                label;
        } line_ctx{weak_host, tool_label};

        ec_process_line_fn on_line = [](const char* line_utf8, void* user) {
            auto* ctx = static_cast<LineCtx*>(user);
            if (!ctx || !line_utf8) return;
            std::string line(line_utf8);
            const std::string lbl = ctx->label;
            post_plugin_tool_ui(ctx->host, [lbl, line = std::move(line)](IdeApp& a) {
                log_out(a, ALG_CONSOLE_INFO, "[" + lbl + "] " + line);
            });
        };

        int32_t exit_code = -1;
        const int32_t started = ec_process_run_capture(
            plan.exe_path.c_str(),
            argv.data(),
            plan.cwd.empty() ? nullptr : plan.cwd.c_str(),
            on_line,
            &line_ctx,
            &exit_code);

        const std::string exe_path = plan.exe_path;
        post_plugin_tool_ui(
            weak_host,
            [tool_label, exe_path, started, exit_code, has_write_project,
             launched_project_path, out_dir_note](IdeApp& a) {
                if (started == 0) {
                    log_out(a, ALG_CONSOLE_ERROR,
                            "[支持库插件] " + tool_label + " 启动失败: " + exe_path);
                    show_ide_toast(a, tool_label + " 启动失败", 2);
                } else if (exit_code == 0) {
                    std::string done_msg = "[支持库插件] " + tool_label + " 执行完成 (退出码 0)";
                    if (!out_dir_note.empty()) {
                        done_msg += "，输出目录: " + out_dir_note;
                    }
                    log_out(a, ALG_CONSOLE_INFO, done_msg);

                    const bool same_eproj = has_write_project &&
                        a.has_loaded_project &&
                        a.project_doc.project_format == core::ProjectFormat::EzDir &&
                        !a.project_doc.path_utf8.empty() &&
                        a.project_doc.path_utf8 == launched_project_path;
                    if (same_eproj) {
                        if (!a.project_doc.dirty) {
                            log_out(a, ALG_CONSOLE_INFO,
                                    "[支持库插件] 检测到 .eproj 工程目录已写入新文件，正在自动刷新工程...");
                            request_open_eproject(a, a.project_doc.path_utf8, /*prompt_trust=*/false);
                            show_ide_toast(a, tool_label + " 执行成功，已刷新工程", 1);
                        } else {
                            log_out(a, ALG_CONSOLE_INFO,
                                    "[支持库插件] 当前工程存在未保存改动，请保存后重新打开以加载新生成的文件。");
                            show_ide_toast(a, tool_label + " 执行成功（保存后重开工程即可载入新文件）", 1);
                        }
                    } else {
                        show_ide_toast(a, tool_label + " 执行成功", 1);
                    }
                } else {
                    log_out(a, ALG_CONSOLE_ERROR,
                            "[支持库插件] " + tool_label + " 执行失败 (退出码 " +
                                std::to_string(exit_code) + ")");
                    show_ide_toast(a,
                                   tool_label + " 执行失败 (退出码 " + std::to_string(exit_code) + ")",
                                   2);
                }
            });
    }).detach();
}

void mount_build_toolbar_panel(IdeApp& app) {
    // 顶部「快速编译工具条」（VS 风格 Debug/普通/静态 + Win32/x64 + 快速启动/编译）
    auto& d_bld = chrome_detail::mount_ide_decl_panel(app, app.slot_build_tb, kBuildBarJson);
    app.build_cfg_cb = d_bld.find("build_cfg");
    app.build_arch_cb = d_bld.find("build_arch");
    app.build_run_btn = d_bld.find("build_run");
    app.build_compile_btn = d_bld.find("build_comp");
    app.build_cfg_labels = {"Debug", "普通编译", "静态编译"};
    app.build_arch_labels = {"Win32", "x64", "Linux x64", "Android x64", "Android ARM64", "Android ARMv7a"};
    if (app.build_cfg_cb) {
        const alg_item_model cfg_m = make_string_vec_model(&app.build_cfg_labels);
        algui_combo_box_set_model(app.build_cfg_cb, &cfg_m);
        algui_combo_box_on_change(app.build_cfg_cb, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.build_bar_syncing || id < 0) return;
            a.build_toolbar_mode = (id == 1) ? core::BuildMode::Dynamic
                                 : (id == 2) ? core::BuildMode::Static
                                             : core::BuildMode::Debug;
            sync_build_toolbar(a);
            const char* cname = (id == 1) ? "普通编译 (动态发布)"
                              : (id == 2) ? "静态编译 (--static)"
                                          : "Debug (源码级调试)";
            sync_status_and_title(a, (std::string("快速编译配置已切换为: ") + cname).c_str());
            log_out(a, ALG_CONSOLE_INFO, std::string("快速编译配置已切换为: ") + cname);
        }, &app);
    }
    if (app.build_arch_cb) {
        const alg_item_model arch_m = make_string_vec_model(&app.build_arch_labels);
        algui_combo_box_set_model(app.build_arch_cb, &arch_m);
        algui_combo_box_on_change(app.build_arch_cb, [](alg_widget, int32_t id, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.build_bar_syncing || id < 0) return;
            if (id <= 5) set_default_build_arch(a, static_cast<core::BuildArch>(id));
        }, &app);
    }
    app.build_run_icon_dark   = make_component_icon(app.engine, CompIcon::RunPlay, false);
    app.build_run_icon_light  = make_component_icon(app.engine, CompIcon::RunPlay, true);
    app.build_comp_icon_dark  = make_component_icon(app.engine, CompIcon::BuildHammer, false);
    app.build_comp_icon_light = make_component_icon(app.engine, CompIcon::BuildHammer, true);
    if (app.build_run_btn) {
        algui_icon_button_set_icon(app.build_run_btn,
                                   app.light_theme ? app.build_run_icon_light : app.build_run_icon_dark);
        algui_icon_button_set_icon_align(app.build_run_btn, ALGUI_ICON_LEFT);
        algui_icon_button_set_icon_size(app.build_run_btn, 13.0f);
        algui_icon_button_set_gap(app.build_run_btn, 5.0f);
        alg_widget_on_click(app.build_run_btn, [](alg_widget, void* u) {
            (void)run_with_build_toolbar(*static_cast<IdeApp*>(u));
        }, &app);
    }
    if (app.build_compile_btn) {
        algui_icon_button_set_icon(app.build_compile_btn,
                                   app.light_theme ? app.build_comp_icon_light : app.build_comp_icon_dark);
        algui_icon_button_set_icon_align(app.build_compile_btn, ALGUI_ICON_LEFT);
        algui_icon_button_set_icon_size(app.build_compile_btn, 13.0f);
        algui_icon_button_set_gap(app.build_compile_btn, 5.0f);
        alg_widget_on_click(app.build_compile_btn, [](alg_widget, void* u) {
            (void)compile_with_build_toolbar(*static_cast<IdeApp*>(u));
        }, &app);
    }
}

} // namespace

void run_plugin_tool_cmd(IdeApp& app, const core::IdePluginToolEntry& entry) {
    const std::string ext_trim = core::trim_ascii_str(entry.tool.ext);
    if (!ext_trim.empty()) {
        std::string default_ext;
        const std::string filter = build_plugin_tool_file_filter(ext_trim, default_ext);
        const std::string dlg_title = "选择输入文件 - " + entry.tool.label;
        std::string initial_dir;
        if (app.has_loaded_project && !app.project_doc.path_utf8.empty()) {
            const auto p = core::utf8_to_fs_path(app.project_doc.path_utf8);
            std::error_code ec;
            if (std::filesystem::is_directory(p, ec) && !ec) {
                initial_dir = core::fs_path_to_utf8(p);
            } else if (p.has_parent_path()) {
                initial_dir = core::fs_path_to_utf8(p.parent_path());
            }
        }
        (void)open_ide_file_dialog(
            app,
            ALGUI_FILE_DLG_OPEN,
            dlg_title.c_str(),
            filter.c_str(),
            [&app, entry](const std::string& chosen) {
                if (chosen.empty()) return;
                launch_plugin_tool_exec(app, entry, chosen);
            },
            true,
            0,
            nullptr,
            default_ext.empty() ? nullptr : default_ext.c_str(),
            initial_dir.empty() ? nullptr : initial_dir.c_str());
        return;
    }
    launch_plugin_tool_exec(app, entry, {});
}

void rebuild_tools_menu(IdeApp& app) {
    alg_widget m_tools = app.tools_menu;
    if (!m_tools) return;
    algui_menu_close(m_tools);
    algui_menu_clear(m_tools);
    app.top_menu_actions[m_tools].clear();
    std::erase_if(app.edit_menu_items, [&](const auto& p) { return p.first == m_tools; });

    auto add_top_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                            int32_t flags, std::function<void()> fn) -> int32_t {
        return chrome_detail::add_top_menu_item(app, m_tools, parent_id, text, shortcut, flags, std::move(fn));
    };
    auto add_edit_item = [&](int32_t parent_id, const char* text, const char* shortcut,
                             int32_t flags, std::function<void()> fn) -> int32_t {
        return chrome_detail::add_edit_menu_item(app, m_tools, parent_id, text, shortcut, flags, std::move(fn));
    };

    add_edit_item(-1, "M.菜单编辑器...", "Ctrl+E", 0, [&app]() { open_menu_editor_dialog(app, true); });
    add_edit_item(-1, "L.支持库配置...", "", 0, [&app]() { open_lib_config_dialog(app, true); });
    add_top_item(-1, "支持库包管理...", "", 0, [&app]() { open_pkg_manager_dialog(app, true); });
    add_top_item(-1, "安装新支持库...", "", 0, [&app]() { open_install_lib_dialog(app, true); });
    add_top_item(-1, "O.系统配置...", "", 0, [&app]() { open_sys_config_dialog(app, true); });
    add_top_item(-1, "外观与风格向导...", "", 0, [&app]() { (void)open_first_run_setup_dialog(app, true); });
    add_top_item(-1, "AI 模型设置...", "", 0, [&app]() { (void)open_ai_settings_dialog(app, true); });
#ifdef _WIN32
    add_top_item(-1, "支持库与模块检查器 (EasyLibView)…", "", 0, [&app]() {
        const auto root = ec::platform::executable_dir();
        const auto viewer = root + "\\EasyLibView.exe";
        auto* proc = root.empty() ? nullptr : ec_process_spawn(viewer.c_str(), nullptr, root.c_str(), 0);
        if (proc) ec_process_close(proc);
        else show_ide_toast(app, "无法启动支持库与模块检查器，请检查安装目录中的 EasyLibView.exe。", 2);
    });
    add_top_item(-1, "注册文件关联 (.eproj / .e / .ez / .fne / .ec)", "", 0, [&app]() {
        const auto root = ec::platform::executable_dir();
        const auto viewer = root + "\\EasyLibView.exe";
        const char* argv[] = {"--register-all", nullptr};
        auto* proc = root.empty() ? nullptr : ec_process_spawn(viewer.c_str(), argv, root.c_str(), 0);
        if (proc) {
            ec_process_close(proc);
            show_ide_toast(app, "已注册文件关联 (.eproj / .e / .ez / .fne / .ec)", 1);
        } else {
            show_ide_toast(app, "注册文件关联失败，请检查安装目录中的 EasyLibView.exe。", 2);
        }
    });
    add_top_item(-1, "工具链管理器…", "", 0, [&app]() {
        if (!launch_toolchain_manager(app)) {
            show_ide_toast(app, "无法启动工具链管理器，请检查安装目录中的 tools\\easy_toolchain.exe。", 2);
        }
    });
#endif
    algui_menu_add_separator(m_tools, -1);
    add_edit_item(-1, "易模块管理...", "", 0, [&app]() { open_module_manager_dialog(app, true); });
    add_edit_item(-1, "一键更新全部模块引用", "", 0, [&app]() { reload_all_project_modules_cmd(app); });
    add_edit_item(-1, "缺失模块重定位...", "", 0, [&app]() { open_missing_module_dialog(app, true); });
    add_top_item(-1, "F.在模块及支持库中查找...", "Ctrl+Shift+F", 0, [&app]() { open_lib_module_search_dialog(app, true); });
    algui_menu_add_separator(m_tools, -1);
    add_top_item(-1, "组件模板收藏箱...", "", 0, [&app]() { (void)open_widget_preset_box_dialog(app, true); });
    add_top_item(-1, "屏幕吸管取色...", "Ctrl+Alt+C", 0, [&app]() { (void)open_screen_color_picker_dialog(app, true); });
    add_top_item(-1, "切换右键鼠标手势开关", "", 0, [&app]() {
        app.general_settings.mouse_gestures_enabled = !app.general_settings.mouse_gestures_enabled;
        (void)core::save_ide_general_settings(app.general_settings);
        sync_mouse_gesture_timer(app);
        show_ide_toast(app, app.general_settings.mouse_gestures_enabled
            ? "已启用右键拖拽鼠标手势（←后退 / →前进 / ↓→关闭标签 / ↑切设计代码 / ↓运行）"
            : "已关闭右键鼠标手势");
    });
    add_top_item(-1, "字体选择...", "", 0, [&app]() { open_ide_font_dialog(app, true); });

    // 支持库 Tier-2 工具插件菜单项（按当前启用支持库过滤）
    const auto enabled_stems = core::collect_enabled_library_stems(
        app.sdk_meta, app.has_loaded_project ? &app.project_doc.raw : nullptr);
    const auto tool_groups = core::collect_enabled_tool_contributions(
        app.meta_catalog, enabled_stems, &app.sdk_meta);
    if (!tool_groups.empty()) {
        algui_menu_add_separator(m_tools, -1);
        const int32_t plugins_sub = algui_menu_add_item(
            m_tools, -1, "支持库插件", ALGUI_MENU_ITEM_SUB);
        if (plugins_sub >= 0) {
            for (const auto& grp : tool_groups) {
                const int32_t lib_sub = algui_menu_add_item(
                    m_tools, plugins_sub, grp.lib_display_name.c_str(), ALGUI_MENU_ITEM_SUB);
                if (lib_sub < 0) continue;
                for (const auto& entry : grp.tools) {
                    add_top_item(lib_sub, entry.tool.label.c_str(), "", 0, [&app, entry]() {
                        run_plugin_tool_cmd(app, entry);
                    });
                }
            }
        }
    }
}

// 状态由当前可见页、选区和会话决定，工具条溢出菜单和普通按钮共用同一 flags。
void sync_toolbar_state(IdeApp& app) {
    if (!app.std_toolbar && !app.align_toolbar) return;
    const bool project = !app.empty_workspace && app.has_loaded_project && app.project_doc.loaded;
    const bool editable = !app.safe_view_only && !is_debug_readonly(app);
    const auto* tab = current_editor_tab(app);
    const auto& designer = active_designer(app);
    const bool form = !tab && !app.empty_workspace && is_active_tab_form(app) &&
                      designer.is_ready(app);
    const bool debugging = is_debug_session_active(app);
    const bool paused = is_debug_session_paused(app);
    const bool running = debugging || app.run_session.is_alive() || app.android_build.active();
    const bool building = is_desktop_build_active(app);
    const bool idle = !running && !building && !is_debug_readonly(app);
    using CT = eobjparse::sections::CompileTarget;
    const auto target = app.project_doc.raw.systemInfo.target;
    const bool is_source_file =
        app.project_doc.raw.systemInfo.fileType == eobjparse::sections::FileType::Source;
    // Windows 易模块与 DLL 均支持 easycl --debug 载体本地调试，仅 Linux 易模块不可直接调试运行
    const bool runnable = project && !app.safe_view_only && is_source_file && target != CT::LinuxModule;
    const bool step = can_debug_step(app);
    auto enable = [](alg_widget w, bool on) {
        if (!w) return;
        const bool was_enabled = alg_widget_get_state(w) != ALG_STATE_DISABLED;
        if (was_enabled == on) return;
        alg_widget_set_enabled(w, on);
        alg_widget_invalidate(w);
    };
    auto set_menu_enabled = [](alg_widget menu, int32_t id, bool on) {
        if (!menu || id < 0) return;
        const int32_t old = algui_menu_item_flags(menu, id);
        const int32_t next = on ? (old & ~ALGUI_MENU_ITEM_DISABLED) : (old | ALGUI_MENU_ITEM_DISABLED);
        if (old != next) algui_menu_set_item_flags(menu, id, next);
    };
    const bool can_build = project && editable && idle;
    enable(app.build_run_btn, paused || (can_build && (runnable || app.build_toolbar_mode != core::BuildMode::Debug)));
    enable(app.build_compile_btn, can_build);
    enable(app.build_arch_cb, idle);
    enable(app.build_cfg_cb, idle);
    set_menu_enabled(app.run_menu, app.run_menu_start_id, paused || (idle && runnable));
    set_menu_enabled(app.insert_menu, app.insert_form_id, editable && idle && !using_mobile_native(app));
    set_menu_enabled(app.insert_menu, app.insert_page_id, editable && idle && designer.supports_pages());
    set_menu_enabled(app.build_menu, app.build_menu_epk_id,
                     project && editable && idle && is_source_file && !using_mobile_native(app));
    set_menu_enabled(app.build_menu, app.build_menu_android_id,
                     can_build && designer.kind() == DesignerKind::Universal);
    bool copy = false, cut = false, paste = false, undo = false, redo = false;
    bool statement = false, breakpoint = false;
    size_t movable = 0;
    if (form) {
        const auto sel = current_designer_child_selection(app);
        for (size_t idx : sel) if (!is_designer_unit_locked(app, idx)) ++movable;
        copy = !sel.empty();
        cut = copy && movable == sel.size();
        paste = designer.has_clipboard(app);
        const auto it = app.designer_undo.find(active_designer_form_id(app));
        if (it != app.designer_undo.end()) {
            undo = it->second.can_undo();
            redo = it->second.can_redo();
        }
    } else if (tab) {
        const auto ed = tab->editor;
        const int flags = algui_code_editor_edit_state(ed);
        copy = cut = (flags & ALGUI_CODE_HAS_SELECTION) != 0;
        undo = (flags & ALGUI_CODE_CAN_UNDO) != 0;
        redo = (flags & ALGUI_CODE_CAN_REDO) != 0;
#ifdef _WIN32
        paste = editable && ec_clipboard_has_text();
#else
        // X11 的剪贴板转换可能阻塞，实际粘贴时再请求内容。
        paste = true;
#endif
        int32_t row = -1, col = 0;
        const bool active = algui_code_editor_active_cell(ed, &row, &col) &&
                            row >= 0 && row < algui_code_editor_row_count(ed);
        if (active) {
            const bool code_line = algui_code_editor_row_decl_kind(ed, row) == ALGUI_CODE_DECL_NONE;
            // 原版允许无选区时操作当前语句。编辑器有选区时优先处理选区。
            if (!copy) {
                const char* text = algui_code_editor_active_text(ed);
                if (!text) text = algui_code_editor_cell_text(ed, row, col);
                copy = text && text[0] != 0;
                cut = copy && code_line && col == 0;
            }
            if (runnable && tab->asm_index >= 0) {
                breakpoint = (algui_code_editor_row_flags(ed, row) & ALGUI_CODE_ROW_BREAKPOINT) != 0;
                statement = code_line;
            }
        }
    }

    auto set_button = [](alg_widget bar, int i, bool enabled, bool checked = false) {
        const int old = algui_toolbar_item_flags(bar, i);
        int flags = old & ~(ALGUI_TOOL_ITEM_DISABLED | ALGUI_TOOL_ITEM_CHECKED);
        if (!enabled) flags |= ALGUI_TOOL_ITEM_DISABLED;
        if (checked) flags |= ALGUI_TOOL_ITEM_CHECKED;
        if (old != flags) algui_toolbar_set_item_flags(bar, i, flags);
    };
    sync_view_menu_checks(app);

    const int n = app.std_toolbar ? algui_toolbar_count(app.std_toolbar) : 0;
    for (int i = 0; i < n; ++i) {
        if (algui_toolbar_item_kind(app.std_toolbar, i) != ALGUI_TOOL_ITEM_BUTTON) continue;
        auto button = [&](bool enabled, bool checked = false) { set_button(app.std_toolbar, i, enabled, checked); };
        switch (algui_toolbar_item_command(app.std_toolbar, i)) {
            case 1: case 2: button(!is_debug_readonly(app) && !building); break;
            case 3: button(project && editable && !building); break; // 原版保存后仍可再次保存
            case 4: button(editable && cut); break;
            case 5: button(copy); break;
            case 6: button(editable && paste); break;
            case 7: button(editable && redo); break;
            case 8: button(editable && undo); break;
            case 9: button(project); break;
            case 10: button(app.dock && app.slot_prog, app.dock_work_visible); break;
            case 11: button(app.dock && app.slot_output, app.dock_status_visible); break;
            case 12: button(app.dock && app.slot_prog && app.slot_output,
                            app.dock_work_visible && app.dock_status_visible); break;
            case 13: button(paused || (idle && runnable)); break;
            case 14: button(running); break;
            case 15: button(paused); break;
            case 16: case 17: case 18: button(step); break;
            case 19: button(statement && (idle || step)); break;
            case 20: button(statement || breakpoint, breakpoint); break;
        }
    }
    const int count = app.align_toolbar ? algui_toolbar_count(app.align_toolbar) : 0;
    for (int i = 0; i < count; ++i) {
        if (algui_toolbar_item_kind(app.align_toolbar, i) != ALGUI_TOOL_ITEM_BUTTON) continue;
        const int cmd = algui_toolbar_item_command(app.align_toolbar, i);
        const size_t need = (cmd == 106 || cmd == 107) ? 1u : (cmd == 110 || cmd == 111) ? 3u : 2u;
        set_button(app.align_toolbar, i, form && editable &&
                   (cmd == 101 ? designer.supports_preview(app) : movable >= need));
    }

    // 仅在独立运行进程或 Android 构建活跃期间低频轮询以自动恢复运行/停止按钮；
    // 调试期间复用 35ms 事件循环；空闲代码页由焦点/选区/编辑/窗口激活事件即时刷新，不再常驻 150ms 轮询。
    if (!debugging && !is_debug_readonly(app) && running)
        request_debug_ticker_frame(app, 150.0f);
}

bool toolbar_command_enabled(alg_widget bar, int command) {
    for (int i = 0; i < algui_toolbar_count(bar); ++i) {
        if (algui_toolbar_item_command(bar, i) == command)
            return !(algui_toolbar_item_flags(bar, i) & ALGUI_TOOL_ITEM_DISABLED);
    }
    return false;
}

void execute_standard_toolbar_command(IdeApp& app, int cmd) {
    // 鼠标按下到抬起之间可能切换了调试状态或失去了选区。
    sync_toolbar_state(app);
    if (!toolbar_command_enabled(app.std_toolbar, cmd)) return;
    switch (cmd) {
        case 1: execute_ide_accel_command(app, IDE_CMD_FILE_NEW); break;
        case 2: execute_ide_accel_command(app, IDE_CMD_FILE_OPEN); break;
        case 3: execute_ide_accel_command(app, IDE_CMD_FILE_SAVE); break;
        case 4: edit_clipboard_cut(app); break;
        case 5: edit_clipboard_copy(app); break;
        case 6: edit_clipboard_paste(app); break;
        case 7: execute_ide_accel_command(app, IDE_CMD_REDO); break;
        case 8: execute_ide_accel_command(app, IDE_CMD_UNDO); break;
        case 9: execute_ide_accel_command(app, IDE_CMD_SEARCH_GLOBAL); break;
        case 10: execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK); break;
        case 11: execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK); break;
        case 12: {
            const bool show = !app.dock_work_visible || !app.dock_status_visible;
            if (app.dock_work_visible != show) execute_ide_accel_command(app, IDE_CMD_TOGGLE_WORK_DOCK);
            if (app.dock_status_visible != show) execute_ide_accel_command(app, IDE_CMD_TOGGLE_STATUS_DOCK);
            break;
        }
        case 13: execute_ide_accel_command(app, IDE_CMD_RUN_START); break;
        case 14: execute_ide_accel_command(app, IDE_CMD_RUN_STOP); break;
        case 15: execute_ide_accel_command(app, IDE_CMD_EVAL_EXPR); break;
        case 16: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_OVER); break;
        case 17: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_INTO); break;
        case 18: execute_ide_accel_command(app, IDE_CMD_DEBUG_STEP_OUT); break;
        case 19: execute_ide_accel_command(app, IDE_CMD_DEBUG_RUN_TO_CURSOR); break;
        case 20: execute_ide_accel_command(app, IDE_CMD_TOGGLE_BP); break;
    }
    sync_toolbar_state(app);
}

// ---- 三条可拖停靠工具条（标准 20 键 + 对齐 14 键 + 定位双下拉，复用 toolbar_icons.png 图集）
alg_widget add_dock_toolbar(IdeApp& app, bool alignment, alg_widget relative, int32_t side) {
    auto slot = algui::DockPane(app.dock).add(alignment ? "对齐工具条" : "标准工具条", relative, static_cast<algui_dock_side>(side));
    auto bar = alg_widget_create_ex(slot, ALGUI_CLASS_TOOLBAR, &kZeroRect);
    // 按下鼠标时保留原选区，否则控件在命令执行前已失焦并提交当前格。
    algui_toolbar_keep_editor_focus(bar, 1);
    alg_widget_set_style_number(bar, ALGUI_STYLE_TOOLBAR_ICON_ONLY, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALGUI_STYLE_BAR_ITEM_PAD, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALGUI_STYLE_BAR_SEPARATOR, 7.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(bar, "bar-edge-line", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_BG, {0, 0, 0, 0});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_LINE, {62, 62, 68, 255});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_HOVER, {53, 53, 59, 255});
    alg_widget_set_style_color_all(bar, ALGUI_STYLE_BAR_TEXT, {228, 228, 230, 255});
    alg_widget_set_style_number(slot, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(slot, "dock-toolbar-row-gap", 2.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(slot, ALGUI_STYLE_BAR_BG, {37, 37, 39, 255});
    alg_widget_set_style_color_all(slot, "dock-strip-background", {30, 30, 30, 255});
    alg_widget_set_style_color_all(slot, "dock-strip-border", {52, 52, 56, 255});
    alg_widget_set_style_color(slot, "dock-grip-color", {96, 96, 104, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(slot, "dock-grip-color", {145, 132, 238, 255}, ALG_STATE_HOVER);

    if (!alignment) app.std_tb_icon_slots.clear();
    else            app.align_tb_icon_slots.clear();
    float width = 26.0f;
    auto add_btn = [&](const char* tip, int col, int cmd) {
        const int idx = algui_toolbar_add_item(bar, app.toolbar_atlas, tip, cmd);
        const float y_off = (app.light_theme ? 32.0f : 0.0f) + (alignment ? 16.0f : 0.0f);
        const alg_rect reg{16.0f * col, y_off, 16.0f, 16.0f};
        algui_toolbar_set_item_icon_region(bar, idx, &reg);
        if (!alignment) app.std_tb_icon_slots.emplace_back(idx, col);
        else            app.align_tb_icon_slots.emplace_back(idx, col);
        width += 24.0f;
    };
    auto add_sep = [&] { algui_toolbar_add_separator(bar); width += 7.0f; };

    if (!alignment) {
        // 标准工具条保持 20 个命令和 4 个分隔条。
        static constexpr const char* kStdTips[] = {
            "新建工程 (Ctrl+Shift+N)", "打开 (Ctrl+O)", "保存 (Ctrl+S)", nullptr,
            "剪切 (Ctrl+X)", "复制 (Ctrl+C)", "粘贴 (Ctrl+V)", "重复 (Ctrl+Y)", "撤消 (Ctrl+Z)", nullptr,
            "整体搜寻 (Ctrl+Alt+F)", nullptr,
            "显示或隐藏工作夹 (Alt+1)", "显示或隐藏状态夹 (Alt+2)", "同时显示或隐藏工作夹与状态夹", nullptr,
            "运行 (F5)", "终止 (Ctrl+F5)", "查看表达式/变量 (Shift+F9)",
            "单步跟踪 (F8)", "单步跟踪进入 (Shift+F8)", "跟踪返回 (Ctrl+Shift+F8)",
            "执行到光标处 (Ctrl+F8)", "设置或清除断点 (F9)"
        };
        int col = 0;
        for (const char* t : kStdTips) {
            if (t) { const int cmd = col + 1; add_btn(t, col++, cmd); }
            else add_sep();
        }
        algui_toolbar_on_command(bar, [](alg_widget, int32_t cmd, void* u) {
            execute_standard_toolbar_command(*static_cast<IdeApp*>(u), cmd);
        }, &app);
        app.std_toolbar = bar;
    } else {
        static constexpr const char* kAlignTips[] = {
            "预览窗口", nullptr, "左对齐", "右对齐", "顶对齐", "底对齐", nullptr,
            "在窗口内垂直居中", "在窗口内水平居中", "水平中心对齐", "垂直中心对齐",
            "水平等距", "垂直等距", nullptr, "等宽", "等高", "等宽高"
        };
        int col = 0;
        for (const char* t : kAlignTips) {
            if (t) { const int cmd = 101 + col; add_btn(t, col++, cmd); }
            else add_sep();
        }
        algui_toolbar_on_command(bar, [](alg_widget tb, int32_t cmd, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            sync_toolbar_state(a);
            if (!toolbar_command_enabled(tb, cmd)) return;
            using Op = core::DesignerAlignOp;
            switch (cmd) {
                case 101: preview_current_form(a, true); break;
                case 102: (void)apply_designer_alignment(a, Op::AlignLeft);     break;
                case 103: (void)apply_designer_alignment(a, Op::AlignRight);    break;
                case 104: (void)apply_designer_alignment(a, Op::AlignTop);      break;
                case 105: (void)apply_designer_alignment(a, Op::AlignBottom);   break;
                case 106: (void)apply_designer_alignment(a, Op::CenterInFormV); break;
                case 107: (void)apply_designer_alignment(a, Op::CenterInFormH); break;
                case 108: (void)apply_designer_alignment(a, Op::CenterAlignH);  break;
                case 109: (void)apply_designer_alignment(a, Op::CenterAlignV);  break;
                case 110: (void)apply_designer_alignment(a, Op::DistributeH);   break;
                case 111: (void)apply_designer_alignment(a, Op::DistributeV);   break;
                case 112: (void)apply_designer_alignment(a, Op::SameWidth);     break;
                case 113: (void)apply_designer_alignment(a, Op::SameHeight);    break;
                case 114: (void)apply_designer_alignment(a, Op::SameSize);      break;
                default: break;
            }
        }, &app);
        app.align_toolbar = bar;
    }
    alg_widget_set_style_number(slot, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, width, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(slot, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 26.0f, ALG_STYLE_ANY_STATE);
    return slot;
}

namespace chrome_detail {

void setup_title_theme_controls(IdeApp& app) {
    // 标题栏右上角（最小化按钮左侧）：
    // 仅有暗/亮两套主题时使用 Motion180 #000 日夜开关；
    // 一旦保存了自定义配色（可选主题 > 2），自动升级为 Motion180 #030 蠕虫分段多主题切换器。
    auto title_bar = alg_window_title_part(app.window, ALG_TITLE_BAR);
    if (!title_bar) return;
    alg_widget_set_style_number(title_bar, "title-right-reserve", 64.0f, ALG_STYLE_ANY_STATE);
    const alg_rect init_rc{0.0f, 0.0f, 48.0f, 22.0f};
    app.theme_switch = alg_widget_create_ex(title_bar, ALGUI_CLASS_SWITCH, &init_rc);
    if (app.theme_switch) {
        alg_widget_set_focusable(app.theme_switch, 0);
        algui_switch_set_variant(app.theme_switch, ALGUI_SWITCH_DAY_NIGHT);
        algui_switch_snap_on(app.theme_switch, app.light_theme ? 0 : 1);
        algui_tooltip_attach(app.theme_switch, "切换暗色 / 亮色主题（保存自定义配色方案后将自动升级为多主题切换条）");
        alg_widget_on_click(app.theme_switch, [](alg_widget w, void* u) {
            auto& a = *static_cast<IdeApp*>(u);
            const bool want_light = (algui_switch_is_on(w) == 0);
            if (a.light_theme != want_light) {
                toggle_ide_theme(a);
            }
        }, &app);
    }
    const alg_rect worm_init_rc{0.0f, 0.0f, 168.0f, 22.0f};
    app.theme_worm = alg_widget_create_ex(title_bar, "easycore.theme_worm", &worm_init_rc);
    if (app.theme_worm) {
        alg_widget_set_focusable(app.theme_worm, 0);
        alg_widget_set_visible(app.theme_worm, 0);
        if (auto* st = static_cast<ThemeWormSwitcherState*>(alg_widget_user_data(app.theme_worm))) {
            st->app = &app;
        }
        algui_tooltip_attach(app.theme_worm, "点击切换主题/自定义配色与动态背景，右键打开全部方案菜单");
    }
    sync_title_theme_switcher(app);
}

void build_menu_and_toolbars(IdeApp& app, bool start_code) {
    // 标题栏与顶层菜单
    configure_ide_title(app.window, app.engine);
    if (auto close_btn = alg_window_title_part(app.window, ALG_TITLE_CLOSE)) {
        alg_widget_on_click(close_btn, [](alg_widget, void* u) {
            request_exit_ide(*static_cast<IdeApp*>(u));
        }, &app);
    }
    alg_window_set_background_color(app.window, {30, 30, 30, 255});
    setup_title_menu(app);

    // 顶层 Column + DockPane 停靠骨架
    build_dock_shell(app, start_code);

    // 三条可停靠工具条（标准 + 快速编译 + 对齐）
    app.slot_std_tb = add_dock_toolbar(app, false);
    app.slot_build_tb = algui::DockPane(app.dock).add("快速编译工具条", app.slot_std_tb, ALGUI_DOCK_RIGHT);
    alg_widget_set_style_number(app.slot_build_tb, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_build_tb, "dock-toolbar-row-gap", 2.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_color_all(app.slot_build_tb, ALGUI_STYLE_BAR_BG, {37, 37, 39, 255});
    alg_widget_set_style_color_all(app.slot_build_tb, "dock-strip-background", {30, 30, 30, 255});
    alg_widget_set_style_color_all(app.slot_build_tb, "dock-strip-border", {52, 52, 56, 255});
    alg_widget_set_style_color(app.slot_build_tb, "dock-grip-color", {96, 96, 104, 255}, ALG_STATE_NORMAL);
    alg_widget_set_style_color(app.slot_build_tb, "dock-grip-color", {145, 132, 238, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_number(app.slot_build_tb, ALGUI_STYLE_DOCK_TOOLBAR_WIDTH, 412.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(app.slot_build_tb, ALGUI_STYLE_DOCK_TOOLBAR_HEIGHT, 26.0f, ALG_STYLE_ANY_STATE);

    // 启用工具条宽度不足自动折行：宽屏（可容纳时）对齐工具条直接排在快速编译工具条右侧；
    // 窄屏/高缩放放不下时自动折到下一行完整显示；切回代码页或起始页时自动隐藏收起。
    alg_widget_set_style_number(app.dock, "dock-toolbar-wrap", 1.0f, ALG_STYLE_ANY_STATE);
    app.slot_align_tb = add_dock_toolbar(app, true, app.slot_build_tb, ALGUI_DOCK_RIGHT);
    alg_widget_set_style_number(app.slot_align_tb, "dock-toolbar-inset", 0.0f, ALG_STYLE_ANY_STATE);

    register_dock_pane_keys_and_restore_layout(app);
    mount_build_toolbar_panel(app);
}

void build_status_bar(IdeApp& app) {
    auto sb = algui::status_bar(algui::Ui(app.root_col)).size_grip(true).item_pad(8.0f);
    algui::layout_item(sb.handle()).height(22.0f);
    alg_widget_set_font_size(sb.handle(), 12.0f);
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_BG, {36, 36, 36, 255});
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_LINE, {56, 56, 56, 255});
    alg_widget_set_style_color_all(sb.handle(), ALGUI_STYLE_BAR_TEXT, {220, 220, 220, 255});
    alg_widget_set_style_color(sb.handle(), ALGUI_STYLE_BAR_HOVER, {56, 56, 56, 255}, ALG_STATE_HOVER);
    alg_widget_set_style_color(sb.handle(), ALGUI_STYLE_BAR_HOVER, {70, 70, 70, 255}, ALG_STATE_PRESSED);
    sb.add_spring("就绪");
    sb.add_panel("\t_启动窗口  380×250", 216.0f);
    sb.add_panel("\t组件箱: 列表", 112.0f);
    sb.add_panel("\tUTF-8", 66.0f);
    sb.add_panel("\tLF", 48.0f);
    sb.add_panel(format_build_arch_statusbar(effective_build_arch(app)));
    sb.add_panel("\tGit", 128.0f);
    sb.panel_icon(0, app.icon(CompIcon::ReadyDot))
      .panel_tooltip(1, "当前选中组件位置与尺寸 / 代码光标行列（设计期点击聚焦属性栏，代码期点击打开书签跳转）")
      .panel_tooltip(2, "点击切换组件箱视图 (列表 / 图标 / 平铺)；右键切换 Simple 单格模式")
      .panel_tooltip(3, "点击切换文件编码 (UTF-8 / GB18030)")
      .panel_tooltip(4, "点击切换行尾序列 (LF / CRLF)")
      .panel_tooltip(5, "当前编译目标架构（点击切换 Windows / Linux / Android，亦可在顶部工具条或「工具 -> 系统配置」修改）")
      .panel_tooltip(6, "当前 Git 分支与同步状态（点击打开左侧「版本控制」面板，Ctrl+Shift+G）")
      .on_click([](alg_widget w, int32_t panel, int32_t kind, void* u) {
          auto& a = *static_cast<IdeApp*>(u);
          if (panel == ALGUI_SB_SIMPLEID) { algui::StatusBar(w).simple(false); return; }
          if (panel == 2 && kind == ALGUI_SB_RCLICK) {
              algui::StatusBar(w).simple_text("●  Simple 模式 (SB_SIMPLEID=255)\t\t单击恢复多格状态栏").simple(true);
              return;
          }
          if (panel == 1 && kind == ALGUI_SB_CLICK) {
              if (is_active_tab_form(a)) (void)execute_ide_accel_command(a, IDE_CMD_FOCUS_PROP);
              else open_bookmark_jump_dialog(a, true);
          } else if (panel == 2 && kind == ALGUI_SB_CLICK) cycle_toolbox_mode(a);
          else if (panel == 3 && kind == ALGUI_SB_CLICK) { a.enc_gb18030 = !a.enc_gb18030; sync_status_and_title(a); }
          else if (panel == 4 && kind == ALGUI_SB_CLICK) { a.eol_crlf = !a.eol_crlf; sync_status_and_title(a); }
          else if (panel == 5 && kind == ALGUI_SB_CLICK) { toggle_default_build_arch(a); }
          else if (panel == 6 && kind == ALGUI_SB_CLICK) { show_git_panel(a); }
      }, &app);
    app.statusbar = sb.handle();
}

} // namespace chrome_detail

} // namespace easycore_ide
