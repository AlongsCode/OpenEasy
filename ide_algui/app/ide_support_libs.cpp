#include "ide_app.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_window_types.hpp"

#include <set>
#include <unordered_set>

namespace easycore_ide {

std::string lib_stem_lower(std::string_view file_or_stem) {
    return core::normalize_core_aware_lib_stem(file_or_stem);
}


core::IdeLibCacheEntry make_lib_cache_entry(const FneLibrarySummary& s, bool trusted) {
    core::IdeLibCacheEntry e;
    e.sha256 = s.sha256;
    e.file_name = s.file_name;
    e.name = s.name;
    e.guid = s.guid;
    e.explain = s.explain;
    e.major_ver = s.major_ver;
    e.minor_ver = s.minor_ver;
    e.os_mask = s.os_mask;
    e.ext_os_mask = s.ext_os_mask ? s.ext_os_mask : edk::platform::from_legacy_bits(s.os_mask);
    e.cmd_count = s.cmd_count;
    e.type_count = s.type_count;
    e.const_count = s.const_count;
    e.win_unit_count = std::max<int32_t>(s.win_unit_count, static_cast<int32_t>(s.win_units.size()));
    e.categories = s.categories;
    e.trusted = trusted;
    return e;
}


void enrich_scanned_from_cache(IdeApp& app) {
    if (app.lib_meta_cache.empty()) return;
    std::unordered_set<std::string> cached_files;
    cached_files.reserve(app.lib_meta_cache.size());
    for (const auto& kv : app.lib_meta_cache) {
        if (!kv.second.file_name.empty()) {
            cached_files.insert(lib_stem_lower(kv.second.file_name));
        }
    }
    for (auto& s : app.fne_host.scanned_libraries_mut()) {
        if (s.loaded || s.is_com) continue;
        // 仅对缓存中存在同名记录的 .fne 按需计算只读 SHA-256（零二进制执行），防止篡改后命中过期缓存
        if (s.sha256.empty()) {
            const std::string stem = lib_stem_lower(s.file_name);
            if (cached_files.count(stem) == 0 || s.path_utf8.empty()) continue;
            s.sha256 = ec::platform::sha256_file_hex(s.path_utf8);
            if (s.sha256.empty()) continue;
        }
        const auto it = app.lib_meta_cache.find(s.sha256);
        if (it == app.lib_meta_cache.end()) continue;
        const auto& c = it->second;
        if (!c.name.empty()) s.name = c.name;
        if (!c.guid.empty()) s.guid = c.guid;
        if (!c.explain.empty()) s.explain = c.explain;
        s.major_ver = c.major_ver;
        s.minor_ver = c.minor_ver;
        s.os_mask = c.os_mask;
        s.ext_os_mask = c.ext_os_mask ? c.ext_os_mask : edk::platform::from_legacy_bits(c.os_mask);
        s.cmd_count = c.cmd_count;
        s.type_count = c.type_count;
        s.const_count = c.const_count;
        s.win_unit_count = c.win_unit_count;
        if (!c.categories.empty()) s.categories = c.categories;
        s.cached = true;
    }
}


edk::abi::OsFlag active_project_target_os(const IdeApp& app) noexcept {
    if (app.project_doc.loaded) {
        const auto arch = effective_build_arch(app);
        if (core::is_android_arch(arch)) return edk::abi::OsFlag::Android;
        if (arch == core::BuildArch::LinuxX64) return edk::abi::OsFlag::Linux;
        return core::project_target_os(app.project_doc.raw.systemInfo.target);
    }
    return edk::abi::OsFlag::Windows;
}


void refresh_all_code_editor_syntax_words(IdeApp& app) {
    const edk::abi::OsFlag target_os = active_project_target_os(app);
    for (const auto& d : app.doc_list) {
        if (d.kind == DocTabInfo::Kind::Code && d.editor) {
            populate_krnln_syntax_words(d.editor, &app.sdk_meta, target_os);
            alg_widget_invalidate(d.editor);
        }
    }
}


bool win32_design_inactive(const IdeApp& app) noexcept {
    return !app.empty_workspace && app.project_doc.loaded &&
           app.project_doc.raw.systemInfo.target != eobjparse::sections::CompileTarget::UniversalApp &&
           effective_build_arch(app) == core::BuildArch::LinuxX64;
}

static void sync_design_property_visibility(const IdeApp& app) {
    const bool visible = !win32_design_inactive(app);
    for (const auto w : {app.prop_target, app.prop_grid, app.prop_event})
        if (w) alg_widget_set_visible(w, visible);
}

void sync_target_designer_visibility(IdeApp& app) {
    if (app.empty_workspace || !app.project_doc.loaded) return;
    const bool hide = win32_design_inactive(app);
    if (hide && app.prop_grid) algui_prop_grid_commit_edit(app.prop_grid);
    sync_design_property_visibility(app);
    app.armed_tool_name.clear();
    app.armed_tool_data_type = 0u;
    // 只恢复切换目标时可见的设计页，用户自行关闭的页签保持关闭。
    if (app.doc_tabs && !using_universal(app)) {
        using Visibility = DocTabInfo::TargetVisibility;
        const int32_t selected = algui_tab_selected(app.doc_tabs);
        int32_t resume = -1;
        bool changed = false;
        const int32_t count = std::min<int32_t>(algui_tab_count(app.doc_tabs),
                                                static_cast<int32_t>(app.doc_list.size()));
        for (int32_t i = 0; i < count; ++i) {
            auto& tab = app.doc_list[static_cast<size_t>(i)];
            if (tab.kind != DocTabInfo::Kind::Form || tab.form_index < 0) continue;
            if (hide && !is_doc_tab_hidden(app, i)) {
                tab.target_visibility = i == selected ? Visibility::WasActive : Visibility::Hidden;
                set_doc_tab_hidden(app, i, true);
                changed = true;
            } else if (!hide && tab.target_visibility != Visibility::Normal) {
                if (tab.target_visibility == Visibility::WasActive) resume = i;
                tab.target_visibility = Visibility::Normal;
                set_doc_tab_hidden(app, i, false);
                changed = true;
            }
        }
        if (changed) {
            sync_docs_empty_view(app);
            if (count_visible_doc_tabs(app) > 0)
                select_doc_tab(app, resume >= 0 ? resume : algui_tab_selected(app.doc_tabs));
            else
                sync_context_for_active_tab(app, -1);
            if (hide) sync_native_form(app);
        }
    }
    populate_program_tree(app);
    refresh_locate_toolbar(app);
}

void on_project_target_changed(IdeApp& app, eobjparse::sections::CompileTarget prev_target) {
    app.intellisense.hide();
    app.sig_help.hide();
    app.hover_tip.hide();
    const auto cur_target = app.project_doc.raw.systemInfo.target;
    const auto prev_os = core::project_target_os(prev_target);
    const auto cur_os = core::project_target_os(cur_target);
    if (core::project_ui_kind(prev_target) == edk::runtime::UiKind::None &&
        core::project_ui_kind(cur_target) == edk::runtime::UiKind::Win32 &&
        active_build_arch(app) == core::BuildArch::LinuxX64) {
        app.general_settings.target_arch = core::build_arch_key(core::BuildArch::X64);
    }
    sync_condition_preview(app);
    sync_target_designer_visibility(app);
    rebuild_toolbox(app);
    populate_library_tree(app);
    refresh_all_code_editor_syntax_words(app);
    if (prev_os != cur_os) {
        const std::string msg =
            std::string("工程目标平台已切换为 ") + core::target_os_display_name(cur_os) +
            "（" + std::string(eobjparse::sections::CompileTargetName(cur_target)) +
            "），支持库、智能提示与代码检查已按目标平台刷新";
        log_out(app, ALG_CONSOLE_INFO, msg);
        sync_status_and_title(app, msg.c_str());
    } else {
        sync_status_and_title(app);
    }
}


bool probe_scanned_library_and_cache(IdeApp& app, size_t scanned_idx, std::string& out_error,
                                     bool persist_cache) {
    const auto& scanned = app.fne_host.scanned_libraries();
    if (scanned_idx >= scanned.size()) {
        out_error = "支持库索引越界";
        return false;
    }
    if (scanned[scanned_idx].is_com) {
        out_error = "COM 包装支持库仅列表登记，不执行原生 .fne 探测";
        return false;
    }
    if (app.safe_view_only && scanned[scanned_idx].from_project_dir) {
        out_error = "安全查看模式下禁止探测当前工程目录中的支持库文件";
        return false;
    }
    std::string sha = scanned[scanned_idx].sha256;
    if (sha.empty() && !scanned[scanned_idx].path_utf8.empty()) {
        sha = ec::platform::sha256_file_hex(scanned[scanned_idx].path_utf8);
    }
    if (sha.empty()) {
        out_error = "无法计算支持库文件 SHA-256 指纹";
        return false;
    }
    if (!app.fne_host.probe_authorized_library(scanned_idx, sha, out_error)) {
        return false;
    }
    const auto& updated = app.fne_host.scanned_libraries()[scanned_idx];
    if (!updated.sha256.empty()) {
        bool was_trusted = false;
        if (const auto cit = app.lib_meta_cache.find(updated.sha256); cit != app.lib_meta_cache.end()) {
            was_trusted = cit->second.trusted;
        }
        // 纯探测只缓存只读元数据，不静默赋予自动加载信任（需在支持库配置勾选并点击「确认」才授信）
        app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
        if (persist_cache) {
            (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
        }
    }
    populate_library_tree(app);
    return true;
}


namespace {

bool paths_same_lib(const std::string& a, const std::string& b) {
#ifdef _WIN32
    return _stricmp(a.c_str(), b.c_str()) == 0;
#else
    return a == b;
#endif
}

void sweep_retiring_probe_jobs(IdeApp& app) {
    for (auto it = app.fne_probe_retiring.begin(); it != app.fne_probe_retiring.end(); ) {
        auto& job = *it;
        if (!job) {
            it = app.fne_probe_retiring.erase(it);
            continue;
        }
        if (job->finished.load(std::memory_order_acquire)) {
            if (job->worker.joinable()) job->worker.join();
            it = app.fne_probe_retiring.erase(it);
        } else {
            ++it;
        }
    }
}

void apply_probe_outcome_to_scanned(IdeApp& app, const std::string& path_utf8,
                                    const FneProbeOutcome& outcome,
                                    bool& out_applied_ok) {
    out_applied_ok = false;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    size_t idx = scanned.size();
    for (size_t i = 0; i < scanned.size(); ++i) {
        if (paths_same_lib(scanned[i].path_utf8, path_utf8)) {
            idx = i;
            break;
        }
    }
    if (idx >= scanned.size()) return;
    auto& entry = scanned[idx];
    if (entry.is_com || entry.loaded_slot == 0u) return;

    if (outcome.ok) {
        const uint16_t keep_slot = entry.loaded_slot;
        const bool keep_auth = entry.binary_authorized || outcome.summary.binary_authorized;
        const bool keep_from_proj = entry.from_project_dir;
        entry = outcome.summary;
        entry.loaded_slot = keep_slot;
        entry.binary_authorized = keep_auth;
        entry.from_project_dir = keep_from_proj;
        entry.cached = false;
        entry.loaded = true;
        entry.error.clear();
        if (!entry.sha256.empty()) {
            bool was_trusted = false;
            if (const auto cit = app.lib_meta_cache.find(entry.sha256); cit != app.lib_meta_cache.end()) {
                was_trusted = cit->second.trusted;
            }
            app.lib_meta_cache[entry.sha256] = make_lib_cache_entry(entry, was_trusted);
        }
        out_applied_ok = true;
    } else if (!entry.loaded && !entry.cached) {
        entry.error = outcome.error;
    }
}

void ALG_CALL poll_async_fne_probe(alg_engine engine, alg_timer id, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app) {
        alg_timer_cancel(engine, id);
        return;
    }
    sweep_retiring_probe_jobs(*app);
    auto job = app->fne_probe_job;
    if (!job) {
        if (app->fne_probe_retiring.empty() && app->fne_probe_timer == id) {
            alg_timer_cancel(engine, id);
            app->fne_probe_timer = 0;
        }
        return;
    }

    const bool is_finished = job->finished.load(std::memory_order_acquire);
    std::vector<IdeApp::FneAsyncProbeItem> batch;
    {
        std::lock_guard<std::mutex> lock(job->mtx);
        batch.swap(job->pending);
    }

    bool ui_changed = false;
    if (job->generation == app->fne_probe_gen && !batch.empty()) {
        for (const auto& item : batch) {
            bool ok_item = false;
            apply_probe_outcome_to_scanned(*app, item.path_utf8, item.outcome, ok_item);
            if (ok_item) {
                ++app->fne_probe_ok;
                app->fne_probe_cache_dirty = true;
            } else {
                ++app->fne_probe_fail;
            }
            ui_changed = true;
        }
    }

    if (is_finished) {
        if (job->worker.joinable()) job->worker.join();
        const int32_t ok_cnt = app->fne_probe_ok;
        const int32_t fail_cnt = app->fne_probe_fail;
        const bool dirty = app->fne_probe_cache_dirty;
        app->fne_probe_job.reset();
        app->fne_probe_cache_dirty = false;
        if (dirty) {
            (void)core::save_ide_lib_meta_cache(app->lib_meta_cache);
        }
        ui_changed = true;
        if (ok_cnt > 0 || fail_cnt > 0) {
            std::string msg = "独立隔离沙盒已自动探测 " + std::to_string(ok_cnt) + " 个支持库名称并写入缓存";
            if (fail_cnt > 0) msg += "（" + std::to_string(fail_cnt) + " 个跳过/失败）";
            log_out(*app, fail_cnt > 0 && ok_cnt == 0 ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO, msg);
        }
        if (app->fne_probe_retiring.empty() && app->fne_probe_timer == id) {
            alg_timer_cancel(engine, id);
            app->fne_probe_timer = 0;
        }
    }

    if (ui_changed) {
        populate_library_tree(*app);
        if (app->lib_config_refresh_cb) app->lib_config_refresh_cb();
    }
}

} // namespace

bool start_async_probe_unprobed_libraries(IdeApp& app, bool include_failed) {
#ifndef _WIN32
    (void)app;
    (void)include_failed;
    return false;
#else
    if (!app.engine) return false;
    sweep_retiring_probe_jobs(app);

    if (app.fne_probe_job) {
        app.fne_probe_job->cancel.store(true, std::memory_order_release);
        app.fne_probe_retiring.push_back(std::move(app.fne_probe_job));
    }

    std::vector<FneProbeRequest> requests;
    const auto& scanned = app.fne_host.scanned_libraries();
    requests.reserve(scanned.size());
    for (const auto& s : scanned) {
        if (s.is_com || s.loaded_slot == 0u || s.loaded || (s.cached && (s.os_mask || s.ext_os_mask))) continue;
        // 安全策略：禁止对打开工程目录内自带的 .fne 进行后台自动探测（避免未授权执行 DLL）
        if (s.from_project_dir) continue;
        if (!include_failed && !s.error.empty()) continue;
        if (s.path_utf8.empty()) continue;
        FneProbeRequest req;
        req.file_name = s.file_name;
        req.path_utf8 = s.path_utf8;
        requests.push_back(std::move(req));
    }

    if (requests.empty()) {
        if (app.lib_config_refresh_cb) app.lib_config_refresh_cb();
        return false;
    }

    const uint64_t gen = ++app.fne_probe_gen;
    app.fne_probe_ok = 0;
    app.fne_probe_fail = 0;
    app.fne_probe_cache_dirty = false;

    auto job = std::make_shared<IdeApp::FneAsyncProbeJob>();
    job->generation = gen;
    job->total.store(static_cast<int32_t>(requests.size()), std::memory_order_release);
    app.fne_probe_job = job;

    job->worker = std::thread([job, requests = std::move(requests)]() mutable {
        EdkFneHost::probe_files_isolated(
            requests,
            [&](size_t k, FneProbeOutcome&& outcome) {
                if (k >= requests.size()) return;
                {
                    std::lock_guard<std::mutex> lock(job->mtx);
                    job->pending.push_back(IdeApp::FneAsyncProbeItem{
                        requests[k].path_utf8, requests[k].file_name, std::move(outcome)});
                }
                job->done.fetch_add(1, std::memory_order_release);
            },
            &job->cancel,
            5000u);
        job->finished.store(true, std::memory_order_release);
    });

    if (!app.fne_probe_timer) {
        app.fne_probe_timer = alg_timer_start(app.engine, 60, 60, poll_async_fne_probe, &app);
    }
    if (app.lib_config_refresh_cb) app.lib_config_refresh_cb();
    return true;
#endif
}

void stop_async_probe_libraries(IdeApp& app) {
    ++app.fne_probe_gen;
    if (app.fne_probe_timer && app.engine) {
        alg_timer_cancel(app.engine, app.fne_probe_timer);
        app.fne_probe_timer = 0;
    }
    if (app.fne_probe_job) {
        app.fne_probe_job->cancel.store(true, std::memory_order_release);
        if (app.fne_probe_job->worker.joinable()) app.fne_probe_job->worker.join();
        app.fne_probe_job.reset();
    }
    for (auto& old : app.fne_probe_retiring) {
        if (!old) continue;
        old->cancel.store(true, std::memory_order_release);
        if (old->worker.joinable()) old->worker.join();
    }
    app.fne_probe_retiring.clear();
    if (app.fne_probe_cache_dirty) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
        app.fne_probe_cache_dirty = false;
    }
}

