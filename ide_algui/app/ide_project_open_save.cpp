#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_ai_panel.hpp"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_launcher.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include "ide_core/ide_universal_symbols.hpp"
#include <eobjparse/library_identity.hpp>

namespace easycore_ide {

bool ensure_project_doc_ready(IdeApp& app) {
    if (app.empty_workspace) {
        sync_status_and_title(app, "当前未打开工程，请先新建或打开 .e 工程");
        return false;
    }
    if (app.project_doc.loaded) return true;
    core::IdeProjectDoc doc;
#ifdef _WIN32
    const auto fallback_kind = core::ProjectTemplateKind::WinForm;
#else
    const auto fallback_kind = core::ProjectTemplateKind::LinuxConsole;
#endif
    if (!core::create_new_project(fallback_kind, "新建程序",
                                  current_core_meta(app), doc,
                                  app.general_settings.effective_entry_preference())) {
        return false;
    }
    reset_ai_panel_for_project_change(app);
    app.android_signing = {};
    if (!app.project_doc.path_utf8.empty() && app.project_doc.path_utf8 != doc.path_utf8) {
        core::clear_deferred_ez_project(app.project_doc.path_utf8);
    }
    app.project_doc = std::move(doc);
    app.has_loaded_project = true;
    app.safe_view_only = false;
    app.prog_tree_expanded.clear();
    app.prog_tree_expanded.insert("label:程序数据");
    return sync_active_form_to_doc(app);
}

void install_project_doc(IdeApp& app, core::IdeProjectDoc doc, bool trusted,
                         bool open_designer_if_form) {
    if (is_debug_readonly(app)) return;
    if (trusted && (doc.raw.program.libraries.empty() ||
        edk::runtime::from_guid(doc.raw.program.libraries.front().guid) != edk::runtime::CoreKind::Ert)) {
        log_out(app, ALG_CONSOLE_ERROR, "请先将旧工程转换为 ERT 工程。");
        return;
    }
    reset_ai_panel_for_project_change(app);
    exit_empty_workspace(app);
    app.prog_tree_expanded.clear();
    // 程序树默认只展开「程序数据」根节点，其余分组/子节点保持收缩。
    app.prog_tree_expanded.insert("label:程序数据");
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    universal::reset(app);
    mobile_designer::reset(app);
    while (app.doc_tabs && algui_tab_count(app.doc_tabs) > 2) {
        const int32_t last = algui_tab_count(app.doc_tabs) - 1;
        if (last >= 0 && static_cast<size_t>(last) < app.doc_list.size() &&
            app.doc_list[static_cast<size_t>(last)].kind == DocTabInfo::Kind::Diff) {
            release_diff_tab_state(app.doc_list[static_cast<size_t>(last)].page);
        }
        algui_tab_close_page(app.doc_tabs, last);
        if (app.doc_list.size() > 2) app.doc_list.pop_back();
    }

    for (auto& tab : app.doc_list) {
        tab.design_selection.clear();
        tab.target_visibility = DocTabInfo::TargetVisibility::Normal;
    }
    app.android_signing = {};
    if (!app.project_doc.path_utf8.empty() && app.project_doc.path_utf8 != doc.path_utf8) {
        core::clear_deferred_ez_project(app.project_doc.path_utf8);
    }
    app.project_doc = std::move(doc);
    const auto& raw = app.project_doc.raw;
    app.has_loaded_project = true;
    app.safe_view_only = !trusted;
    if (app.code_editor) algui_code_editor_set_readonly(app.code_editor, app.safe_view_only);
    app.enc_gb18030 = false;
    app.toolbox_drop_seq = 0;
    app.locked_unit_ids.clear();
    app.designer_undo.clear();
    app.nav_history.clear();
    app.selected_live_unit = 0;
    app.selected_live_units.clear();
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0;
    // 同步当前工程目录支持库缺库回退（空白工程传空串，切工程自动清理旧目录条目）
    sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/true);
    // 先载入工程支持库，再为全部设计页解析组件类型。尚未打开的窗口也参与补全。
    std::vector<MissingLibIssue> missing_libs;
    load_trusted_project_libraries(app, trusted, &missing_libs);
    if (trusted && app.fne_host.core_loaded() &&
        app.project_doc.source_charset == eobjparse::text::Charset::Gbk &&
        !app.project_doc.win32_props_converted_from_gbk &&
        !raw.resource.forms.empty()) {
        (void)app.fne_host.convert_project_win32_properties(app.project_doc.raw, /*to_gbk=*/false);
        app.project_doc.win32_props_converted_from_gbk = true;
    }
    for (size_t fi = 0; fi < raw.resource.forms.size(); ++fi) {
        if (using_universal(app) && !core::sync_universal_form(app.project_doc.raw, fi, app.sdk_meta))
            log_out(app, ALG_CONSOLE_WARN, "无法同步窗口布局，请检查布局常量：" + raw.resource.forms[fi].name);
        for (const auto& unit : raw.resource.forms[fi].units) {
            if ((unit.flags & 0x10u) != 0u && unit.id != 0u)
                app.locked_unit_ids.insert(unit.id);
        }
    }

