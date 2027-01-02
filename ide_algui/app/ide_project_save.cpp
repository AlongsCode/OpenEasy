#include "../../branding/product.h"
#include "ide_project_io_internal.hpp"
#include "dialogs_ide.h"
#include "ide_git_panel.hpp"
#include "ide_mobile_designer.hpp"
#include "ide_universal_designer.hpp"
#include <cctype>

namespace easycore_ide {

void persist_ide_workspace_state(IdeApp& app) {
    if (!app.has_loaded_project || app.empty_workspace || app.restoring_workspace_tabs ||
        app.safe_view_only || app.project_doc.path_utf8.empty() ||
        app.project_doc.project_format != core::ProjectFormat::EzDir) {
        return;
    }
    namespace fs = std::filesystem;
    fs::path manifest = core::utf8_to_fs_path(app.project_doc.path_utf8);
    std::error_code ec;
    if (fs::is_directory(manifest, ec) && !ec) {
        manifest = core::resolve_ez_manifest_path(manifest);
    }
    if (manifest.empty()) return;
    const fs::path ws_path = easy_lang::workspace_file_for_eproj(manifest);
    easy_lang::EzWorkspaceState ws;
    std::string werr;
    if (fs::is_regular_file(ws_path, ec) && !ec) {
        (void)easy_lang::load_ez_workspace_state_file(ws_path, ws, &werr);
    }
    ws.open_tabs.clear();
    ws.active_tab.clear();
    const int32_t sel = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
    for (size_t i = 0; i < app.doc_list.size(); ++i) {
        const auto& d = app.doc_list[i];
        if (d.key.empty() || d.kind == DocTabInfo::Kind::Diff) continue;
        if (is_doc_tab_hidden(app, static_cast<int32_t>(i))) continue;
        easy_lang::EzOpenTab ot;
        ot.file = d.key;
        ot.kind = (d.kind == DocTabInfo::Kind::Form) ? "ui" : "code";
        ot.pinned = false;
        ws.open_tabs.push_back(std::move(ot));
        if (static_cast<int32_t>(i) == sel) ws.active_tab = d.key;
    }
    if (ws.active_tab.empty() && !ws.open_tabs.empty()) ws.active_tab = ws.open_tabs.back().file;
    (void)easy_lang::save_ez_workspace_state_file(ws_path, ws, &werr);
}

void restore_ide_workspace_tabs(IdeApp& app, const easy_lang::EzWorkspaceState& ws) {
    if (!app.has_loaded_project || app.empty_workspace || app.safe_view_only) return;
    app.restoring_workspace_tabs = true;
    std::unordered_set<std::string> saved_keys;
    for (const auto& ot : ws.open_tabs) {
        const std::string& key = ot.file;
        if (key.empty()) continue;
        if (key.starts_with("form:")) {
            const int fi = std::atoi(key.c_str() + 5);
            if (is_project_windowless(app) || fi < 0 ||
                static_cast<size_t>(fi) >= app.project_doc.raw.resource.forms.size()) continue;
        } else if (key == "code:main") {
            if (app.project_doc.raw.program.assemblies.empty()) continue;
        } else if (!key.starts_with("code:")) {
            continue;
        }
        open_doc_by_key(app, key);
        saved_keys.insert(key);
    }
    // 主设计页/主代码页若是软隐藏关闭的，按记录保持隐藏（不强行显示）
    if (!saved_keys.empty()) {
        for (size_t i = 0; i < app.doc_list.size() && i < 2; ++i) {
            const std::string& k = app.doc_list[i].key;
            if (!k.empty() && saved_keys.count(k) == 0u) {
                set_doc_tab_hidden(app, static_cast<int32_t>(i), true);
            }
        }
    }
    if (!ws.active_tab.empty()) {
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            if (app.doc_list[i].key == ws.active_tab) {
                const auto& d = app.doc_list[i];
                const bool valid = !(d.kind == DocTabInfo::Kind::Form && is_project_windowless(app)) &&
                                   !(ws.active_tab == "code:main" && app.project_doc.raw.program.assemblies.empty());
                if (valid) reveal_and_select_doc_tab(app, static_cast<int32_t>(i));
                break;
            }
        }
    }
    app.restoring_workspace_tabs = false;
    persist_ide_workspace_state(app);
}