bool is_async_probe_running(const IdeApp& app, int32_t* out_done, int32_t* out_total) noexcept {
    if (!app.fne_probe_job) {
        if (out_done) *out_done = 0;
        if (out_total) *out_total = 0;
        return false;
    }
    if (out_done) *out_done = app.fne_probe_job->done.load(std::memory_order_acquire);
    if (out_total) *out_total = app.fne_probe_job->total.load(std::memory_order_acquire);
    return !app.fne_probe_job->finished.load(std::memory_order_acquire);
}


void refresh_offline_meta_catalog(IdeApp& app) {
    app.meta_catalog.clear();
    const std::string& lib_dir = app.fne_host.lib_dir_utf8();
    if (!lib_dir.empty()) {
        (void)app.meta_catalog.scan_directory(core::utf8_to_fs_path(lib_dir), /*recursive=*/true);
    }
    const std::string& proj_dir = app.fne_host.project_lib_dir_utf8();
    if (!proj_dir.empty() && !core::are_same_directory_path(lib_dir, proj_dir)) {
        // Project-local `libs/`, `lib/`, or root `*.meta.json` (skip recursive scan of huge project subtrees)
        const auto pdir = core::utf8_to_fs_path(proj_dir);
        (void)app.meta_catalog.scan_directory(pdir, /*recursive=*/false);
        std::error_code ec;
        const auto plibs = pdir / "libs";
        if (std::filesystem::is_directory(plibs, ec) && !ec) {
            (void)app.meta_catalog.scan_directory(plibs, /*recursive=*/true);
        }
        ec.clear();
        const auto plib = pdir / "lib";
        if (std::filesystem::is_directory(plib, ec) && !ec) {
            (void)app.meta_catalog.scan_directory(plib, /*recursive=*/true);
        }
    }
    rebuild_insert_menu(app);
}


