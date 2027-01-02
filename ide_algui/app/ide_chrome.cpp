#include "ide_chrome_internal.hpp"
#include "dialogs_ide.h"
#include "ide_designer_provider.hpp"
#include "ide_resource_preview.hpp"
#include "ide_universal_designer.hpp"

#include <cmath>
#include <filesystem>

namespace easycore_ide {

void show_ide_toast(IdeApp& app, const std::string& msg, int32_t kind) {
    if (!app.window || msg.empty()) return;
    alg_widget root = alg_window_root(app.window);
    if (!root) return;

    static std::vector<alg_widget> s_recent_toasts;
    while (s_recent_toasts.size() >= 3u) {
        algui_toast_dismiss(s_recent_toasts.front());
        s_recent_toasts.erase(s_recent_toasts.begin());
    }

    alg_widget t = algui_toast_show(root, msg.c_str(), kind);
    if (!t) return;
    algui_toast_on_close(t, [](alg_widget closed_w, void* u) {
        auto* list = static_cast<std::vector<alg_widget>*>(u);
        auto it = std::find(list->begin(), list->end(), closed_w);
        if (it != list->end()) list->erase(it);
    }, &s_recent_toasts);
    alg_widget_set_focusable(t, 0);
    alg_widget_set_font_size(t, 12.0f);

    const bool lt = app.light_theme;
    alg_widget_set_style_color_all(t, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 250} : alg_color{36, 38, 46, 246});
    alg_widget_set_style_color_all(t, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{204, 208, 222, 255} : alg_color{74, 78, 96, 255});
    alg_widget_set_style_color_all(t, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{26, 28, 38, 255} : alg_color{242, 244, 248, 255});
    alg_widget_set_style_number(t, ALG_STYLE_BORDER_RADIUS, 8.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(t, ALGUI_STYLE_TOAST_DURATION, 2000.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(t, ALGUI_STYLE_TOAST_ANIM, 180.0f, ALG_STYLE_ANY_STATE);

    const alg_rect body = alg_widget_get_bounds(root);
    const float text_w = alg_window_measure_text(app.window, t, msg.c_str(), 0.0f).w;
    const float tw = std::clamp(std::ceil(text_w + 36.0f), 168.0f, 320.0f);
    const float th = 36.0f;
    const float tx = std::max(8.0f, body.x + body.w - tw - 14.0f);
    const float ty = std::max(36.0f, body.y + body.h - th - 30.0f);
    const alg_rect r{tx, ty, tw, th};
    alg_widget_set_bounds(t, &r);
    alg_widget_request_frame(t, 16.0f);
    s_recent_toasts.push_back(t);
}

// ---- 顶层外部工具、编译输出选择与窗体预览 ----------------------------------

bool launch_toolchain_manager(IdeApp& app, const char* select_arg) {
    (void)app;
#ifdef _WIN32
    const auto root = ec::platform::executable_dir();
    if (root.empty()) return false;
    const auto manager = root + "\\tools\\easy_toolchain.exe";
    const char* argv_sel[3] = {"--select", select_arg, nullptr};
    auto* proc = ec_process_spawn(manager.c_str(),
                                  (select_arg && select_arg[0]) ? argv_sel : nullptr,
                                  root.c_str(), 0);
    if (!proc) return false;
    ec_process_close(proc);
    return true;
#else
    (void)select_arg;
    return false;
#endif
}

void prompt_and_build_project(IdeApp& app, core::BuildMode mode, int arch_override) {
    if (is_debug_readonly(app)) {
        log_out(app, ALG_CONSOLE_WARN, "请先结束调试，再重新编译工程。");
        return;
    }
    if (!ensure_project_doc_ready(app)) {
        log_out(app, ALG_CONSOLE_ERROR, "无法初始化工程文档");
        return;
    }
    using CT = eobjparse::sections::CompileTarget;
    if (mode == core::BuildMode::Package &&
        app.project_doc.raw.systemInfo.fileType != eobjparse::sections::FileType::Source) {
        log_out(app, ALG_CONSOLE_ERROR, "编译易包 (.epk) 需要源程序 (.e) 工程。");
        sync_status_and_title(app, "编译易包需要源程序 (.e) 工程");
        return;
    }

    const core::BuildArch arch = arch_override >= 0 && arch_override <= 5
        ? static_cast<core::BuildArch>(arch_override) : effective_build_arch(app);
    const std::string def_path = core::default_build_output_path(
        app.project_doc, mode, arch, app.general_settings.default_output_dir);

    // 自检 / 无头模式跳过交互式另存为弹窗，直接沿用默认输出路径
    if (app.suppress_mru_persist) {
        (void)build_current_project(app, mode, def_path, arch_override);
        return;
    }

    const auto tgt = app.project_doc.raw.systemInfo.target;
    const bool is_module = (tgt == CT::WindowsModule || tgt == CT::LinuxModule);
    const bool want_linux_x64 = !is_module && (tgt == CT::LinuxConsole || arch == core::BuildArch::LinuxX64);

    const char* title = "编译输出";
    const char* filters = "可执行程序 (*.exe)|*.exe|所有文件 (*.*)|*.*";
    std::string default_ext = "exe";
    if (mode == core::BuildMode::Package) {
        title = (tgt == CT::LinuxModule || want_linux_x64) ? "编译为 Linux x64 易包 (.epk)"
              : arch == core::BuildArch::X64 ? "编译为 Windows x64 易包 (.epk)"
              : "编译为 Windows x86 易包 (.epk)";
        filters = "易语言易包 (*.epk)|*.epk|所有文件 (*.*)|*.*";
        default_ext = "epk";
    } else if (is_module) {
        title = "编译易语言模块 (.ec)";
        filters = "易语言模块 (*.ec)|*.ec|所有文件 (*.*)|*.*";
        default_ext = "ec";
    } else if (core::is_android_arch(arch)) {
        title = "生成 Android 调试安装包";
        filters = "Android 安装包 (*.apk)|*.apk";
        default_ext = "apk";
    } else if (tgt == CT::AndroidNativeApp) {
        title = "编译安卓原生源码 (.kt)";
        filters = "Kotlin Jetpack Compose 源码 (*.kt)|*.kt|所有文件 (*.*)|*.*";
        default_ext = "kt";
    } else if (tgt == CT::HarmonyNativeApp) {
        title = "编译鸿蒙原生源码 (.ets)";
        filters = "ArkTS/ArkUI 源码 (*.ets)|*.ets|所有文件 (*.*)|*.*";
        default_ext = "ets";
    } else if (want_linux_x64) {
        title = "交叉编译输出 (Linux x64 ELF)";
        filters = "Linux 可执行文件 (*)|*|所有文件 (*.*)|*.*";
        default_ext.clear();
    } else if (tgt == CT::WindowsDll) {
        title = (mode == core::BuildMode::Static) ? "静态编译动态链接库 (.dll)" : "编译动态链接库 (.dll)";
        filters = "动态链接库 (*.dll)|*.dll|所有文件 (*.*)|*.*";
        default_ext = "dll";
    } else {
        title = (mode == core::BuildMode::Static) ? "静态编译可执行程序 (.exe)" : "编译可执行程序 (.exe)";
        filters = "可执行程序 (*.exe)|*.exe|所有文件 (*.*)|*.*";
        default_ext = "exe";
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path def_p = core::utf8_to_fs_path(def_path);
    std::string init_dir;
    if (!def_p.empty() && def_p.has_parent_path()) {
        fs::path dir = def_p.parent_path();
        while (!dir.empty() && !fs::is_directory(dir, ec)) {
            const fs::path parent = dir.parent_path();
            if (parent == dir) break;
            dir = parent;
        }
        if (!dir.empty() && fs::is_directory(dir, ec)) {
            init_dir = core::fs_path_to_utf8(dir);
        }
    }
    if (init_dir.empty()) {
        init_dir = resolve_ide_file_dialog_dir(app, ALGUI_FILE_DLG_SAVE);
    }
    const std::string init_file = def_p.empty() ? std::string{} : core::fs_path_to_utf8(def_p.filename());

    (void)open_ide_file_dialog(
        app, ALGUI_FILE_DLG_SAVE, title, filters,
        [&app, mode, arch_override, default_ext](const std::string& raw_chosen) {
            std::string chosen = raw_chosen;
            if (!default_ext.empty() && core::utf8_to_fs_path(chosen).extension().empty()) {
                chosen += "." + default_ext;
            }
            defer_ui_task(app, [&app, mode, chosen, arch_override]() {
                (void)build_current_project(app, mode, chosen, arch_override);
            });
        },
        /*show=*/true,
        /*custom_owner=*/app.window,
        [&app]() {
            sync_status_and_title(app, "已取消编译");
        },
        default_ext.empty() ? nullptr : default_ext.c_str(),
        init_dir.empty() ? nullptr : init_dir.c_str(),
        init_file.empty() ? nullptr : init_file.c_str());
}

std::unique_ptr<DialogSession> preview_current_form(IdeApp& app, bool show) {
    if (!is_active_tab_form(app) || is_debug_readonly(app) || app.safe_view_only) return nullptr;
    if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    if (active_designer(app).kind() == DesignerKind::Universal) {
        universal::preview(app, app.universal.preview ? 0 : 1);
        return nullptr;
    }
    alg_image frame = 0;
    if (!app.fne_host.render_active_form(app.engine, frame, true) || !frame) {
        sync_status_and_title(app, "无法生成当前窗体的预览");
        return nullptr;
    }
    const alg_size size = alg_image_size(frame);
    auto dlg = create_modal_dialog_shell(app.engine, app.window, "预览当前窗口（Esc 退出）",
        std::clamp(static_cast<int>(size.w), 200, 1200),
        std::clamp(static_cast<int>(size.h), 100, 800), true);
    if (!dlg) {
        alg_image_destroy(frame);
        return nullptr;
    }
    dlg->cleanup = [frame]() { alg_image_destroy(frame); };
    const auto root = alg_window_root(dlg->win);
    const auto bounds = alg_widget_get_bounds(root);
    const auto view = alg_widget_create_ex(root, ALGUI_CLASS_IMAGE_VIEW, &bounds);
    if (!view) return nullptr;
    algui_image_view_set(view, frame);
    alg_window_on_resize(dlg->win, [](alg_window, float w, float h, void* u) {
        const alg_rect rect{0, 0, w, h};
        alg_widget_set_bounds(alg_widget_from_user(u), &rect);
    }, alg_widget_to_user(view));
    alg_widget_on_key(root, [](alg_widget, int32_t key, int32_t, int32_t, int32_t, void* u) -> int32_t {
        if (key != ALG_KEY_ESCAPE) return 0;
        static_cast<DialogSession*>(u)->request_close();
        return 1;
    }, dlg.get());
    if (show) finalize_and_show_dialog(std::move(dlg), true);
    return dlg;
}

// ---- build_ide() 装配编排与通用 chrome 阶段函数 -----------------------------

namespace chrome_detail {

algui::DeclDoc& mount_ide_decl_panel(IdeApp& app, alg_widget slot, const char* json) {
    app.decl_docs.push_back(mount_decl_panel(app.engine, slot, json));
    auto& d = app.decl_docs.back();
    if (!d.ok() || d.warning_count() > 0) app.decl_zero_diag = false;
    return d;
}

void init_ide_startup_state(IdeApp& app, bool start_light) {
    alg_spring_init(&app.err_search_w, 176.0f, 0.22f, 0.92f);
    alg_spring_init(&app.err_badge_pulse, 0.0f, 0.28f, 0.72f);
    app.err_search_focused = false;
    app.last_err_count = 0;
    app.editor_settings = core::load_ide_editor_settings();
    app.general_settings = core::load_ide_general_settings();
    app.recent_files = core::load_ide_recent_files();
    const bool resolved_light = app.suppress_mru_persist
        ? start_light
        : core::resolve_startup_light_theme(app.general_settings, app.editor_settings, start_light);
    app.light_theme = resolved_light;
    app.general_settings.light_theme = resolved_light;
    active_light_theme() = resolved_light;
    app.show_grid = app.general_settings.show_design_grid;
    if (!app.suppress_mru_persist) {
        ensure_designer_subsystem(app).win32_dsl_default_collapsed = app.general_settings.dsl_source_collapsed;
    }

    // 暗/亮双套图标表（遵循 ui.treeIconStyle：默认彩色经典图标，可选 Phosphor 单色）+ 4 行双主题工具条图集
    rebuild_ide_icon_tables(app);
    app.toolbar_atlas = alg_image_load_memory(app.engine, kToolbarPng, sizeof(kToolbarPng));
    app.decl_docs.reserve(20);
}

void wire_ide_shortcuts_and_events(IdeApp& app, bool start_code) {
    // 隐形调试事件轮询驱动控件（仅在活跃调试会话期间每 35ms 触发 ALG_WE_TICK，空载零 CPU）
    mount_debug_ticker(app);
    // 窗口切回前台时即时刷新剪贴板/粘贴等工具条状态（替代空闲代码页 150ms 常驻轮询）
    alg_window_on_activate(app.window, [](alg_window, int32_t active, void* u) {
        if (!active && u) {
            hint_table_overlay_hide(*static_cast<IdeApp*>(u));
            hide_prog_tree_resource_hover_preview(*static_cast<IdeApp*>(u));
        }
        if (active != 0 && u) {
            sync_toolbar_state(*static_cast<IdeApp*>(u));
        }
    }, &app);

    // 共享单元格原地溢出浮层（置顶挂于根控件，反哺错误列表/查找结果/调用栈/变量/监视五大高频表格）
    app.grid_cell_tip = algui_cell_tip_create(alg_window_root(app.window));
    if (app.grid_cell_tip) {
        alg_widget_set_font_size(app.grid_cell_tip, 12.0f);
        for (alg_widget lv : {app.err_list, app.sym_list}) {
            if (lv) algui_list_view_set_cell_tip(lv, app.grid_cell_tip);
        }
        attach_debug_list_cell_tips(app, app.grid_cell_tip);
    }

    // 窗口级快捷键表（XP TranslateAccelerator 模型）、拖放与初始主题/选中页落定
    install_ide_accelerators(app);
    alg_window_set_drop_files_handler(app.window, [](alg_window, const char* const* paths_utf8, int32_t count, float, float, void* u) {
        if (auto* a = static_cast<IdeApp*>(u)) {
            handle_ide_dropped_files(*a, paths_utf8, count);
        }
    }, &app);
    layout_title_theme_switch(app);
    alg_window_on_resize(app.window, [](alg_window, float, float, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        hint_table_overlay_hide(a);
        hide_prog_tree_resource_hover_preview(a);
        layout_title_theme_switch(a);
        layout_ide_find_bar(a);
        if (a.grid_cell_tip) algui_cell_tip_hide(a.grid_cell_tip);
        // 拖动窗口过程中只更新列宽，不重建行。
        update_error_list_column_widths(a);
    }, &app);

    // 停靠面板拖动分割条时同步重算错误列表列宽（无延迟）。
    struct DockArrangeCb {
        static void ALG_CALL run(void* u) {
            if (auto* a = static_cast<IdeApp*>(u); a && a->err_list) {
                update_error_list_column_widths(*a);
            }
        }
    };
    algui_dock_set_arrange_listener(app.dock, &DockArrangeCb::run, &app);

    apply_ide_theme(app);
    algui_layout_apply(alg_window_root(app.window));
#ifdef _WIN32
    select_doc_tab(app, start_code ? 1 : 0);
#else
    (void)start_code;
    set_form0_tab_visible(app, false);
    if (app.dock && app.slot_toolbox) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_toolbox, false);
    }
    if (app.dock && app.slot_align_tb) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_align_tb, false);
    }
    select_doc_tab(app, 1);
#endif
    sync_toolbar_state(app);
}

} // namespace chrome_detail

void build_ide(IdeApp& app, bool start_code, bool start_icon_mode, bool start_light) {
    chrome_detail::init_ide_startup_state(app, start_light);
    chrome_detail::build_menu_and_toolbars(app, start_code);
    chrome_detail::build_document_workspace(app, start_code);
    chrome_detail::build_side_dock_panels(app, start_icon_mode);
    chrome_detail::build_bottom_panels(app);
    chrome_detail::build_status_bar(app);
    chrome_detail::wire_ide_shortcuts_and_events(app, start_code);
}

} // namespace easycore_ide