    const bool has_forms = !is_project_windowless(app);
    sync_win32_dsl_panel(app);
    if (has_forms && using_universal(app)) {
        universal::mount(app);
    } else if (has_forms && using_mobile_native(app)) {
        mobile_designer::mount(app, 0);
    } else if (has_forms) {
        const auto& f0 = raw.resource.forms.front();
        const std::string form_name = f0.name.empty() ? "_启动窗口" : f0.name;
        app.form_title = form_name;
        if (!f0.units.empty()) {
            app.form_w = std::clamp(f0.units.front().width > 0 ? f0.units.front().width : 380, 140, 4096);
            app.form_h = std::clamp(f0.units.front().height > 0 ? f0.units.front().height : 250, 100, 4096);
        } else {
            app.form_w = 380;
            app.form_h = 250;
        }
        if (app.doc_tabs && !app.doc_list.empty()) {
            const std::string tab0 = form_name + ":1";
            algui_tab_set_page_title(app.doc_tabs, 0, tab0.c_str());
            app.doc_list[0].title = tab0;
            app.doc_list[0].form_index = 0;
            app.doc_list[0].form_id = f0.id ? f0.id : 0x52010001u;
        }
        set_form0_tab_visible(app, true);
        app.active_form_index = 0;
        if (trusted && app.fne_host.core_loaded() && (app.fne_host.is_bridged() || app.native_host)) {
            std::string form_err;
            app.fne_host.destroy_all_forms();
            app.fne_host.set_grid_options(app.show_grid, 8, 8);
            const alg_native_handle nh = app.native_host ? alg_native_host_handle(app.native_host) : alg_native_handle{};
            if (app.fne_host.load_form_from_project(nh, f0, form_err)) {
                reset_designer_scroll(active_designer_canvas(app));
                sync_native_form(app);
                refresh_prop_target_combo(app, 0);
            } else {
                log_out(app, ALG_CONSOLE_WARN, "载入实时设计窗体失败: " + form_err);
            }
        }
    } else {
        // 非窗口工程（控制台 / DLL / 易模块 / Linux 控制台 / Linux 模块）：隐藏设计页签并彻底清理前序窗体宿主与属性栏
        app.active_form_index = -1;
        app.fne_host.destroy_all_forms();
        if (app.designer_frame_img) {
            alg_image_destroy(app.designer_frame_img);
            app.designer_frame_img = 0;
        }
        app.live_props.clear();
        app.prop_target_labels = {"(当前工程无窗口组件)"};
        app.selected_live_unit = 0;
        if (app.prop_target) {
            app.prop_target_syncing = true;
            const alg_item_model empty_m = make_string_vec_model(&app.prop_target_labels);
            algui_combo_box_set_model(app.prop_target, &empty_m);
            algui_combo_box_set_selected(app.prop_target, 0);
            app.prop_target_syncing = false;
        }
        if (app.prop_grid) algui_prop_grid_clear(app.prop_grid);
        refresh_prop_event_combo(app);
        if (app.doc_tabs && !app.doc_list.empty()) {
            auto& tab = app.doc_list[0];
            tab.title.clear();
            tab.form_index = -1;
            tab.form_id = 0u;
#ifdef _WIN32
            if (win32_design_inactive(app) && !raw.resource.forms.empty()) {
                // 在 Linux 目标下打开工程时保留设计页索引，切回 Windows 后再加载窗体。
                const auto& f0 = raw.resource.forms.front();
                tab.title = (f0.name.empty() ? std::string("_启动窗口") : f0.name) + ":1";
                tab.form_index = 0;
                tab.form_id = f0.id ? f0.id : 0x52010001u;
                tab.target_visibility = DocTabInfo::TargetVisibility::WasActive;
            }
#endif
            algui_tab_set_page_title(app.doc_tabs, 0, tab.title.c_str());
        }
        set_form0_tab_visible(app, false);
        sync_native_form(app);
    }