void rescan_support_library_directory(IdeApp& app, const std::string& dir_utf8) {
    if (dir_utf8.empty()) return;
    stop_async_probe_libraries(app);
    const auto before = app.fne_host.active_libraries();
    app.fne_host.scan_library_directory(dir_utf8);
    enrich_scanned_from_cache(app);
    refresh_offline_meta_catalog(app);
    const auto after = app.fne_host.active_libraries();
    if (before.size() != after.size()) {
        // Stale from_project_dir slots were unloaded (shadowed by lib/ or removed from project_dir).
        if (app.project_doc.loaded && !app.safe_view_only && app.fne_host.core_loaded()) {
            load_trusted_project_libraries(app, /*trusted=*/true, nullptr);
        } else {
            app.sdk_meta.clear_extra_libraries();
            if (app.fne_host.core_loaded()) {
                (void)app.fne_host.populate_sdk_metadata(
                    app.sdk_meta,
                    app.project_doc.loaded ? app.project_doc.raw.Charset() : eobjparse::text::Charset::Gbk);
            }
            rebuild_toolbox(app);
            refresh_all_code_editor_syntax_words(app);
        }
    }
}


bool change_support_lib_directory(IdeApp& app, const std::string& new_dir_utf8,
                                  std::string& out_msg) {
    if (app.debug_readonly) return false;
    std::error_code ec;
    const auto p = core::utf8_to_fs_path(new_dir_utf8);
    if (!new_dir_utf8.empty() && (!std::filesystem::is_directory(p, ec) || ec)) {
        out_msg = "元数据目录不存在或不可访问：" + new_dir_utf8;
        return false;
    }
    auto settings = app.support_lib_settings;
    settings.lib_dir = new_dir_utf8;
    if (!core::save_ide_support_lib_settings(settings, &out_msg)) return false;
    app.support_lib_settings = std::move(settings);
    app.fne_host.set_preferred_lib_dir(new_dir_utf8);
    if (new_dir_utf8.empty()) {
        out_msg = "已恢复自动查找元数据目录，重新打开 IDE 后生效。";
        return true;
    }
    rescan_support_library_directory(app, new_dir_utf8);
    populate_library_tree(app);
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
    out_msg = "已切换支持库目录至: " + new_dir_utf8 + "（扫描到 " +
              std::to_string(app.fne_host.scanned_libraries().size()) + " 个支持库）";
    log_out(app, ALG_CONSOLE_INFO, out_msg);
    return true;
}


