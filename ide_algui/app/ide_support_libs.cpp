#include "ide_app.hpp"
#include "ide_core/ide_lib_discovery.hpp"
#include "ide_core/ide_window_types.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <set>
#include <unordered_set>

namespace easycore_ide {

std::string lib_stem_lower(std::string_view file_or_stem) {
    return core::normalize_core_aware_lib_stem(file_or_stem);
}


static bool is_mobile_virtual_lib_stem(std::string_view file_or_stem) {
    while (!file_or_stem.empty() && static_cast<unsigned char>(file_or_stem.front()) <= 0x20u) {
        file_or_stem.remove_prefix(1);
    }
    while (!file_or_stem.empty() && static_cast<unsigned char>(file_or_stem.back()) <= 0x20u) {
        file_or_stem.remove_suffix(1);
    }
    if (const size_t slash = file_or_stem.find_last_of("/\\"); slash != std::string_view::npos) {
        file_or_stem.remove_prefix(slash + 1);
    }
    std::string stem = lib_stem_lower(file_or_stem);
    if (const size_t dot = stem.find('.'); dot != std::string::npos) {
        stem.resize(dot);
    }
    return stem == "mobile_core" || stem == "mobile_ui" ||
           stem == "mobile_stdlib" || stem == "miniert";
}


void refresh_official_lib_manifest(IdeApp& app) {
    app.official_lib_manifest = core::load_official_lib_manifest(
        ec::platform::executable_dir(), app.fne_host.lib_dir_utf8());
}


core::LibTrustStatus library_trust_status(const IdeApp& app, const FneLibrarySummary& entry,
                                          std::string* out_sha256) {
    if (entry.is_com || entry.loaded_slot == 0u || core::is_core_lib_stem(entry.file_name)) {
        if (out_sha256) *out_sha256 = core::normalize_sha256_lower(entry.sha256);
        return core::LibTrustStatus::OfficialManifest;
    }
    std::string sha = core::normalize_sha256_lower(entry.sha256);
    if (sha.empty() && !entry.path_utf8.empty()) {
        sha = core::normalize_sha256_lower(ec::platform::sha256_file_hex(entry.path_utf8));
    }
    if (out_sha256) *out_sha256 = sha;
    return core::evaluate_library_trust(entry.file_name, sha, app.official_lib_manifest, app.lib_meta_cache);
}


std::vector<core::UntrustedLibCandidate> collect_untrusted_project_libraries(
    IdeApp& app, const eobjparse::Project& raw, const std::string& project_path_utf8) {
    std::vector<core::UntrustedLibCandidate> out;
    if (raw.program.libraries.size() <= 1u) return out;
    if (app.official_lib_manifest.empty()) refresh_official_lib_manifest(app);
    (void)sync_project_library_directory(app, project_path_utf8, /*force_rescan=*/false);
    std::unordered_set<std::string> seen_sha;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    for (size_t slot = 1u; slot < raw.program.libraries.size(); ++slot) {
        const auto& lib = raw.program.libraries[slot];
        if (lib.file.empty() || core::is_core_lib_stem(lib.file)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
        if (sidx == static_cast<size_t>(-1) || sidx >= scanned.size()) continue;
        auto& sc = scanned[sidx];
        if (sc.is_com || sc.path_utf8.empty()) continue;
        std::string sha;
        const auto status = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(status) || sha.empty()) continue;
        if (!seen_sha.insert(sha).second) continue;
        core::UntrustedLibCandidate cand;
        cand.stem = lib_stem_lower(sc.file_name);
        cand.file_name = sc.file_name;
        cand.display_name = !lib.name.empty() ? lib.name : sc.name;
        cand.path_utf8 = sc.path_utf8;
        cand.sha256 = sha;
        cand.guid = !lib.guid.empty() ? lib.guid : sc.guid;
        cand.from_project_dir = sc.from_project_dir;
        cand.status = status;
        out.push_back(std::move(cand));
    }
    return out;
}


std::vector<core::UntrustedLibCandidate> collect_untrusted_selected_libraries(
    IdeApp& app, const std::vector<std::string>& selected_stems) {
    std::vector<core::UntrustedLibCandidate> out;
    if (app.official_lib_manifest.empty()) refresh_official_lib_manifest(app);
    std::unordered_set<std::string> seen_sha;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    for (const auto& raw_stem : selected_stems) {
        const std::string stem = lib_stem_lower(raw_stem);
        if (stem.empty() || core::is_core_lib_stem(stem)) continue;
        const size_t sidx = app.fne_host.find_scanned_index(stem);
        if (sidx == static_cast<size_t>(-1) || sidx >= scanned.size()) continue;
        auto& sc = scanned[sidx];
        if (sc.is_com || sc.path_utf8.empty()) continue;
        std::string sha;
        const auto status = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(status) || sha.empty()) continue;
        if (!seen_sha.insert(sha).second) continue;
        core::UntrustedLibCandidate cand;
        cand.stem = stem;
        cand.file_name = sc.file_name;
        cand.display_name = sc.name;
        cand.path_utf8 = sc.path_utf8;
        cand.sha256 = sha;
        cand.guid = sc.guid;
        cand.from_project_dir = sc.from_project_dir;
        cand.status = status;
        out.push_back(std::move(cand));
    }
    return out;
}


