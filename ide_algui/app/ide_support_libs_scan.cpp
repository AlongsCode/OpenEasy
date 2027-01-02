#include "ide_support_libs_internal.hpp"

#include "ide_core/ide_lib_discovery.hpp"

#include <edk/lib_package.hpp>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <filesystem>
#include <vector>

namespace easycore_ide {

namespace {

namespace fs = std::filesystem;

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
        if (support_libs_detail::paths_same_lib(scanned[i].path_utf8, path_utf8)) {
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
        const uint8_t keep_bits = outcome.summary.bitness ? outcome.summary.bitness : entry.bitness;
        const bool from_offline_meta = !outcome.summary.loaded && outcome.summary.cached;
        entry = outcome.summary;
        entry.loaded_slot = keep_slot;
        entry.binary_authorized = keep_auth;
        entry.from_project_dir = keep_from_proj;
        entry.bitness = keep_bits;
        entry.cached = from_offline_meta;
        entry.loaded = !from_offline_meta;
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
            refresh_offline_meta_catalog(*app);
        }
        ui_changed = true;
        if (ok_cnt > 0 || fail_cnt > 0) {
            std::string msg = "已完成 " + std::to_string(ok_cnt) + " 个支持库的离线元数据缓存与隔离探测";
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

} // namespace

namespace support_libs_detail {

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

} // namespace support_libs_detail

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

    // 优先通过 .meta-cache.json 校验既有 lib.meta.json，或调用独立 sdkprobe.exe --emit-pkg --use-cache 提取，
    // 避免重复探测与进程内加载；若离线路径不可用则回退到隔离沙盒探针。
    bool resolved_offline = false;
    {
        auto& entry = app.fne_host.scanned_libraries_mut()[scanned_idx];
        const auto layout = support_libs_detail::resolve_library_meta_layout(
            entry.path_utf8, entry.file_name, entry.bitness);
        const fs::path sdkprobe = support_libs_detail::find_sdkprobe_executable(app.fne_host.lib_dir_utf8());
        easy_libmeta::LibraryMeta offline_meta{};
        std::string computed_sha;
        bool from_cache = false;
        std::string offline_err;
        if (support_libs_detail::sync_library_meta_via_cache_or_sdkprobe(
                layout, entry.path_utf8, entry.guid, sdkprobe,
                /*allow_sdkprobe=*/true, /*force_extract=*/false,
                offline_meta, computed_sha, from_cache, offline_err)) {
            const std::string final_sha = !computed_sha.empty() ? computed_sha : sha;
            support_libs_detail::apply_library_meta_to_summary(offline_meta, final_sha, entry);
            (void)app.meta_catalog.add_library(offline_meta);
            resolved_offline = true;
        }
    }