    const bool has_assemblies = !raw.program.assemblies.empty();
    const bool hide_code_main = !has_assemblies && has_forms;
    std::string main_title = "程序集1";
    std::string main_src;
    if (has_assemblies) {
        const auto& a0 = raw.program.assemblies[0];
        if (!a0.name.empty()) main_title = a0.name;
        main_src = ec::core::format_assembly_source(raw, 0, &app.sdk_meta);
    } else if (hide_code_main) {
        // 对齐原版易语言：新建窗口工程默认无程序集，隐藏主代码页签，待首次添加事件或插入程序集时自动显露
        main_title.clear();
        main_src.clear();
    } else {
        main_title = "全局变量表";
        main_src = ec::core::format_globals_source(raw);
    }
    if (app.doc_tabs && app.doc_list.size() >= 2) {
        algui_tab_set_page_title(app.doc_tabs, 1, main_title.c_str());
        app.doc_list[1].title = main_title;
        app.doc_list[1].asm_index = has_assemblies ? 0 : -1;
        app.doc_list[1].dirty = false;
        set_doc_tab_hidden(app, 1, hide_code_main);
    }
    sync_docs_empty_view(app);
    clear_all_doc_tabs_unsaved(app);
    if (app.code_editor) {
        int32_t err_line = 0;
        algui_code_editor_load_source(app.code_editor, main_src.c_str(), &err_line);
        update_condition_rows(app, app.code_editor);
        if (err_line > 0) {
            log_out(app, ALG_CONSOLE_WARN, "主代码页解析第 " + std::to_string(err_line) + " 行异常");
        }
    }

    app.build_diagnostics.clear();
    if (!missing_libs.empty()) {
        const std::string proj_name = raw.userInfo.programName.empty() ? "当前工程" : raw.userInfo.programName;
        for (const auto& ml : missing_libs) {
            std::string ver_s = (ml.major > 0 || ml.minor > 0)
                ? (std::to_string(ml.major) + "." + std::to_string(ml.minor) + "版")
                : std::string{};
            std::string title_s = ml.name.empty() ? ml.file : (ml.name + (ver_s.empty() ? "" : (" " + ver_s)));
            std::string msg = "不能载入支持库“" + title_s + "”，文件名“" + ml.file + "”";
            if (!ml.guid.empty()) msg += "，数字签名“" + ml.guid + "”";
            if (!ml.reason.empty()) msg += "（" + ml.reason + "）";
            app.build_diagnostics.push_back(core::BuildDiagnostic{
                0, "L0001", msg, proj_name, ml.file, 0, 0, 0});
        }
    }
    rebuild_error_list(app);
    // 工程打开后先做一遍轻量校验，让已加载的源码页立即在错误列表/行首显示错误与警告
    revalidate_all_code_tabs(app);
    app.global_search_hits.clear();
    if (app.sym_list) algui::ListView(app.sym_list).clear_rows();
    update_search_results_summary(app);
    populate_program_tree(app);
    populate_library_tree(app);
    const bool show_form = has_forms && (using_universal(app) || using_mobile_native(app) || hide_code_main || (open_designer_if_form && trusted));
    select_doc_tab(app, show_form ? 0 : 1);