static bool sync_selected_form(IdeApp& app, size_t form_idx, bool active) {
    std::vector<core::FormUnitSnapshot> snaps;
    if (!app.fne_host.export_form_snapshot(snaps) || snaps.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "无法导出设计窗体：" +
                app.project_doc.raw.resource.forms[form_idx].name);
        return false;
    }
    if (active) {
        snaps[0].width = app.form_w;
        snaps[0].height = app.form_h;
    }
    for (auto& s : snaps) {
        s.locked = (s.id != 0u && app.locked_unit_ids.count(s.id) != 0u);
    }

    std::string err;
    if (!core::sync_form_units_to_project(app.project_doc, form_idx, snaps, err)) {
        log_out(app, ALG_CONSOLE_WARN, "同步设计窗体失败: " + err);
        return false;
    }
    return true;
}


bool sync_active_form_to_doc(IdeApp& app) {
    if (!app.project_doc.loaded) return false;
    const auto& forms = app.project_doc.raw.resource.forms;
    if (app.safe_view_only || is_debug_readonly(app) || forms.empty()) return true;
    if (using_universal(app)) return universal::apply_source(app);
    if (using_mobile_native(app)) return mobile_designer::flush_to_doc(app);
    const auto& host = app.fne_host;
    const uint32_t fid = host.active_form_id();
    // 未打开设计器时沿用文档中的窗体。已打开的窗体不能因宿主异常而静默丢弃。
    if (host.live_units().empty() && !host.has_form(fid)) return true;
    const auto fi = static_cast<size_t>(app.active_form_index);
    if (!host.core_loaded() || fi >= forms.size() ||
        (host.is_bridged() && fid != (forms[fi].id ? forms[fi].id : 0x52010001u + fi))) {
        log_out(app, ALG_CONSOLE_ERROR, "当前设计窗体与工程不一致，无法同步。");
        return false;
    }
    return sync_selected_form(app, fi, true);
}


bool sync_all_forms_to_doc(IdeApp& app) {
    if (!sync_active_form_to_doc(app)) return false;
    if (app.safe_view_only || is_debug_readonly(app) || app.project_doc.raw.resource.forms.empty()) return true;

    if (!using_universal(app) && !using_mobile_native(app) && app.fne_host.is_bridged()) {
        const uint32_t orig_fid = app.fne_host.active_form_id();
        bool all_ok = true;
        for (size_t fi = 0; fi < app.project_doc.raw.resource.forms.size(); ++fi) {
            const auto& f = app.project_doc.raw.resource.forms[fi];
            const uint32_t fid = f.id ? f.id : (0x52010001u + static_cast<uint32_t>(fi));
            if (fid == orig_fid) continue;
            if (!app.fne_host.has_form(fid)) continue;
            if (!app.fne_host.core_loaded() || !app.fne_host.set_active_form(fid)) {
                log_out(app, ALG_CONSOLE_ERROR, "无法切换到后台窗体：" + f.name);
                all_ok = false;
                break;
            }
            if (!sync_selected_form(app, fi, false)) {
                all_ok = false;
                break;
            }
        }
        if (app.fne_host.active_form_id() != orig_fid && !app.fne_host.set_active_form(orig_fid)) {
            log_out(app, ALG_CONSOLE_ERROR, "同步后无法恢复当前设计窗体。");
            return false;
        }
        if (!all_ok) return false;
    }

    // 同步未在设计器打开过的窗体的锁定标志
    for (auto& f : app.project_doc.raw.resource.forms) {
        for (auto& u : f.units) {
            if (u.id == 0u) continue;
            if (app.locked_unit_ids.count(u.id) != 0u) u.flags |= 0x10u;
            else u.flags &= ~0x10u;
        }
    }
    return true;
}