bool sync_project_library_directory(IdeApp& app, const std::string& project_path_utf8, bool force_rescan) {
    std::string proj_dir;
    if (!project_path_utf8.empty()) {
        const auto p = core::utf8_to_fs_path(project_path_utf8);
        if (p.has_parent_path()) {
            proj_dir = core::fs_path_to_utf8(p.parent_path());
        } else {
            std::error_code ec;
            const auto abs = std::filesystem::absolute(p, ec);
            if (!ec && abs.has_parent_path()) {
                proj_dir = core::fs_path_to_utf8(abs.parent_path());
            }
        }
    }
    const bool dir_changed = !core::are_same_directory_path(app.fne_host.project_lib_dir_utf8(), proj_dir);
    if (!dir_changed && !force_rescan) return false;
    stop_async_probe_libraries(app);
    app.fne_host.set_project_library_directory(proj_dir);
    enrich_scanned_from_cache(app);
    refresh_offline_meta_catalog(app);
    return dir_changed;
}


// Load a single provider without reapplying the user's library configuration.
// Project slots are part of the saved bytecode and must never be renumbered.
bool ensure_project_ui_provider(IdeApp& app, std::string_view provider, std::string& error) {
    error.clear();
    if (provider.empty()) return true;
    const auto fail = [&](std::string why) {
        error = std::move(why);
        return false;
    };
    if (app.safe_view_only) {
        return fail("安全查看模式下禁止自动加载界面支持库或修改工程依赖，请先信任工程。");
    }
    if (provider != "algui" && provider != "win32") return fail("未知的界面库。");
    auto& doc = app.project_doc;
    auto& libs = doc.raw.program.libraries;
    auto& host = app.fne_host;
    using edk::runtime::CoreKind;
    const auto runtime = edk::runtime::from_guid(host.core().guid);
    if (app.debug_readonly || !doc.loaded || !doc.raw.hasProgram || !host.core_loaded() || libs.empty() ||
        runtime != CoreKind::Ert || edk::runtime::from_guid(libs[0].guid) != runtime)
        return fail("无法为当前工程绑定界面库，请检查核心运行时。");
    const std::string stem(provider);
    const auto guid = provider == "algui" ? edk::abi::kAlGuiLibraryGuid : edk::abi::kWin32LibraryGuid;
    size_t target = libs.size();
    for (size_t i = 1; i < libs.size(); ++i) {
        const bool matches = edk::runtime::same_id(libs[i].guid, guid);
        if (!matches && lib_stem_lower(libs[i].file) != provider) continue;
        if (!matches || target != libs.size()) return fail("工程界面库标识不匹配或重复：" + stem);
        target = i;
    }
    if (target >= 0xfffeu) return fail("工程支持库数量超出上限。");
    const auto slot = static_cast<uint16_t>(target);
    const auto* active = app.sdk_meta.find_library_info(slot);
    if (active && !edk::runtime::same_id(active->guid, guid))
        return fail("工程界面库槽位已被占用：" + stem);
    if (active && target < libs.size()) return true;

    if (!active) {
        const auto index = host.find_scanned_index(stem, guid);
        if (index == std::string::npos) return fail("当前工程需要 " + stem + ".fne，请检查支持库目录。");
        const auto& entry = host.scanned_libraries()[index];
        if (entry.from_project_dir) {
            return fail("安全策略：禁止自动加载当前工程目录中的界面支持库：" + stem);
        }
        if (entry.loaded_slot != 0xffffu && entry.loaded_slot != slot)
            return fail("当前界面库已在其他槽位加载：" + stem);
        auto hash = entry.sha256;
        if (hash.empty() && !entry.path_utf8.empty()) hash = ec::platform::sha256_file_hex(entry.path_utf8);
        if (!host.load_authorized_library_slot(index, slot, hash, error)) return false;
        if (!edk::runtime::same_id(host.scanned_libraries()[index].guid, guid) ||
            !host.populate_library_metadata(slot, app.sdk_meta, doc.raw.Charset()) ||
            !(active = app.sdk_meta.find_library_info(slot))) {
            host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
            return fail("界面库标识不匹配或元数据不可用：" + stem);
        }
    }
    if (target == libs.size()) {
        auto& dep = libs.emplace_back();
        dep.file = stem;
        dep.guid = active->guid;
        dep.name = active->name;
        dep.major = active->major_ver;
        dep.minor = active->minor_ver;
        core::sync_library_requirements(doc.raw);
        doc.dirty = true;
    }
    return true;
}