    if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
        app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
        rebuild_recent_files_menu(app);
    }

    const std::string display_path = app.project_doc.path_utf8.empty()
        ? (raw.userInfo.programName.empty() ? "<新建工程>" : raw.userInfo.programName)
        : app.project_doc.path_utf8;
    const std::string summary =
        "已加载工程: " + display_path +
        "  [" + std::string(eobjparse::text::CharsetName(raw.Charset())) +
        " | 目标=" + std::string(eobjparse::sections::CompileTargetName(raw.systemInfo.target)) +
        " | 程序集=" + std::to_string(raw.program.assemblies.size()) +
        " 子程序=" + std::to_string(raw.program.handlers.size()) +
        " 窗口=" + std::to_string(raw.resource.forms.size()) +
        (trusted ? " | 已信任支持库]" : " | 仅安全查看模式(零第三方执行)]");
    log_out(app, ALG_CONSOLE_INFO, summary);
    if (!missing_libs.empty()) {
        if (app.dock && app.slot_errors) {
            algui::DockPane(app.dock).set_pane_visible(app.slot_errors, true).select(app.slot_errors);
        }
        sync_status_and_title(app, ("警告：缺少 " + std::to_string(missing_libs.size()) + " 个工程引用支持库（详见错误列表）").c_str());
        std::string summary_line = "缺少 " + std::to_string(missing_libs.size()) +
                                   " 个工程引用支持库，详见错误列表：";
        for (size_t i = 0; i < missing_libs.size(); ++i) {
            const auto& ml = missing_libs[i];
            if (i) summary_line += "；";
            summary_line += ml.name.empty() ? ml.file : ml.name;
            if (!ml.file.empty()) summary_line += "（" + ml.file + "）";
        }
        log_out(app, ALG_CONSOLE_ERROR, summary_line);
        if (!app.suppress_mru_persist) {
            std::string first_missing;
            std::string body =
                "这是支持库缺失（不是编译工具链问题）。\n"
                "对应组件在设计器里会先显示为红色占位框，原属性数据已保留；\n"
                "在装齐支持库前不建议覆盖保存原工程。\n";
            for (const auto& ml : missing_libs) {
                if (first_missing.empty() && !ml.file.empty()) {
                    first_missing = ml.file;
                    if (first_missing.size() > 4) {
                        std::string ext = first_missing.substr(first_missing.size() - 4);
                        for (char& ch : ext) {
                            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
                        }
                        if (ext == ".fne" || ext == ".fnr") first_missing.resize(first_missing.size() - 4);
                    }
                }
                const std::string ver_s = (ml.major > 0 || ml.minor > 0)
                    ? (std::to_string(ml.major) + "." + std::to_string(ml.minor) + "版")
                    : std::string{};
                const std::string disp = ml.name.empty() ? ml.file : (ml.name + (ver_s.empty() ? "" : (" " + ver_s)));
                body += "\n★ 缺少支持库：" + disp + "（" + ml.file + "）";
                if (!ml.guid.empty()) body += "\n    数字签名：" + ml.guid;
                if (!ml.reason.empty()) body += "\n    原因：" + ml.reason;
            }
            const std::string footer =
                "菜单路径：点击「T.工具 -> 支持库包管理...」在线安装，或点击「T.工具 -> L.支持库配置...」检查本地目录。\n"
                "点击「是」立即打开支持库包管理。";
            defer_ui_task(app, [&app, body, footer, first_missing]() {
                open_ide_message_dialog(
                    app, "缺少支持库", "工程引用的支持库未安装",
                    body.c_str(), footer.c_str(),
                    ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
                    [&app, first_missing](int32_t btn, bool) {
                        if (btn == ALG_MDLG_BUTTON_YES) {
                            open_pkg_manager_dialog(app, true, first_missing);
                        }
                    },
                    true);
            });
        }
    } else {
        sync_status_and_title(app);
    }

    // 检测工程引用的旧版 krnln .ec 易模块：未加密旧版支持一键点击同意自动升级为 ERT 兼容模块，
    // WTLE 加密或受保护旧版模块在输出栏给出明确提示。
    if (trusted && !app.project_doc.raw.moduleRecords.modules.empty()) {
        std::vector<size_t> upgradable_ec_indices;
        const auto& mods = app.project_doc.raw.moduleRecords.modules;
        for (size_t mi = 0; mi < mods.size(); ++mi) {
            const auto& m = mods[mi];
            const std::string resolved = core::resolve_module_reference_path_cached(
                m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
            if (resolved.empty()) continue;
            const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
            const auto st = probe_ec_module_status_cached(app, resolved, pw);
            if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Legacy &&
                !st.was_encrypted && !st.protected_module) {
                upgradable_ec_indices.push_back(mi);
            } else if (st.loaded && st.runtime_kind == core::EcRuntimeKind::Ert &&
                       st.has_pending_statements) {
                // 含旧版迁移器残留待预编译语句的 .ert.ec：若同目录存在原 .ec 且迁移器已升级，自动重新转换修复
                upgradable_ec_indices.push_back(mi);
            } else if (st.runtime_kind == core::EcRuntimeKind::Legacy &&
                       (st.was_encrypted || st.protected_module || st.needs_password || st.wrong_password)) {
                log_out(app, ALG_CONSOLE_WARN,
                        "检测到加密/受保护旧版易模块「" + (m.name.empty() ? m.path : m.name) +
                        "」，无法直接自动升级，请提供未加密源码重新编译为 ERT 易模块。");
            }
        }
        if (!upgradable_ec_indices.empty() && !app.suppress_mru_persist) {
            defer_ui_task(app, [&app, indices = std::move(upgradable_ec_indices)]() mutable {
                offer_legacy_ec_migration(app, std::move(indices));
            });
        }
    }
    refresh_git_panel_status(app, true);
}