std::unique_ptr<DialogSession> confirm_project_change(
    IdeApp& app, const char* action_title, std::function<void()> on_proceed, bool show) {
    if (!on_proceed) return nullptr;
    const bool debugging_active =
        is_debug_session_active(app) || app.run_session.is_alive() || app.android_build.active();
    if (debugging_active && show) {
        const std::string title_copy = (action_title && action_title[0]) ? std::string(action_title) : std::string{};
        return open_ide_message_dialog(
            app, "询问", "当前正在调试易程序，请问要中止调试吗？",
            "点击“是”先中止正在运行的调试目标，再继续执行当前操作；点击“否”继续调试。",
            nullptr,
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO,
            nullptr,
            [&app, title_copy, proceed = std::move(on_proceed)](int32_t btn, bool) mutable {
                if (btn == ALG_MDLG_BUTTON_YES) {
                    defer_ui_task(app, [&app, title_copy, cb = std::move(proceed)]() mutable {
                        stop_running_project(app);
                        (void)confirm_project_change(
                            app, title_copy.empty() ? nullptr : title_copy.c_str(),
                            std::move(cb), true);
                    });
                }
            },
            show);
    }
    commit_active_input(app);
    if (!is_ide_project_dirty(app)) {
        on_proceed();
        return nullptr;
    }
    const std::string proj_label = !app.project_doc.path_utf8.empty()
        ? core::fs_path_to_utf8(core::utf8_to_fs_path(app.project_doc.path_utf8).filename())
        : (app.project_doc.raw.userInfo.programName.empty() ? std::string("未命名工程")
                                                            : app.project_doc.raw.userInfo.programName);
    const std::string title = (action_title && action_title[0]) ? std::string(action_title) : std::string("保存更改");
    const std::string instr = "是否保存对「" + proj_label + "」的更改？";
    const std::string body =
        "当前工程包含尚未保存的源码或窗口设计修改。\n"
        "点击“是”先保存到磁盘再继续；点击“否”放弃修改；点击“取消”留在当前工程。";
    const std::string footer = app.general_settings.save_backup
        ? "提示：覆写已有 .e 文件前会自动保留同名 .bak 备份。"
        : "提示：当前未开启自动 .bak 备份（可在 settings.json 的 compiler.saveBackup 调整）。";
    return open_ide_message_dialog(
        app, title.c_str(), instr.c_str(), body.c_str(), footer.c_str(),
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO | ALG_MDLG_BUTTON_CANCEL,
        nullptr,
        [&app, proceed = std::move(on_proceed)](int32_t btn, bool) mutable {
            if (btn == ALG_MDLG_BUTTON_YES) {
                defer_ui_task(app, [&app, cb = std::move(proceed)]() mutable {
                    (void)save_current_project(
                        app, false, {},
                        [&app, next = std::move(cb)](bool saved_ok) mutable {
                            if (saved_ok && next) {
                                defer_ui_task(app, std::move(next));
                            }
                        });
                });
            } else if (btn == ALG_MDLG_BUTTON_NO) {
                if (proceed) defer_ui_task(app, std::move(proceed));
            }
        },
        show);
}


void request_exit_ide(IdeApp& app) {
    if (!app.window) return;
    (void)confirm_project_change(app, "退出" OE_IDE, [&app]() {
        if (app.window) alg_window_request_close(app.window);
    });
}