bool apply_support_library_selection(IdeApp& app, const std::vector<std::string>& selected_stems,
                                     bool persist_settings, bool sync_project,
                                     std::string* out_summary, bool persist_cache,
                                     bool allow_project_dir) {
    if (app.debug_readonly) return false;
    auto reject = [&](const std::string& message) {
        if (out_summary) *out_summary = message;
        return false;
    };
    if (!app.fne_host.core_loaded()) return reject("请先加载工程所需的核心运行时。");
    const std::string active_core = app.fne_host.core_stem();
    const auto required = app.project_doc.loaded
        ? core::required_ui_provider(app.project_doc.raw) : std::string_view{};
    std::set<std::string> want_set;
    std::vector<std::string> ordered_stems;
    want_set.insert(active_core);
    ordered_stems.push_back(active_core);
    // A dormant Win32 form retains its provider even on a host that cannot load it.
    const bool dormant_form = required == "win32" && active_project_target_os(app) != edk::abi::OsFlag::Windows;
    if (dormant_form) {
        for (const auto& lib : app.project_doc.raw.program.libraries)
            if (edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid))
                want_set.insert(lib_stem_lower(lib.file));
    }
    if (!required.empty() && !dormant_form) {
        std::string error;
        if (!ensure_project_ui_provider(app, required, error)) return reject(error);
        want_set.emplace(required);
        ordered_stems.emplace_back(required);
    }
    for (const auto& raw : selected_stems) {
        const std::string stem = lib_stem_lower(raw);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        if (want_set.insert(stem).second) {
            ordered_stems.push_back(stem);
        }
    }

    const eobjparse::text::Charset proj_cs =
        app.project_doc.loaded ? app.project_doc.raw.Charset() : eobjparse::text::Charset::Gbk;

    // Preserve all retained slots, including the mandatory window provider.
    std::unordered_map<std::string, uint16_t> kept_slot_by_stem;
    std::set<uint16_t> used_slots;
    used_slots.insert(0u);
    for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
        if (slot == 0u) continue;
        const std::string stem = lib_stem_lower(summary.file_name);
        bool shadowed_or_moved = false;
        if (want_set.count(stem) > 0) {
            const size_t sidx = app.fne_host.find_scanned_index(stem);
            if (sidx != static_cast<size_t>(-1)) {
                const auto& sc = app.fne_host.scanned_libraries()[sidx];
                if (summary.from_project_dir && !sc.from_project_dir) {
                    shadowed_or_moved = true;
                } else if (!sc.path_utf8.empty() && !summary.path_utf8.empty() &&
                           !core::are_same_fs_path(sc.path_utf8, summary.path_utf8)) {
                    shadowed_or_moved = true;
                }
            }
        }
        if (want_set.count(stem) == 0 || shadowed_or_moved) {
            app.fne_host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
        } else {
            kept_slot_by_stem[stem] = slot;
            used_slots.insert(slot);
        }
    }

    // 已有工程时复用 libraries[] 既有槽位，不重排索引
    std::unordered_map<std::string, uint16_t> proj_slot_by_stem;
    if (app.project_doc.loaded) {
        auto& libs = app.project_doc.raw.program.libraries;
        for (size_t i = 1; i < libs.size(); ++i) {
            const std::string stem = lib_stem_lower(libs[i].file);
            if (!stem.empty()) {
                proj_slot_by_stem[stem] = static_cast<uint16_t>(i);
                used_slots.insert(static_cast<uint16_t>(i));
            }
        }
    }

    auto alloc_next_slot = [&]() -> uint16_t {
        if (app.project_doc.loaded && sync_project) {
            const uint16_t next_idx = static_cast<uint16_t>(
                std::max<size_t>(1u, app.project_doc.raw.program.libraries.size()));
            uint16_t s = next_idx;
            while (used_slots.count(s) > 0 && s < 0xFFFEu) ++s;
            used_slots.insert(s);
            return s;
        }
        uint16_t s = 1u;
        while (used_slots.count(s) > 0 && s < 0xFFFEu) ++s;
        used_slots.insert(s);
        return s;
    };

    int loaded_ok = app.fne_host.core_loaded() ? 1 : 0;
    int load_fail = 0;
    bool cache_dirty = false;
    std::string loaded_names = active_core;
    std::string first_error;

    for (const auto& stem : ordered_stems) {
        if (core::is_core_lib_stem(stem)) continue;
        if (kept_slot_by_stem.count(stem) > 0) {
            ++loaded_ok;
            loaded_names += ", " + stem;
            continue;
        }
        const size_t sidx = app.fne_host.find_scanned_index(stem);
        if (sidx == static_cast<size_t>(-1)) {
            ++load_fail;
            if (first_error.empty()) first_error = "未找到支持库文件: " + stem;
            continue;
        }
        const auto& scanned_entry = app.fne_host.scanned_libraries()[sidx];
        if (scanned_entry.from_project_dir && (app.safe_view_only || !allow_project_dir)) {
            ++load_fail;
            const std::string err = app.safe_view_only
                ? "安全查看模式下禁止载入当前工程目录中的支持库"
                : "安全策略：禁止自动载入工程目录内自带支持库，请安装到支持库目录后在支持库配置中启用";
            if (first_error.empty()) first_error = stem + ": " + err;
            log_out(app, ALG_CONSOLE_WARN, "载入第三方支持库失败 [" + stem + "]: " + err);
            continue;
        }
        std::string sha = scanned_entry.sha256;
        if (sha.empty() && !scanned_entry.path_utf8.empty()) {
            sha = ec::platform::sha256_file_hex(scanned_entry.path_utf8);
        }
        uint16_t slot = 0;
        const auto pit = proj_slot_by_stem.find(stem);
        if (pit != proj_slot_by_stem.end()) {
            slot = pit->second;
        } else {
            slot = alloc_next_slot();
        }
        std::string err;
        if (app.fne_host.load_authorized_library_slot(sidx, slot, sha, err)) {
            const auto& updated = app.fne_host.scanned_libraries()[sidx];
            if (!app.fne_host.populate_library_metadata(slot, app.sdk_meta, proj_cs)) {
                app.fne_host.unload_library_slot(slot);
                app.sdk_meta.remove_library_metadata(slot);
                err = "支持库元数据不可用：" + stem;
                ++load_fail;
                if (first_error.empty()) first_error = err;
                continue;
            }
            if (!updated.sha256.empty()) {
                app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, /*trusted=*/true);
                cache_dirty = true;
            }
            if (sync_project && app.project_doc.loaded) {
                auto& libs = app.project_doc.raw.program.libraries;
                if (libs.empty()) {
                    eobjparse::sections::LibraryDescriptor l0;
                    l0.file = active_core;
                    l0.guid = app.fne_host.core().guid;
                    l0.name = app.fne_host.core().name.empty() ? "系统核心支持库" : app.fne_host.core().name;
                    l0.major = app.fne_host.core().major_ver;
                    l0.minor = app.fne_host.core().minor_ver > 0 ? app.fne_host.core().minor_ver : 9;
                    libs.push_back(std::move(l0));
                }
                if (libs.size() <= slot) libs.resize(static_cast<size_t>(slot) + 1u);
                auto& dst = libs[slot];
                dst.file = stem;
                dst.guid = updated.guid;
                dst.name = updated.name.empty() ? stem : updated.name;
                dst.major = updated.major_ver;
                dst.minor = updated.minor_ver;
                app.project_doc.dirty = true;
            }
            ++loaded_ok;
            loaded_names += ", " + stem;
        } else {
            ++load_fail;
            if (first_error.empty()) first_error = stem + ": " + err;
            log_out(app, ALG_CONSOLE_WARN, "载入第三方支持库失败 [" + stem + "]: " + err);
        }
    }

    // 同步工程时仅裁剪尾部已取消勾选的槽位，不移动中间索引
    if (sync_project && app.project_doc.loaded) {
        auto& libs = app.project_doc.raw.program.libraries;
        while (libs.size() > 1) {
            const std::string back_stem = lib_stem_lower(libs.back().file);
            if (want_set.count(back_stem) > 0) break;
            libs.pop_back();
            app.project_doc.dirty = true;
        }
        auto& prog = app.project_doc.raw.program;
        if (prog.libraryRequirements.size() != prog.libraries.size() ||
            prog.libMinCmdCountsRaw.size() != prog.libraries.size() * 4u) {
            prog.libraryRequirements.resize(prog.libraries.size());
            const auto blobs = eobjparse::sections::EncodeLibraryRequirements(prog.libraryRequirements);
            prog.libMinCmdCountsRaw   = blobs.commandCounts;
            prog.libMinTypeCountsRaw  = blobs.typeCounts;
            prog.libMinConstCountsRaw = blobs.constantCounts;
            prog.libraryRequirementsValid = true;
        }
    }

    if (cache_dirty && persist_cache) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    if (persist_settings) {
        std::vector<std::string> global_defaults;
        global_defaults.reserve(ordered_stems.size());
        for (const auto& st_name : ordered_stems) {
            // A project's mandatory window provider or project-directory fallback library is not a global default.
            if (!required.empty() && st_name == required) continue;
            const size_t sidx = app.fne_host.find_scanned_index(st_name);
            if (sidx != static_cast<size_t>(-1) &&
                app.fne_host.scanned_libraries()[sidx].from_project_dir) {
                continue;
            }
            global_defaults.push_back(st_name);
        }
        app.support_lib_settings.default_enabled = std::move(global_defaults);
        (void)core::save_ide_support_lib_settings(app.support_lib_settings);
    }

    populate_library_tree(app);
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
    if (!app.fne_host.live_units().empty()) {
        if (app.selected_live_unit >= app.fne_host.live_units().size()) {
            app.selected_live_unit = 0;
        }
        refresh_prop_target_combo(app, app.selected_live_unit);
        refresh_designer_frame(app);
    }
    sync_status_and_title(app);

    if (out_summary) {
        std::string s = "支持库配置已应用：当前实载 " + std::to_string(loaded_ok) + " 个 (" + loaded_names + ")";
        if (load_fail > 0) {
            s += "，失败 " + std::to_string(load_fail) + " 个";
            if (!first_error.empty()) s += " (" + first_error + ")";
        }
        *out_summary = std::move(s);
    }
    return load_fail == 0;
}