bool create_new_project_in_workspace(IdeApp& app, core::ProjectTemplateKind kind,
                                     const std::string& project_name_utf8,
                                     const std::string& project_dir_utf8) {
    if (is_debug_readonly(app)) return false;
#ifndef _WIN32
    if (kind == core::ProjectTemplateKind::WinForm) {
        log_out(app, ALG_CONSOLE_WARN, "Linux 平台不支持创建 Windows 窗口程序");
        sync_status_and_title(app, "Linux 平台不支持创建 Windows 窗口程序");
        return false;
    }
#endif
    core::IdeProjectDoc doc;
    const auto meta = current_core_meta(app);
    if (!app.fne_host.core_loaded() || edk::runtime::from_guid(meta.guid) != edk::runtime::CoreKind::Ert) {
        log_out(app, ALG_CONSOLE_ERROR, "新建工程需要 ERT 运行时。");
        return false;
    }
#ifdef _WIN32
    const auto ui = core::project_ui_kind(static_cast<eobjparse::sections::CompileTarget>(kind));
    if (ui != edk::runtime::UiKind::None) {
        const bool algui = ui == edk::runtime::UiKind::AlGui;
        const char* stem = algui ? "algui" : "win32";
        const auto guid = algui ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
        if (app.fne_host.find_scanned_index(stem, guid) == std::string::npos) {
            const auto why = std::string("新建此类工程需要 ") + stem + ".fne，请检查支持库目录。";
            log_out(app, ALG_CONSOLE_ERROR, why);
            sync_status_and_title(app, why.c_str());
            return false;
        }
    }
#endif
    (void)app.run_session.stop();
    if (!core::create_new_project(kind, project_name_utf8, meta, doc,
                                  app.general_settings.effective_entry_preference())) {
        log_out(app, ALG_CONSOLE_ERROR, "新建空白工程失败");
        return false;
    }
    // 对齐原版 e.exe / MFC：新建 Windows 工程自动继承「支持库配置」中当前已启用的扩展支持库
    const bool is_linux_tpl =
        (kind == core::ProjectTemplateKind::LinuxConsole || kind == core::ProjectTemplateKind::LinuxModule);
    const bool is_mobile_tpl =
        eobjparse::sections::IsMobileNativeTarget(static_cast<eobjparse::sections::CompileTarget>(kind));
    if (!is_linux_tpl && !is_mobile_tpl && kind != core::ProjectTemplateKind::UniversalApp) {
        const auto active_libs = app.fne_host.active_libraries();
        for (const auto& [slot, summary] : active_libs) {
            if (slot == 0u || summary.is_com || summary.from_project_dir || summary.guid.empty()) continue;
            // UI providers belong to their templates. An active library from the
            // last document is not a dependency of a new console project.
            if (edk::runtime::same_id(summary.guid, edk::abi::kAlGuiLibraryGuid) ||
                edk::runtime::same_id(summary.guid, edk::abi::kWin32LibraryGuid)) continue;
            const std::string stem = lib_stem_lower(summary.file_name);
            if (stem.empty() || core::is_core_lib_stem(stem)) continue;
            bool exists = false;
            for (const auto& existing : doc.raw.program.libraries) {
                if (eobjparse::library_identity::same(existing.file, existing.guid, stem, summary.guid)) { exists = true; break; }
                if (lib_stem_lower(existing.file) == stem) { exists = true; break; }
            }
            if (exists) continue;
            eobjparse::sections::LibraryDescriptor desc{};
            desc.file = stem;
            desc.guid = summary.guid;
            desc.name = summary.name.empty() ? stem : summary.name;
            desc.major = summary.major_ver;
            desc.minor = summary.minor_ver;
            doc.raw.program.libraries.push_back(std::move(desc));
        }
        core::sync_library_requirements(doc.raw);
    }
    if (kind == core::ProjectTemplateKind::WinForm && active_build_arch(app) == core::BuildArch::LinuxX64)
        app.general_settings.target_arch = core::build_arch_key(core::BuildArch::X64);

    // 新建非模块工程时自动引用用户配置的「自动加载」易模块（无头自检模式跳过以保持测试确定性）
    std::vector<std::string> auto_loaded_names;
    if (!app.suppress_mru_persist &&
        !app.general_settings.auto_load_modules.empty() &&
        !is_mobile_tpl &&
        kind != core::ProjectTemplateKind::WinModule &&
        kind != core::ProjectTemplateKind::LinuxModule) {
        namespace fs = std::filesystem;
        for (const auto& mod_path : app.general_settings.auto_load_modules) {
            if (mod_path.empty()) continue;
            std::error_code mec;
            const fs::path mp = core::utf8_to_fs_path(mod_path);
            if (!fs::is_regular_file(mp, mec) || mec) continue;
            const std::string pw = core::lookup_saved_module_password(
                app.general_settings.saved_module_passwords, mod_path);
            std::string add_err;
            if (core::add_module_reference(doc.raw, mod_path, pw, add_err)) {
                auto_loaded_names.push_back(core::fs_path_to_utf8(mp.filename()));
            } else if (!add_err.empty()) {
                log_out(app, ALG_CONSOLE_WARN, "自动加载模块失败 [" + mod_path + "]: " + add_err);
            }
        }
    }

    // 指定创建路径：新工程直接保存到该目录（Easy 文本工程，目录名作为工程名）
    if (!project_dir_utf8.empty()) {
        namespace fs = std::filesystem;
        size_t b = 0, e = project_dir_utf8.size();
        while (b < e && (project_dir_utf8[b] == ' ' || project_dir_utf8[b] == '\t' ||
                         project_dir_utf8[b] == '\r' || project_dir_utf8[b] == '\n')) ++b;
        while (e > b && (project_dir_utf8[e - 1] == ' ' || project_dir_utf8[e - 1] == '\t' ||
                         project_dir_utf8[e - 1] == '\r' || project_dir_utf8[e - 1] == '\n')) --e;
        const std::string dir_utf8 = project_dir_utf8.substr(b, e - b);
        auto fail = [&app](const std::string& msg) {
            log_out(app, ALG_CONSOLE_ERROR, msg);
            sync_status_and_title(app, msg.c_str());
            open_ide_message_dialog(app, "新建工程失败", "无法在指定创建路径创建工程",
                                    msg.c_str(), nullptr, ALG_MDLG_BUTTON_OK, nullptr);
            return false;
        };
        if (dir_utf8.empty()) return fail("创建路径为空，请先设置创建路径。");
        const fs::path dir_path = core::utf8_to_fs_path(dir_utf8);
        std::error_code ec;
        if (fs::exists(dir_path, ec) && !fs::is_directory(dir_path, ec)) {
            return fail("创建路径不是目录：" + dir_utf8);
        }
        ec.clear();
        if (fs::is_directory(dir_path, ec) && !fs::is_empty(dir_path, ec)) {
            return fail("创建路径不是空目录，请选择空目录或输入不存在的目录名：" + dir_utf8);
        }
        fs::path leaf = dir_path.filename();
        if (leaf.empty()) leaf = dir_path.parent_path().filename();
        const std::string folder_name = core::fs_path_to_utf8(leaf);
        if (folder_name.empty()) {
            return fail("无法从创建路径取得工程名，请指定具体目录（如 D:/Projects/MyApp）：" + dir_utf8);
        }
        ec.clear();
        fs::create_directories(dir_path, ec);
        if (ec) {
            return fail("无法创建目录：" + dir_utf8 + "（" + ec.message() + "）");
        }
        doc.raw.userInfo.programName = folder_name;
        fs::path manifest_path;
        if (is_mobile_tpl) {
            std::string scaffold_err;
            if (!core::scaffold_mobile_native_project_dir(
                    doc.raw.systemInfo.target, folder_name, dir_path, manifest_path, scaffold_err)) {
                return fail("写入移动原生 Easy 工程失败：" + scaffold_err);
            }
        } else {
            core::EzSaveOptions ez_opts;
            std::string save_err;
            fs::path written_manifest;
            if (!core::save_project_as_ez_dir(doc, app.sdk_meta, dir_path, ez_opts, save_err, &written_manifest)) {
                return fail("写入 Easy 工程失败：" + save_err);
            }
            manifest_path = !written_manifest.empty()
                ? written_manifest
                : (dir_path / core::utf8_to_fs_path(easy_lang::default_eproj_filename(folder_name)));
        }
        doc.project_format = core::ProjectFormat::EzDir;
        doc.path_utf8 = core::fs_path_to_utf8(manifest_path);
        doc.file_sha256 = ec::platform::sha256_file_hex(doc.path_utf8);
        doc.dirty = false;
        app.trust_registry.trust_project(doc.raw, doc.file_sha256);
        remember_ide_file_dialog_dir(app, ALGUI_FILE_DLG_FOLDER, dir_utf8);
    }
    install_project_doc(app, std::move(doc), /*trusted=*/true, /*open_designer_if_form=*/true);
    if (!app.suppress_mru_persist) {
        core::record_ide_recent_template(app.general_settings, launcher_template_key(kind));
        (void)core::save_ide_general_settings(app.general_settings);
    }
    if (!auto_loaded_names.empty()) {
        std::string joined;
        for (size_t i = 0; i < auto_loaded_names.size(); ++i) {
            if (i > 0) joined += ", ";
            joined += auto_loaded_names[i];
        }
        log_out(app, ALG_CONSOLE_INFO, "已自动加载常用模块: " + joined);
    }
    if (!app.project_doc.path_utf8.empty()) {
        log_out(app, ALG_CONSOLE_INFO,
                std::string("已新建 ") + core::template_kind_title(kind) + " 工程: " + app.project_doc.path_utf8);
        sync_status_and_title(app, ("已创建工程: " + app.project_doc.path_utf8).c_str());
        show_ide_toast(app, "已创建工程", 1);
    } else {
        log_out(app, ALG_CONSOLE_INFO,
                std::string("已新建 ") + core::template_kind_title(kind) + " 工程");
    }
    return true;
}

void request_new_project_page(IdeApp& app) {
    if (is_debug_readonly(app)) return;
    // 无头自检或未启用独立向导时沿用嵌入式起始页，确保既有测试与偏好完全兼容
    if (app.suppress_mru_persist || !app.general_settings.show_start_window) {
        (void)confirm_project_change(app, "新建工程", [&app]() {
            enter_empty_workspace(app, "新建工程：在起始页选择模板与创建路径");
        });
        return;
    }
    (void)confirm_project_change(app, "新建工程", [&app]() {
        const LauncherResult lr = run_ide_launcher(app, LauncherPage::Templates, app.window);
        if (lr.action == LauncherAction::CreateProject) {
            if (create_new_project_in_workspace(app, lr.template_kind, lr.project_name, lr.project_dir)) {
                apply_launcher_mobile_package_override(app.project_doc.path_utf8, lr.mobile_package);
            }
        } else if (lr.action == LauncherAction::OpenProjectFile && !lr.project_path.empty()) {
            request_open_eproject(app, lr.project_path, true);
        } else if (lr.action == LauncherAction::OpenProjectDialog) {
            request_open_eproject_dialog(app);
        }
    });
}

} // namespace easycore_ide