// 工具条保留格内输入焦点，读取整个工程前显式提交未完成的编辑。
void commit_active_input(IdeApp& app) {
    if (is_debug_readonly(app) || app.safe_view_only) return;
    if (app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    if (auto ed = app.active_code_editor()) {
        auto fw = app.window ? alg_window_focused_widget(app.window) : 0;
        if (fw && alg_widget_parent(fw) == ed) alg_widget_set_focus(ed);
    }
}

bool save_current_project(IdeApp& app, bool save_as, const std::string& explicit_path,
                          std::function<void(bool)> on_finished,
                          bool force_utf8_upgrade) {
    if (!ensure_project_doc_ready(app)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存失败：无法初始化工程文档");
        if (on_finished) on_finished(false);
        return false;
    }

    // 1. 安全查看模式保护：禁止静默覆盖未信任原文件，引导用户“另存为副本”
    if (is_debug_readonly(app) && (save_as || app.project_doc.path_utf8.empty() ||
        (!explicit_path.empty() && explicit_path != app.project_doc.path_utf8))) {
        sync_status_and_title(app, "调试期间不能更改工程路径");
        if (on_finished) on_finished(false);
        return false;
    }
    if (app.safe_view_only && explicit_path.empty() && !save_as) {
        open_ide_message_dialog(
            app, "安全查看模式", "当前工程处于只读安全查看模式，不能直接覆盖原文件",
            "为防止未经审计的工程被误覆盖，安全查看模式下不支持直接保存原路径。\n"
            "点击“是”另存为新副本；点击“否”取消本次保存。",
            "如需完整编辑并保存原文件，请先解决完整性或升级问题后重新打开工程。",
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
            [&app, done = std::move(on_finished)](int32_t btn, bool) mutable {
                if (btn == ALG_MDLG_BUTTON_YES) {
                    defer_ui_task(app, [&app, cb = std::move(done)]() mutable {
                        (void)save_current_project(app, /*save_as=*/true, {}, std::move(cb));
                    });
                } else if (done) {
                    done(false);
                }
            },
            true);
        return true;
    }

    commit_active_input(app);
    // 写回前确认语句流已完成转码。
    std::string encoding_error;
    (void)eobjparse::UpgradeProjectToUtf8(app.project_doc.raw, &encoding_error);
    if (!encoding_error.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "保存失败：" + encoding_error);
        if (on_finished) on_finished(false);
        return false;
    }
    app.enc_gb18030 = false;

    // 语句中的组件名按所属窗体解析，先提交最新设计器快照。
    if (!sync_all_forms_to_doc(app)) {
        sync_status_and_title(app, "保存已取消：同步设计窗体失败");
        if (on_finished) on_finished(false);
        return false;
    }
    if (!sync_all_code_editors_to_doc(app, CodeSync::Save)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存已取消：无法写入工程声明或重建语句索引，请查看错误列表");
        if (on_finished) on_finished(false);
        return false;
    }
    refresh_resource_duplicate_marks(app);

    std::string target = explicit_path;
    if (target.empty() && !save_as) target = app.project_doc.path_utf8;
    if (target.empty()) {
        auto shared_done = std::make_shared<std::function<void(bool)>>(std::move(on_finished));
        open_ide_file_dialog(
            app, ALGUI_FILE_DLG_SAVE,
            save_as ? "另存为易镜工程 (*.eproj)" : "保存易镜工程 (*.eproj)",
            "易镜工程 (*.eproj)|*.eproj|易语言二进制工程 (*.e)|*.e|所有文件 (*.*)|*.*",
            [&app, shared_done, force_utf8_upgrade](const std::string& chosen) {
                std::string path = chosen;
                if (!path.empty()) {
                    const auto chosen_p = core::utf8_to_fs_path(path);
                    std::string ext_low = core::fs_path_to_utf8(chosen_p.extension());
                    for (char& c : ext_low) {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    if (ext_low != ".e" && ext_low != ".eproj") {
                        path += ".eproj";
                    }
                }
                auto cb = shared_done ? std::move(*shared_done) : std::function<void(bool)>{};
                (void)save_current_project(app, false, path, std::move(cb), force_utf8_upgrade);
            },
            true, 0,
            [shared_done]() {
                if (shared_done && *shared_done) {
                    auto cb = std::move(*shared_done);
                    cb(false);
                }
            },
            "eproj");
        return true;
    }

    if (app.safe_view_only && !app.project_doc.path_utf8.empty()) {
        std::error_code ec;
        if (target == app.project_doc.path_utf8 ||
            std::filesystem::equivalent(core::utf8_to_fs_path(target),
                                        core::utf8_to_fs_path(app.project_doc.path_utf8), ec)) {
            sync_status_and_title(app, "安全查看模式下不能覆盖原工程，请另存为新副本");
            if (on_finished) on_finished(false);
            return false;
        }
    }

    const auto target_path = core::utf8_to_fs_path(target);
    const bool save_as_ez =
        core::is_ez_project_path(target_path) ||
        (explicit_path.empty() && !save_as &&
         app.project_doc.project_format == core::ProjectFormat::EzDir);
    if (save_as_ez) {
        core::EzSaveOptions ez_opts;
        const int32_t sel_tab = app.doc_tabs ? algui_tab_selected(app.doc_tabs) : -1;
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            const auto& d = app.doc_list[i];
            if (d.key.empty() || d.kind == DocTabInfo::Kind::Diff) continue;
            easy_lang::EzOpenTab ot;
            ot.file = d.key;
            ot.kind = (d.kind == DocTabInfo::Kind::Form) ? "ui" : "code";
            ez_opts.open_tabs.push_back(std::move(ot));
            if (static_cast<int32_t>(i) == sel_tab) {
                ez_opts.active_tab = d.key;
            }
        }
        for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
            const std::string stem = lib_stem_lower(summary.file_name);
            if (!stem.empty()) ez_opts.ide_enabled_libraries.push_back(stem);
        }
        if (const auto* act_cond = app.project_doc.raw.compileConditions.ActiveLabel()) {
            ez_opts.active_condition_profile = *act_cond;
        }

        std::string err;
        const std::string proj_label = easy_lang::is_eproj_path(target_path)
            ? core::fs_path_to_utf8(target_path.stem())
            : core::fs_path_to_utf8(core::resolve_ez_project_root(target_path).filename());
        if (!proj_label.empty() &&
            (app.project_doc.raw.userInfo.programName.empty() ||
             app.project_doc.raw.userInfo.programName == "新建程序")) {
            app.project_doc.raw.userInfo.programName = proj_label;
        }
        std::filesystem::path written_manifest;
        if (!core::save_project_as_ez_dir(
                app.project_doc, app.sdk_meta, target_path, ez_opts, err, &written_manifest)) {
            log_out(app, ALG_CONSOLE_ERROR, "保存 Easy 工程失败: " + err);
            sync_status_and_title(app, ("保存 Easy 工程失败: " + err).c_str());
            show_ide_toast(app, "保存 Easy 工程失败", 3);
            if (on_finished) on_finished(false);
            return false;
        }
        app.project_doc.project_format = core::ProjectFormat::EzDir;
        app.project_doc.path_utf8 = core::fs_path_to_utf8(
            !written_manifest.empty() ? written_manifest : target_path);
        app.project_doc.file_sha256 = ec::platform::sha256_file_hex(app.project_doc.path_utf8);
        app.project_doc.dirty = false;
        clear_all_doc_tabs_unsaved(app);
        app.enc_gb18030 = false;
        (void)sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/false);
        if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
            app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
            rebuild_recent_files_menu(app);
        }
        log_out(app, ALG_CONSOLE_INFO, "已保存 Easy 工程: " + app.project_doc.path_utf8);
        sync_status_and_title(app, ("已保存: " + app.project_doc.path_utf8).c_str());
        show_ide_toast(app, "已保存 Easy 工程", 1);
        revalidate_all_code_tabs(app);
        refresh_git_panel_status(app, false);
        if (on_finished) on_finished(true);
        return true;
    }

    core::SaveProjectOptions sopt;
    sopt.create_backup = app.general_settings.save_backup;
    sopt.verify_roundtrip = true;
    sopt.upgrade_to_utf8 = true;
    core::SaveProjectStats stats;
    std::string err;
    if (!core::save_project_to_file(app.project_doc, target, err, sopt, &stats)) {
        log_out(app, ALG_CONSOLE_ERROR, "保存工程失败: " + err);
        sync_status_and_title(app, ("保存失败: " + err).c_str());
        show_ide_toast(app, "保存工程失败", 3);
        if (on_finished) on_finished(false);
        return false;
    }
    clear_all_doc_tabs_unsaved(app);
    app.enc_gb18030 = false;
    if (sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/false)) {
        if (!app.safe_view_only && app.fne_host.core_loaded()) {
            app.sdk_meta.clear_extra_libraries();
            (void)app.fne_host.populate_sdk_metadata(app.sdk_meta, app.project_doc.raw.Charset());
            rebuild_toolbox(app);
            refresh_all_code_editor_syntax_words(app);
        }
        populate_library_tree(app);
    }
    if (!app.project_doc.path_utf8.empty() && !app.suppress_mru_persist) {
        app.recent_files = core::record_ide_recent_file(app.project_doc.path_utf8, 10);
        rebuild_recent_files_menu(app);
    }
    size_t pending = 0;
    for (const auto& h : app.project_doc.raw.program.handlers)
        pending += core::count_pending_statements(h);
    const std::string pending_info = pending ? " | 已保留 " + std::to_string(pending) + " 行待预编译源码" : "";
    const std::string detail =
        "已保存工程: " + app.project_doc.path_utf8 +
        "  [校验通过: 段=" + std::to_string(stats.sections) +
        " 程序集=" + std::to_string(stats.assemblies) +
        " 子程序=" + std::to_string(stats.handlers) +
        " 窗口=" + std::to_string(stats.forms) +
        " 组件=" + std::to_string(stats.units) +
        (stats.backup_written ? " | 已备份 .bak" : "") +
        (app.project_doc.raw.wasEncrypted ? " | WTLE加密" : "") + "]" + pending_info;
    log_out(app, ALG_CONSOLE_INFO, detail);
    sync_status_and_title(app, ("已保存: " + app.project_doc.path_utf8 + pending_info).c_str());
    show_ide_toast(app, "已保存工程", 1);
    refresh_git_panel_status(app, false);
    if (on_finished) on_finished(true);
    return true;
}

} // namespace easycore_ide