    if (!resolved_offline) {
        if (!app.fne_host.probe_authorized_library(scanned_idx, sha, out_error)) {
            return false;
        }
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

    struct AsyncProbeTask {
        FneProbeRequest req;
        std::string     known_guid;
        uint8_t         bitness = 0u;
    };

    std::vector<AsyncProbeTask> tasks;
    auto& scanned = app.fne_host.scanned_libraries_mut();
    tasks.reserve(scanned.size());
    for (auto& s : scanned) {
        if (s.is_com || s.loaded_slot == 0u || s.loaded || (s.cached && (s.os_mask || s.ext_os_mask))) continue;
        if (!include_failed && !s.error.empty()) continue;
        if (s.path_utf8.empty()) continue;
        // 安全策略：仅对已命中官方清单或本地信任清单的 SHA-256 执行后台探测，绝不静默执行未知 DLL
        std::string sha;
        const auto trust = library_trust_status(app, s, &sha);
        if (!sha.empty() && s.sha256.empty()) s.sha256 = sha;
        if (!core::is_lib_trust_allowed(trust)) continue;
        AsyncProbeTask task;
        task.req.file_name = s.file_name;
        task.req.path_utf8 = s.path_utf8;
        task.req.expected_sha256 = sha;
        task.known_guid = s.guid;
        task.bitness = s.bitness;
        tasks.push_back(std::move(task));
    }

    if (tasks.empty()) {
        if (app.lib_config_refresh_cb) app.lib_config_refresh_cb();
        return false;
    }

    const fs::path sdkprobe_exe = support_libs_detail::find_sdkprobe_executable(app.fne_host.lib_dir_utf8());
    const uint64_t gen = ++app.fne_probe_gen;
    app.fne_probe_ok = 0;
    app.fne_probe_fail = 0;
    app.fne_probe_cache_dirty = false;

    auto job = std::make_shared<IdeApp::FneAsyncProbeJob>();
    job->generation = gen;
    job->total.store(static_cast<int32_t>(tasks.size()), std::memory_order_release);
    app.fne_probe_job = job;

    job->worker = std::thread([job, tasks = std::move(tasks), sdkprobe_exe]() mutable {
        std::vector<FneProbeRequest> fallback_requests;
        fallback_requests.reserve(tasks.size());

        for (const auto& task : tasks) {
            if (job->cancel.load(std::memory_order_acquire)) break;
            const auto layout = support_libs_detail::resolve_library_meta_layout(
                task.req.path_utf8, task.req.file_name, task.bitness);
            easy_libmeta::LibraryMeta meta{};
            std::string computed_sha;
            bool from_cache = false;
            std::string err;
            if (support_libs_detail::sync_library_meta_via_cache_or_sdkprobe(
                    layout, task.req.path_utf8, task.known_guid, sdkprobe_exe,
                    /*allow_sdkprobe=*/true, /*force_extract=*/false,
                    meta, computed_sha, from_cache, err, &job->cancel)) {
                FneProbeOutcome outcome{};
                outcome.ok = true;
                outcome.summary.file_name = task.req.file_name;
                outcome.summary.path_utf8 = task.req.path_utf8;
                outcome.summary.bitness = task.bitness;
                const std::string final_sha = !computed_sha.empty() ? computed_sha : task.req.expected_sha256;
                support_libs_detail::apply_library_meta_to_summary(meta, final_sha, outcome.summary);
                {
                    std::lock_guard<std::mutex> lock(job->mtx);
                    job->pending.push_back(IdeApp::FneAsyncProbeItem{
                        task.req.path_utf8, task.req.file_name, std::move(outcome)});
                }
                job->done.fetch_add(1, std::memory_order_release);
            } else {
                fallback_requests.push_back(task.req);
            }
        }

        if (!fallback_requests.empty() && !job->cancel.load(std::memory_order_acquire)) {
            EdkFneHost::probe_files_isolated(
                fallback_requests,
                [&](size_t k, FneProbeOutcome&& outcome) {
                    if (k >= fallback_requests.size()) return;
                    {
                        std::lock_guard<std::mutex> lock(job->mtx);
                        job->pending.push_back(IdeApp::FneAsyncProbeItem{
                            fallback_requests[k].path_utf8, fallback_requests[k].file_name, std::move(outcome)});
                    }
                    job->done.fetch_add(1, std::memory_order_release);
                },
                &job->cancel,
                5000u);
        }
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

void rescan_support_library_directory(IdeApp& app, const std::string& dir_utf8) {
    if (dir_utf8.empty()) return;
    support_libs_detail::cancel_async_probe_nonblocking(app);
    const auto before = app.fne_host.active_libraries();
    app.fne_host.scan_library_directory(dir_utf8);
    enrich_scanned_from_cache(app);
    refresh_offline_meta_catalog(app);
    (void)support_libs_detail::enrich_scanned_from_verified_meta_cache(app);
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
    if (is_debug_readonly(app)) return false;
    std::error_code ec;
    const auto p = core::utf8_to_fs_path(new_dir_utf8);
    if (!new_dir_utf8.empty() && (!fs::is_directory(p, ec) || ec)) {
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
            const auto abs = fs::absolute(p, ec);
            if (!ec && abs.has_parent_path()) {
                proj_dir = core::fs_path_to_utf8(abs.parent_path());
            }
        }
    }
    const bool dir_changed = !core::are_same_directory_path(app.fne_host.project_lib_dir_utf8(), proj_dir);
    if (!dir_changed && !force_rescan) return false;
    support_libs_detail::cancel_async_probe_nonblocking(app);
    app.fne_host.set_project_library_directory(proj_dir);
    enrich_scanned_from_cache(app);
    support_libs_detail::refresh_offline_meta_catalog_if_needed(app, proj_dir);
    (void)support_libs_detail::enrich_scanned_from_verified_meta_cache(app);
    return dir_changed;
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

void clear_file_readonly_if_needed(const fs::path& path) {
#ifdef _WIN32
    const std::wstring wpath = path.wstring();
    if (wpath.empty()) return;
    const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY) != 0) {
        ::SetFileAttributesW(wpath.c_str(), attrs & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
    }
#else
    std::error_code ec;
    const auto st = fs::status(path, ec);
    if (!ec && fs::is_regular_file(st)) {
        fs::permissions(path, fs::perms::owner_write, fs::perm_options::add, ec);
    }
#endif
}

fs::path resolve_install_lib_target_path(const fs::path& lib_dir,
                                         const fs::path& src_p,
                                         std::string_view ext_lower,
                                         bool& out_is_package_layout) {
    out_is_package_layout = false;
    const bool is_native = (ext_lower == ".fne" || ext_lower == ".fnl" || ext_lower == ".fnr");
    if (is_native && edk::pkg::is_package_libs_root(lib_dir)) {
        const std::string fname_utf8 = core::fs_path_to_utf8(src_p.filename());
        const std::string stem = edk::pkg::strip_lib_extension(fname_utf8);
        if (!stem.empty() && stem != "." && stem != "..") {
            fs::path pkg_dir = edk::pkg::find_package_dir(lib_dir, stem);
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

fs::path find_stale_flat_lib_file(const fs::path& lib_dir, std::string_view file_name_utf8) {
    return edk::pkg::find_file_in_dir_ci(lib_dir, file_name_utf8);
}

bool prepare_library_for_install_overwrite(IdeApp& app,
                                           const std::string& target_path_utf8,
                                           std::string_view file_or_stem,
                                           bool wait_for_probes,
                                           uint16_t& out_unloaded_slot,
                                           std::string& out_error) {
    out_unloaded_slot = 0xFFFFu;
    out_error.clear();
    support_libs_detail::cancel_async_probe_nonblocking(app);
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
    auto& cs_map = support_libs_detail::slot_meta_charset_map(app);
    for (uint16_t slot : slots_to_unload) {
        app.fne_host.unload_library_slot(slot);
        app.sdk_meta.remove_library_metadata(slot);
        cs_map.erase(slot);
        if (out_unloaded_slot == 0xFFFFu) out_unloaded_slot = slot;
    }
    return true;
}

bool reload_library_slot_after_install(IdeApp& app,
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
    auto& cs_map = support_libs_detail::slot_meta_charset_map(app);
    const eobjparse::text::Charset proj_cs =
        app.project_doc.loaded ? app.project_doc.raw.Charset() : eobjparse::text::Charset::Gbk;
    if (!app.fne_host.populate_library_metadata(slot, app.sdk_meta, proj_cs)) {
        app.fne_host.unload_library_slot(slot);
        app.sdk_meta.remove_library_metadata(slot);
        cs_map.erase(slot);
        out_error = "支持库元数据导出失败";
        return false;
    }
    cs_map[slot] = proj_cs;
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