void grant_libraries_trust(IdeApp& app, const std::vector<core::UntrustedLibCandidate>& items, bool persist) {
    bool changed = false;
    for (const auto& it : items) {
        if (core::grant_library_sha256_trust(
                app.lib_meta_cache, it.sha256, it.file_name, it.display_name, it.guid)) {
            changed = true;
        }
    }
    if (changed && persist && !app.suppress_mru_persist) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
}


void trust_installed_package_libraries(IdeApp& app, std::string_view pkg_name) {
    namespace fs = std::filesystem;
    const std::string stem = lib_stem_lower(pkg_name);
    if (stem.empty()) return;
    bool changed = false;
    auto trust_file = [&](const fs::path& p) {
        std::error_code ec;
        if (!fs::is_regular_file(p, ec) || ec) return;
        const std::string fname = core::fs_path_to_utf8(p.filename());
        std::string low = fname;
        for (char& ch : low) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (!low.ends_with(".fne") && !low.ends_with(".fnl") && !low.ends_with(".fnr")) return;
        const std::string path_u8 = core::fs_path_to_utf8(p);
        const std::string sha = ec::platform::sha256_file_hex(path_u8);
        if (core::grant_library_sha256_trust(app.lib_meta_cache, sha, fname)) {
            changed = true;
        }
    };
    const std::string lib_dir = app.fne_host.lib_dir_utf8();
    if (!lib_dir.empty()) {
        std::error_code ec;
        const fs::path root = core::utf8_to_fs_path(lib_dir);
        for (const auto& entry : fs::directory_iterator(root, ec)) {
            if (ec) break;
            if (!entry.is_directory(ec) || ec) { ec.clear(); continue; }
            if (lib_stem_lower(core::fs_path_to_utf8(entry.path().filename())) != stem) continue;
            const fs::path native_dir = entry.path() / "native";
            if (!fs::is_directory(native_dir, ec) || ec) { ec.clear(); continue; }
            for (const auto& sub : fs::recursive_directory_iterator(native_dir, ec)) {
                if (ec) break;
                trust_file(sub.path());
            }
        }
    }
    if (const size_t sidx = app.fne_host.find_scanned_index(stem);
        sidx != static_cast<size_t>(-1) && sidx < app.fne_host.scanned_libraries().size()) {
        const auto& sc = app.fne_host.scanned_libraries()[sidx];
        if (!sc.from_project_dir && !sc.path_utf8.empty()) {
            trust_file(core::utf8_to_fs_path(sc.path_utf8));
        }
    }
    if (changed && !app.suppress_mru_persist) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
}