void load_project_libraries_for_raw(IdeApp& app, const eobjparse::Project& raw, bool trusted,
                                    std::vector<MissingLibIssue>* out_missing) {
    if (out_missing) out_missing->clear();
    sync_design_property_visibility(app);
    app.sdk_meta.set_ui_kind(win32_design_inactive(app) ? edk::runtime::UiKind::None
        : core::project_ui_kind(raw.systemInfo.target));
    app.fne_host.unload_all_extra_libraries();
    app.sdk_meta.clear_extra_libraries();
    if (!trusted || !app.fne_host.core_loaded()) {
        rebuild_toolbox(app);
        refresh_all_code_editor_syntax_words(app);
        rebuild_insert_menu(app);
        return;
    }
    const auto& libs = raw.program.libraries;
    const auto proj_cs = raw.Charset();
    bool cache_dirty = false;
    int loaded_extra = 0;
    for (size_t slot = 1; slot < libs.size(); ++slot) {
        const auto& lib = libs[slot];
        const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
        if (sidx == static_cast<size_t>(-1)) {
            // 离线 lib.meta.json 回退：无需本地 .fne 二进制即可注入跨平台支持库元数据（零 DLL 执行）
            const easy_libmeta::LibraryMeta* offline_meta = nullptr;
            if (!lib.guid.empty()) {
                offline_meta = app.meta_catalog.find_by_guid(lib.guid, lib.file);
            }
            if (!offline_meta && !lib.file.empty()) {
                offline_meta = app.meta_catalog.find_by_stem(lib.file);
            }
            if (offline_meta) {
                core::inject_library_meta_into_sdk(
                    app.sdk_meta, static_cast<uint16_t>(slot), *offline_meta, proj_cs, "x64");
                log_out(app, ALG_CONSOLE_INFO,
                        "已离线加载支持库元数据 (lib.meta.json) [槽" + std::to_string(slot) + "]: " +
                            (offline_meta->name.empty() ? offline_meta->file_stem : offline_meta->name));
                continue;
            }
            const std::string fname = lib.file.empty()
                ? std::string{}
                : (lib.file.find('.') != std::string::npos ? lib.file : (lib.file + ".fne"));
            log_out(app, ALG_CONSOLE_ERROR,
                    "工程引用支持库未在本地 lib/ 或工程目录中找到 [槽" + std::to_string(slot) + "]: " +
                        (lib.name.empty() ? fname : (lib.name + " (" + fname + ")")));
            if (out_missing) {
                out_missing->push_back(MissingLibIssue{
                    slot, lib.name, fname, lib.guid, lib.major, lib.minor,
                    "本地 lib/ 或工程目录中未找到该支持库文件"});
            }
            continue;
        }
        const auto& sc = app.fne_host.scanned_libraries()[sidx];
        if (sc.from_project_dir) {
            // 安全策略：不再弹信任框，但不自动执行工程目录里附带的 DLL。
            log_out(app, ALG_CONSOLE_WARN,
                    "安全策略：未自动加载工程目录内自带支持库 [槽" + std::to_string(slot) + "]: " +
                        sc.file_name + " (" + sc.path_utf8 + ")，请安装到支持库目录后在支持库配置中启用");
            if (out_missing) {
                out_missing->push_back(MissingLibIssue{
                    slot, lib.name.empty() ? sc.name : lib.name, sc.file_name,
                    lib.guid.empty() ? sc.guid : lib.guid, lib.major, lib.minor,
                    "工程目录内自带支持库未自动加载（安全策略）"});
            }
            continue;
        }
        std::string sha = sc.sha256;
        if (sha.empty() && !sc.path_utf8.empty()) sha = ec::platform::sha256_file_hex(sc.path_utf8);
        std::string err;
        if (app.fne_host.load_authorized_library_slot(sidx, static_cast<uint16_t>(slot), sha, err)) {
            (void)app.fne_host.populate_library_metadata(static_cast<uint16_t>(slot), app.sdk_meta, proj_cs);
            const auto& updated = app.fne_host.scanned_libraries()[sidx];
            if (updated.from_project_dir) {
                log_out(app, ALG_CONSOLE_INFO,
                        "已从工程目录回退载入支持库 [槽" + std::to_string(slot) + "]: " +
                            updated.file_name + " (" + updated.path_utf8 + ")");
            }
            if (!updated.sha256.empty()) {
                app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, /*trusted=*/true);
                cache_dirty = true;
            }
            ++loaded_extra;
        } else {
            log_out(app, ALG_CONSOLE_ERROR,
                    "工程引用支持库载入失败 [" + sc.file_name + "]: " + err);
            if (out_missing) {
                out_missing->push_back(MissingLibIssue{
                    slot, lib.name.empty() ? sc.name : lib.name, sc.file_name,
                    lib.guid.empty() ? sc.guid : lib.guid, lib.major, lib.minor,
                    err.empty() ? std::string("支持库动态载入失败") : err});
            }
        }
    }
    if (cache_dirty) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    if (loaded_extra > 0) {
        const uint8_t bits = app.fne_host.bridge_bitness();
        log_out(app, ALG_CONSOLE_INFO,
                "已在 " + (bits ? (std::to_string(bits) + " 位") : std::string("独立")) +
                    "沙盒按工程槽位自动载入 " + std::to_string(loaded_extra) + " 个已信任扩展支持库");
    }
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
}