void ensure_libraries_trusted(IdeApp& app, const std::string& context_title,
                              std::vector<core::UntrustedLibCandidate> untrusted,
                              bool allow_safe_view,
                              std::function<void(int)> on_decision,
                              alg_window owner_win) {
    if (untrusted.empty()) {
        if (on_decision) on_decision(2);
        return;
    }
    if (!app.engine || (!owner_win && !app.window) || app.suppress_mru_persist) {
        if (on_decision) on_decision(allow_safe_view ? 1 : 0);
        return;
    }
    const alg_window owner = owner_win ? owner_win : app.window;
    // 注意：切勿在同一次函数调用实参列表里同时传 untrusted 和 [items = std::move(untrusted)]，
    // MSVC 按从右到左求值实参会导致弹窗收到被掏空的空列表（显示“检测到 0 个”）。
    auto items_for_cb = untrusted;
    open_lib_trust_confirm_dialog(
        app.engine, owner, context_title, untrusted, allow_safe_view,
        [&app, items = std::move(items_for_cb), cb = std::move(on_decision)](int decision) mutable {
            if (decision == 2) {
                grant_libraries_trust(app, items, /*persist=*/true);
                log_out(app, ALG_CONSOLE_INFO,
                        "已将 " + std::to_string(items.size()) + " 个支持库的 SHA-256 写入本地信任清单");
            }
            if (cb) cb(decision);
        },
        /*show=*/true);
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
    std::string sha;
    const auto trust = library_trust_status(app, scanned[scanned_idx], &sha);
    if (sha.empty()) {
        out_error = "无法计算支持库文件 SHA-256 指纹";
        return false;
    }
    if (!core::is_lib_trust_allowed(trust)) {
        out_error = (trust == core::LibTrustStatus::UntrustedModified)
            ? "安全策略：该支持库哈希与官方发行清单不一致，请先确认信任后再探测"
            : "安全策略：未信任的支持库，请先确认信任后再探测";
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
        if (is_finished) populate_library_tree(*app);
        if (app->lib_config_refresh_cb) app->lib_config_refresh_cb();
    }
}

void cancel_async_probe_nonblocking(IdeApp& app) {
    ++app.fne_probe_gen;
    if (app.fne_probe_job) {
        app.fne_probe_job->cancel.store(true, std::memory_order_release);
        app.fne_probe_retiring.push_back(std::move(app.fne_probe_job));
    }
    sweep_retiring_probe_jobs(app);
    if (app.fne_probe_retiring.empty()) {
        if (app.fne_probe_timer && app.engine) {
            alg_timer_cancel(app.engine, app.fne_probe_timer);
            app.fne_probe_timer = 0;
        }
    } else if (app.engine && !app.fne_probe_timer) {
        app.fne_probe_timer = alg_timer_start(app.engine, 60, 60, poll_async_fne_probe, &app);
    }
    if (app.fne_probe_cache_dirty) {
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
        app.fne_probe_cache_dirty = false;
    }
}

struct MetaCatalogScanCache {
    const IdeApp* app_ptr = nullptr;
    std::string   lib_dir;
    std::string   proj_dir;
    bool          had_proj_meta = false;
};
MetaCatalogScanCache g_meta_catalog_cache;
std::unordered_map<const IdeApp*, std::unordered_map<uint16_t, eobjparse::text::Charset>> g_slot_meta_charset;

bool project_dir_has_local_meta(const std::string& proj_dir) {
    if (proj_dir.empty()) return false;
    std::error_code ec;
    const auto pdir = core::utf8_to_fs_path(proj_dir);
    if (!std::filesystem::is_directory(pdir, ec) || ec) return false;
    if (std::filesystem::is_directory(pdir / "libs", ec) && !ec) return true;
    ec.clear();
    if (std::filesystem::is_directory(pdir / "lib", ec) && !ec) return true;
    ec.clear();
    for (const auto& entry : std::filesystem::directory_iterator(pdir, ec)) {
        if (ec) break;
        if (!entry.is_regular_file(ec) || ec) { ec.clear(); continue; }
        std::string name = core::fs_path_to_utf8(entry.path().filename());
        for (char& ch : name) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        if (name.ends_with(".meta.json")) return true;
    }
    return false;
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
    auto& scanned = app.fne_host.scanned_libraries_mut();
    requests.reserve(scanned.size());
    for (auto& s : scanned) {
        if (s.is_com || s.loaded_slot == 0u || s.loaded || (s.cached && (s.os_mask || s.ext_os_mask))) continue;
        if (!include_failed && !s.error.empty()) continue;
        if (s.path_utf8.empty()) continue;
        // 安全策略：仅对已命中官方清单或本地信任清单的 SHA-256 执行后台沙盒探测，绝不静默执行未知 DLL
        std::string sha;
        const auto trust = library_trust_status(app, s, &sha);
        if (!sha.empty() && s.sha256.empty()) s.sha256 = sha;
        if (!core::is_lib_trust_allowed(trust)) continue;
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
    bool had_proj_meta = false;
    if (!proj_dir.empty() && !core::are_same_directory_path(lib_dir, proj_dir)) {
        // Project-local `libs/`, `lib/`, or root `*.meta.json` (skip recursive scan of huge project subtrees)
        had_proj_meta = project_dir_has_local_meta(proj_dir);
        if (had_proj_meta) {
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
    }
    g_meta_catalog_cache = MetaCatalogScanCache{&app, lib_dir, proj_dir, had_proj_meta};
    rebuild_insert_menu(app);
    rebuild_tools_menu(app);
}


void rescan_support_library_directory(IdeApp& app, const std::string& dir_utf8) {
    if (dir_utf8.empty()) return;
    cancel_async_probe_nonblocking(app);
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
    refresh_official_lib_manifest(app);
    populate_library_tree(app);
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
    rebuild_tools_menu(app);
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
    cancel_async_probe_nonblocking(app);
    app.fne_host.set_project_library_directory(proj_dir);
    enrich_scanned_from_cache(app);
    const std::string& lib_dir = app.fne_host.lib_dir_utf8();
    const bool new_has_proj_meta =
        !proj_dir.empty() && !core::are_same_directory_path(lib_dir, proj_dir) &&
        project_dir_has_local_meta(proj_dir);
    const bool catalog_still_valid =
        !app.meta_catalog.empty() &&
        g_meta_catalog_cache.app_ptr == &app &&
        core::are_same_directory_path(g_meta_catalog_cache.lib_dir, lib_dir) &&
        !g_meta_catalog_cache.had_proj_meta &&
        !new_has_proj_meta;
    if (catalog_still_valid) {
        g_meta_catalog_cache.proj_dir = proj_dir;
    } else {
        refresh_offline_meta_catalog(app);
    }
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
        std::string hash;
        const auto trust = library_trust_status(app, entry, &hash);
        if (!core::is_lib_trust_allowed(trust)) {
            return fail(trust == core::LibTrustStatus::UntrustedModified
                ? ("安全策略：界面支持库哈希与官方清单不一致，拒绝自动载入：" + stem)
                : ("安全策略：未信任的界面支持库，请先确认信任后再载入：" + stem));
        }
        if (entry.loaded_slot != 0xffffu && entry.loaded_slot != slot)
            return fail("当前界面库已在其他槽位加载：" + stem);
        if (!host.load_authorized_library_slot(index, slot, hash, error)) return false;
        if (!edk::runtime::same_id(host.scanned_libraries()[index].guid, guid) ||
            !host.populate_library_metadata(slot, app.sdk_meta, doc.raw.Charset()) ||
            !(active = app.sdk_meta.find_library_info(slot))) {
            host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
            g_slot_meta_charset[&app].erase(slot);
            return fail("界面库标识不匹配或元数据不可用：" + stem);
        }
        g_slot_meta_charset[&app][slot] = doc.raw.Charset();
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
                                     std::string* out_summary, bool persist_cache) {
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
    bool any_lib_changed = false;
    const size_t active_before_ui_provider = app.fne_host.active_libraries().size();
    if (!required.empty() && !dormant_form) {
        std::string error;
        if (!ensure_project_ui_provider(app, required, error)) return reject(error);
        if (app.fne_host.active_libraries().size() != active_before_ui_provider) {
            any_lib_changed = true;
        }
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

    int loaded_ok = app.fne_host.core_loaded() ? 1 : 0;
    int load_fail = 0;
    bool cache_dirty = false;
    std::string loaded_names = active_core;
    std::string first_error;

    {
        auto sdk_batch = app.sdk_meta.scoped_batch();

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
                g_slot_meta_charset[&app].erase(slot);
                any_lib_changed = true;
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
            std::string sha;
            const auto trust = library_trust_status(app, scanned_entry, &sha);
            if (!core::is_lib_trust_allowed(trust)) {
                ++load_fail;
                const std::string err = (trust == core::LibTrustStatus::UntrustedModified)
                    ? "安全策略：该支持库哈希与官方发行清单不一致，请先确认信任后再载入"
                    : "安全策略：未信任的支持库，请先确认信任后再载入";
                if (first_error.empty()) first_error = stem + ": " + err;
                log_out(app, ALG_CONSOLE_WARN, "载入第三方支持库被拦截 [" + stem + "]: " + err);
                continue;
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
                    g_slot_meta_charset[&app].erase(slot);
                    err = "支持库元数据不可用：" + stem;
                    ++load_fail;
                    if (first_error.empty()) first_error = err;
                    continue;
                }
                g_slot_meta_charset[&app][slot] = proj_cs;
                any_lib_changed = true;
                if (!updated.sha256.empty()) {
                    const auto cit = app.lib_meta_cache.find(updated.sha256);
                    const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
                    app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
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

    if (any_lib_changed || persist_settings || sync_project || app.lib_model.nodes.empty()) {
        populate_library_tree(app);
        rebuild_toolbox(app);
        refresh_all_code_editor_syntax_words(app);
        rebuild_insert_menu(app);
        rebuild_tools_menu(app);
        if (!app.fne_host.live_units().empty()) {
            if (app.selected_live_unit >= app.fne_host.live_units().size()) {
                app.selected_live_unit = 0;
            }
            refresh_prop_target_combo(app, app.selected_live_unit);
            refresh_designer_frame(app);
        }
        sync_status_and_title(app);
    }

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
    const auto want_ui = win32_design_inactive(app)
        ? edk::runtime::UiKind::None
        : core::project_ui_kind(raw.systemInfo.target);
    if (!trusted || !app.fne_host.core_loaded()) {
        {
            auto sdk_batch = app.sdk_meta.scoped_batch();
            app.sdk_meta.set_ui_kind(want_ui);
            app.fne_host.unload_all_extra_libraries();
            app.sdk_meta.clear_extra_libraries();
            g_slot_meta_charset[&app].clear();
        }
        rebuild_toolbox(app);
        refresh_all_code_editor_syntax_words(app);
        rebuild_insert_menu(app);
        rebuild_tools_menu(app);
        return;
    }

    const auto& libs = raw.program.libraries;
    const auto proj_cs = raw.Charset();
    bool cache_dirty = false;
    int loaded_extra = 0;

    {
        auto sdk_batch = app.sdk_meta.scoped_batch();
        app.sdk_meta.set_ui_kind(want_ui);

        // 保留已实载且槽位与文件路径完全匹配且仍可信的支持库，避免每次打开工程把 win32/iext 等全卸载重做 IPC
        const auto prev_active = app.fne_host.active_libraries();
        std::unordered_set<uint16_t> keep_slots;
        for (size_t slot = 1; slot < libs.size(); ++slot) {
            const auto& lib = libs[slot];
            const size_t sidx = app.fne_host.find_scanned_index(lib.file, lib.guid);
            if (sidx == static_cast<size_t>(-1)) continue;
            const auto& sc = app.fne_host.scanned_libraries()[sidx];
            if (!sc.loaded || sc.loaded_slot != static_cast<uint16_t>(slot)) continue;
            if (!core::is_lib_trust_allowed(library_trust_status(app, sc))) continue;
            const auto ait = std::find_if(
                prev_active.begin(), prev_active.end(),
                [want_slot = static_cast<uint16_t>(slot)](const auto& p) { return p.first == want_slot; });
            if (ait != prev_active.end() &&
                paths_same_lib(ait->second.path_utf8, sc.path_utf8)) {
                keep_slots.insert(static_cast<uint16_t>(slot));
            }
        }
        for (const auto& [slot, summary] : prev_active) {
            if (slot == 0u || keep_slots.count(slot) > 0u) continue;
            app.fne_host.unload_library_slot(slot);
            app.sdk_meta.remove_library_metadata(slot);
            g_slot_meta_charset[&app].erase(slot);
        }
        std::vector<uint16_t> stale_meta_slots;
        for (const auto& [slot, info] : app.sdk_meta.library_infos()) {
            if (slot >= 1u && keep_slots.count(slot) == 0u) {
                stale_meta_slots.push_back(slot);
            }
        }
        for (uint16_t slot : stale_meta_slots) {
            app.sdk_meta.remove_library_metadata(slot);
            g_slot_meta_charset[&app].erase(slot);
        }

        auto& cs_map = g_slot_meta_charset[&app];
        for (size_t slot = 1; slot < libs.size(); ++slot) {
            const uint16_t slot16 = static_cast<uint16_t>(slot);
            if (keep_slots.count(slot16) > 0u) {
                const auto cs_it = cs_map.find(slot16);
                const bool meta_fresh = app.sdk_meta.has_live_lib_info(slot16) &&
                                        cs_it != cs_map.end() && cs_it->second == proj_cs;
                if (!meta_fresh) {
                    (void)app.fne_host.populate_library_metadata(slot16, app.sdk_meta, proj_cs);
                    cs_map[slot16] = proj_cs;
                }
                ++loaded_extra;
                continue;
            }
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
                        app.sdk_meta, slot16, *offline_meta, proj_cs, "x64");
                    log_out(app, ALG_CONSOLE_INFO,
                            "已离线加载支持库元数据 (lib.meta.json) [槽" + std::to_string(slot) + "]: " +
                                (offline_meta->name.empty() ? offline_meta->file_stem : offline_meta->name));
                    continue;
                }
                if (eobjparse::sections::IsMobileNativeTarget(raw.systemInfo.target) &&
                    (is_mobile_virtual_lib_stem(lib.file) || is_mobile_virtual_lib_stem(lib.name))) {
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
            std::string sha;
            const auto trust = library_trust_status(app, sc, &sha);
            if (!core::is_lib_trust_allowed(trust)) {
                // 未信任的原生支持库（工程目录携带或哈希与官方清单不符）：优先尝试离线只读 lib.meta.json（零 DLL 执行）
                const easy_libmeta::LibraryMeta* offline_meta = nullptr;
                if (!lib.guid.empty()) offline_meta = app.meta_catalog.find_by_guid(lib.guid, lib.file);
                if (!offline_meta && !lib.file.empty()) offline_meta = app.meta_catalog.find_by_stem(lib.file);
                if (offline_meta) {
                    core::inject_library_meta_into_sdk(app.sdk_meta, slot16, *offline_meta, proj_cs, "x64");
                    log_out(app, ALG_CONSOLE_WARN,
                            "安全策略：未加载未信任支持库 [" + sc.file_name + "]，已改用离线元数据 (lib.meta.json)");
                    continue;
                }
                const char* why = (trust == core::LibTrustStatus::UntrustedModified)
                    ? "支持库哈希与官方发行清单不一致，尚未确认信任"
                    : "未信任的第三方支持库，尚未确认信任";
                log_out(app, ALG_CONSOLE_WARN,
                        "安全策略：未自动加载支持库 [槽" + std::to_string(slot) + "]: " +
                            sc.file_name + " (" + sc.path_utf8 + ") — " + why);
                if (out_missing) {
                    out_missing->push_back(MissingLibIssue{
                        slot, lib.name.empty() ? sc.name : lib.name, sc.file_name,
                        lib.guid.empty() ? sc.guid : lib.guid, lib.major, lib.minor, why});
                }
                continue;
            }
            std::string err;
            if (app.fne_host.load_authorized_library_slot(sidx, slot16, sha, err)) {
                (void)app.fne_host.populate_library_metadata(slot16, app.sdk_meta, proj_cs);
                cs_map[slot16] = proj_cs;
                const auto& updated = app.fne_host.scanned_libraries()[sidx];
                if (updated.from_project_dir) {
                    log_out(app, ALG_CONSOLE_INFO,
                            "已按已信任 SHA-256 从工程目录载入支持库 [槽" + std::to_string(slot) + "]: " +
                                updated.file_name + " (" + updated.path_utf8 + ")");
                }
                if (!updated.sha256.empty()) {
                    const auto cit = app.lib_meta_cache.find(updated.sha256);
                    const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
                    app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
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
    rebuild_tools_menu(app);
}


void load_trusted_project_libraries(IdeApp& app, bool trusted,
                                    std::vector<MissingLibIssue>* out_missing) {
    load_project_libraries_for_raw(app, app.project_doc.raw, trusted && app.project_doc.loaded, out_missing);
}


void load_startup_trusted_default_libraries(IdeApp& app) {
    if (app.has_loaded_project) return;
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
        std::string sha;
        const auto trust = library_trust_status(app, sc, &sha);
        if (!sha.empty() && sc.sha256.empty()) sc.sha256 = sha;
        if (core::is_lib_trust_allowed(trust)) {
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

std::string format_install_fs_error_utf8(const std::error_code& ec) {
    if (!ec) return {};
#ifdef _WIN32
    auto wide_to_utf8 = [](const wchar_t* w, int len) -> std::string {
        if (!w || len <= 0) return {};
        const int need = ::WideCharToMultiByte(CP_UTF8, 0, w, len, nullptr, 0, nullptr, nullptr);
        if (need <= 0) return {};
        std::string out(static_cast<size_t>(need), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, w, len, out.data(), need, nullptr, nullptr);
        return out;
    };
    if (ec.category() == std::system_category()) {
        const DWORD code = static_cast<DWORD>(ec.value());
        wchar_t wbuf[512]{};
        DWORD n = ::FormatMessageW(
            FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
            nullptr, code, 0, wbuf, static_cast<DWORD>(sizeof(wbuf) / sizeof(wbuf[0])), nullptr);
        while (n > 0 && (wbuf[n - 1] == L'\r' || wbuf[n - 1] == L'\n' ||
                         wbuf[n - 1] == L' ' || wbuf[n - 1] == L'\t')) {
            --n;
        }
        std::string msg = wide_to_utf8(wbuf, static_cast<int>(n));
        if (msg.empty()) msg = "系统文件操作失败";
        msg += " (错误码 " + std::to_string(static_cast<unsigned long>(code)) + ")";
        if (code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION ||
            code == ERROR_USER_MAPPED_FILE || code == ERROR_ACCESS_DENIED) {
            msg += "（目标文件可能正被其他进程占用或为只读属性）";
        }
        return msg;
    }
    const std::string raw = ec.message();
    if (raw.empty()) return "未知错误 (" + std::to_string(ec.value()) + ")";
    if (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(),
                              static_cast<int>(raw.size()), nullptr, 0) > 0) {
        return raw;
    }
    const int wneed = ::MultiByteToWideChar(CP_ACP, 0, raw.data(),
                                            static_cast<int>(raw.size()), nullptr, 0);
    if (wneed > 0) {
        std::wstring ws(static_cast<size_t>(wneed), L'\0');
        ::MultiByteToWideChar(CP_ACP, 0, raw.data(), static_cast<int>(raw.size()), ws.data(), wneed);
        std::string utf8 = wide_to_utf8(ws.data(), wneed);
        if (!utf8.empty()) return utf8;
    }
    return "文件操作错误 (" + std::to_string(ec.value()) + ")";
#else
    const std::string raw = ec.message();
    return raw.empty() ? ("文件操作错误 (" + std::to_string(ec.value()) + ")") : raw;
#endif
}

void clear_file_readonly_if_needed(const std::filesystem::path& path) {
#ifdef _WIN32
    const std::wstring wpath = path.wstring();
    if (wpath.empty()) return;
    const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY) != 0) {
        ::SetFileAttributesW(wpath.c_str(), attrs & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    }
#else
    std::error_code ec;
    const auto st = std::filesystem::status(path, ec);
    if (!ec && std::filesystem::is_regular_file(st)) {
        std::filesystem::permissions(
            path, std::filesystem::perms::owner_write,
            std::filesystem::perm_options::add, ec);
    }
#endif
}

std::filesystem::path resolve_install_lib_target_path(
    const std::filesystem::path& lib_dir,
    const std::filesystem::path& src_p,
    std::string_view ext_lower,
    bool& out_is_package_layout) {
    out_is_package_layout = false;
    const bool is_native = (ext_lower == ".fne" || ext_lower == ".fnl" || ext_lower == ".fnr");
    if (is_native && edk::pkg::is_package_libs_root(lib_dir)) {
        const std::string fname_utf8 = core::fs_path_to_utf8(src_p.filename());
        const std::string stem = edk::pkg::strip_lib_extension(fname_utf8);
        if (!stem.empty() && stem != "." && stem != "..") {
            std::filesystem::path pkg_dir = edk::pkg::find_package_dir(lib_dir, stem);
            if (pkg_dir.empty()) {
                pkg_dir = lib_dir / core::utf8_to_fs_path(stem);
            }
#ifdef _WIN32
            constexpr std::string_view kArchSubdir = "win32";
#else
            constexpr std::string_view kArchSubdir = "linux-x64-glibc";
#endif
            out_is_package_layout = true;
            return pkg_dir / edk::pkg::utf8_to_path(edk::pkg::kNativeDirName) /
                   edk::pkg::utf8_to_path(kArchSubdir) / src_p.filename();
        }
    }
    return lib_dir / src_p.filename();
}

std::filesystem::path find_stale_flat_lib_file(
    const std::filesystem::path& lib_dir,
    std::string_view file_name_utf8) {
    return edk::pkg::find_file_in_dir_ci(lib_dir, file_name_utf8);
}

bool prepare_library_for_install_overwrite(
    IdeApp& app,
    const std::string& target_path_utf8,
    std::string_view file_or_stem,
    bool wait_for_probes,
    uint16_t& out_unloaded_slot,
    std::string& out_error) {
    out_unloaded_slot = 0xFFFFu;
    out_error.clear();
    cancel_async_probe_nonblocking(app);
    if (wait_for_probes && (app.fne_probe_job || !app.fne_probe_retiring.empty())) {
        stop_async_probe_libraries(app);
    }
    const std::string target_stem = file_or_stem.empty() ? std::string{} : lib_stem_lower(file_or_stem);
    std::vector<uint16_t> slots_to_unload;
    for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
        const bool same_path = !target_path_utf8.empty() && !summary.path_utf8.empty() &&
                               core::are_same_fs_path(summary.path_utf8, target_path_utf8);
        const bool same_stem = !target_stem.empty() && !summary.file_name.empty() &&
                               lib_stem_lower(summary.file_name) == target_stem;
        if (!same_path && !same_stem) continue;
        if (slot == 0u) {
            out_error = "核心支持库正在运行中，无法在运行期间直接覆盖，请关闭 IDE 后手动替换。";
            return false;
        }
        slots_to_unload.push_back(slot);
    }
    for (uint16_t slot : slots_to_unload) {
        app.fne_host.unload_library_slot(slot);
        app.sdk_meta.remove_library_metadata(slot);
        g_slot_meta_charset[&app].erase(slot);
        if (out_unloaded_slot == 0xFFFFu) out_unloaded_slot = slot;
    }
    return true;
}

bool reload_library_slot_after_install(
    IdeApp& app,
    std::string_view file_or_stem,
    uint16_t slot,
    std::string& out_error) {
    out_error.clear();
    if (slot == 0u || slot == 0xFFFFu) return true;
    const size_t sidx = app.fne_host.find_scanned_index(file_or_stem);
    if (sidx == static_cast<size_t>(-1)) {
        out_error = "刷新支持库目录后未找到待热重载的支持库";
        return false;
    }
    const auto& sc = app.fne_host.scanned_libraries()[sidx];
    std::string sha;
    const auto trust = library_trust_status(app, sc, &sha);
    if (!core::is_lib_trust_allowed(trust)) {
        out_error = "支持库尚未授信，无法热重载";
        return false;
    }
    if (!app.fne_host.load_authorized_library_slot(sidx, slot, sha, out_error)) {
        return false;
    }
    const eobjparse::text::Charset proj_cs =
        app.project_doc.loaded ? app.project_doc.raw.Charset() : eobjparse::text::Charset::Gbk;
    if (!app.fne_host.populate_library_metadata(slot, app.sdk_meta, proj_cs)) {
        app.fne_host.unload_library_slot(slot);
        app.sdk_meta.remove_library_metadata(slot);
        g_slot_meta_charset[&app].erase(slot);
        out_error = "支持库元数据导出失败";
        return false;
    }
    g_slot_meta_charset[&app][slot] = proj_cs;
    const auto& updated = app.fne_host.scanned_libraries()[sidx];
    if (!updated.sha256.empty()) {
        const auto cit = app.lib_meta_cache.find(updated.sha256);
        const bool was_trusted = (cit != app.lib_meta_cache.end() && cit->second.trusted);
        app.lib_meta_cache[updated.sha256] = make_lib_cache_entry(updated, was_trusted);
        (void)core::save_ide_lib_meta_cache(app.lib_meta_cache);
    }
    rebuild_toolbox(app);
    refresh_all_code_editor_syntax_words(app);
    rebuild_insert_menu(app);
    rebuild_tools_menu(app);
    if (!app.fne_host.live_units().empty()) {
        if (app.selected_live_unit >= app.fne_host.live_units().size()) {
            app.selected_live_unit = 0;
        }
        refresh_prop_target_combo(app, app.selected_live_unit);
        refresh_designer_frame(app);
    }
    return true;
}

} // namespace easycore_ide