void load_trusted_project_libraries(IdeApp& app, bool trusted,
                                    std::vector<MissingLibIssue>* out_missing) {
    load_project_libraries_for_raw(app, app.project_doc.raw, trusted && app.project_doc.loaded, out_missing);
}


void load_startup_trusted_default_libraries(IdeApp& app) {
    if (!app.fne_host.core_loaded() || app.support_lib_settings.default_enabled.size() <= 1) return;
    std::vector<std::string> trusted_stems;
    trusted_stems.push_back(app.fne_host.core_stem());
    for (const auto& raw : app.support_lib_settings.default_enabled) {
        const std::string stem = lib_stem_lower(raw);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(stem);
        if (sidx == static_cast<size_t>(-1)) continue;
        auto& sc = app.fne_host.scanned_libraries_mut()[sidx];
        if (sc.is_com || sc.from_project_dir) continue;
        if (sc.sha256.empty() && !sc.path_utf8.empty()) {
            sc.sha256 = ec::platform::sha256_file_hex(sc.path_utf8);
        }
        if (sc.sha256.empty()) continue;
        const auto cit = app.lib_meta_cache.find(sc.sha256);
        if (cit != app.lib_meta_cache.end() && cit->second.trusted) {
            trusted_stems.push_back(stem);
        }
    }
    if (trusted_stems.size() > 1) {
        std::string summary;
        (void)apply_support_library_selection(
            app, trusted_stems, /*persist_settings=*/false, /*sync_project=*/false, &summary, /*persist_cache=*/false);
        if (!summary.empty()) {
            log_out(app, ALG_CONSOLE_INFO, "已恢复上次启用的已信任支持库 — " + summary);
        }
    }
}

} // namespace easycore_ide
