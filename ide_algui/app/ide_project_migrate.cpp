#include "ide_project_io_internal.hpp"
#include "ide_core/ide_module_catalog.hpp"
#include <edk/lib_package.hpp>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace easycore_ide {

namespace project_io_detail {

void reveal_output_pane(IdeApp& app) {
    if (app.dock && app.slot_output) {
        algui::DockPane(app.dock).set_pane_visible(app.slot_output, true).select(app.slot_output);
    }
}

} // namespace project_io_detail

static void open_upgrade_fallback_readonly(IdeApp& app, std::shared_ptr<core::IdeProjectDoc> fb, const char* status) {
    if (!fb || !fb->loaded) return;
    log_out(app, ALG_CONSOLE_WARN, "自动升级未完成，已按只读安全查看模式打开原工程；详细信息见输出栏。");
    sync_status_and_title(app, status ? status : "自动升级未完成，已只读打开原工程");
    install_project_doc(app, std::move(*fb), /*trusted=*/false, false);
    project_io_detail::reveal_output_pane(app);
}

static std::filesystem::path upgrade_cache_base_dir() {
    namespace fs = std::filesystem;
#ifdef _WIN32
    const std::string base = ec::platform::env_get("LOCALAPPDATA");
    if (!base.empty()) return core::utf8_to_fs_path(base) / "OpenEasy" / "upgrade-cache";
#else
    const std::string xdg = ec::platform::env_get("XDG_CACHE_HOME");
    if (!xdg.empty()) return core::utf8_to_fs_path(xdg) / "OpenEasy" / "upgrade-cache";
    const std::string home = ec::platform::env_get("HOME");
    if (!home.empty()) return core::utf8_to_fs_path(home) / ".cache" / "OpenEasy" / "upgrade-cache";
#endif
    return {};
}

#ifdef _WIN32
static core::MigrationDiagnosticSummary load_migration_diagnostic(const IdeApp::MigrationResult& result) {
    auto parsed = core::parse_migration_diagnostic(result.diagnostic);
    if (!parsed.parsed_json && !result.report.empty()) {
        std::error_code ec;
        const auto rp = core::utf8_to_fs_path(result.report);
        if (std::filesystem::is_regular_file(rp, ec) && !ec) {
            std::ifstream ifs(rp, std::ios::binary);
            if (ifs) {
                std::string file_json((std::istreambuf_iterator<char>(ifs)),
                                      std::istreambuf_iterator<char>());
                auto from_file = core::parse_migration_diagnostic(file_json);
                if (from_file.parsed_json) return from_file;
            }
        }
    }
    return parsed;
}

static void ALG_CALL poll_project_migration(alg_engine engine, alg_timer id, void* context) {
    auto& app = *static_cast<IdeApp*>(context);
    if (!app.migration.valid()) {
        alg_timer_cancel(engine, id);
        return;
    }
    if (app.migration.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    alg_timer_cancel(engine, id);
    auto result = app.migration.get();
    const auto diag = load_migration_diagnostic(result);
    if (result.code != 0 && result.code != 2) {
        log_out(app, ALG_CONSOLE_ERROR, diag.summary_line);
        if (!diag.top_error.empty()) {
            log_out(app, ALG_CONSOLE_ERROR, "错误详情：" + diag.top_error);
        }
        constexpr size_t kMaxLoggedIssues = 50u;
        for (size_t i = 0; i < diag.issues.size() && i < kMaxLoggedIssues; ++i) {
            const auto& iss = diag.issues[i];
            const auto lvl = (iss.severity == "warning" || iss.severity == "repair")
                ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR;
            log_out(app, lvl, "  " + iss.display_line);
        }
        if (diag.issues.size() > kMaxLoggedIssues) {
            log_out(app, ALG_CONSOLE_WARN,
                    "  ... 另有 " + std::to_string(diag.issues.size() - kMaxLoggedIssues) +
                    " 项问题，请查看完整转换报告。");
        }
        if (!diag.parsed_json && diag.plain_lines.size() > 1u) {
            for (size_t i = 1; i < diag.plain_lines.size() && i < 20u; ++i) {
                log_out(app, ALG_CONSOLE_ERROR, "  " + diag.plain_lines[i]);
            }
        }
        std::error_code ec;
        if (!result.report.empty() && std::filesystem::is_regular_file(core::utf8_to_fs_path(result.report), ec) && !ec) {
            log_out(app, ALG_CONSOLE_INFO, "工程转换报告：" + result.report);
        }
        project_io_detail::reveal_output_pane(app);
        sync_status_and_title(app, "工程转换未完成，请查看输出");
        auto fb = std::move(app.migration_fallback_doc);
        app.migration_fallback_doc.reset();
        if (fb && fb->loaded) {
            open_upgrade_fallback_readonly(app, std::move(fb), "自动升级旧版 .e 未完成，已只读打开原工程（详见输出）");
        }
        return;
    }
    const bool repair = result.code == 2;
    log_out(app, repair ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO, "工程转换报告：" + result.report);
    if (!diag.issues.empty()) {
        constexpr size_t kMaxRepairIssues = 20u;
        for (size_t i = 0; i < diag.issues.size() && i < kMaxRepairIssues; ++i) {
            log_out(app, ALG_CONSOLE_WARN, "  " + diag.issues[i].display_line);
        }
        if (diag.issues.size() > kMaxRepairIssues) {
            log_out(app, ALG_CONSOLE_WARN,
                    "  ... 另有 " + std::to_string(diag.issues.size() - kMaxRepairIssues) +
                    (repair ? " 项待修复项，详见报告。" : " 项提示，详见报告。"));
        }
    }
    sync_status_and_title(app, repair ? "已生成待修复 Easy 文本工程，正在打开…" : "已升级为 Easy 文本工程，正在打开…");
    log_out(app, repair ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO,
            repair ? "旧版工程转换完成（部分引用需要修复），正在自动打开 Easy 工程：" + result.output
                   : "旧版工程已自动升级为 Easy 文本工程，正在自动打开：" + result.output);
    app.migration_fallback_doc.reset();
#ifdef _WIN32
    project_io_detail::reveal_output_pane(app);
#endif
    defer_ui_task(app, [&app, output = result.output]() {
        request_open_eproject(app, output, /*prompt_trust=*/false);
    });
}

static void offer_ert_migration(IdeApp& app, std::shared_ptr<core::IdeProjectDoc> doc) {
    namespace fs = std::filesystem;
    if (app.migration.valid()) {
        sync_status_and_title(app, "已有工程正在转换");
        return;
    }
    if (!doc || !doc->source_password.empty() || doc->file_sha256.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "无法自动升级旧版工程：需要未加密且可校验的源文件。");
        if (doc) open_upgrade_fallback_readonly(app, std::move(doc), "自动升级条件不满足，已只读打开原工程");
        else {
#ifdef _WIN32
            project_io_detail::reveal_output_pane(app);
#endif
        }
        return;
    }
    const auto root = core::utf8_to_fs_path(ec::platform::executable_dir());
    const auto tool = root / "easy_migrate.exe";
    const auto override_dir = ec::platform::env_get("EASYCORE_LEGACY_LIB_DIR");
    const auto legacy = override_dir.empty() ? root / "ToBeDel" : core::utf8_to_fs_path(override_dir);
    fs::path target = core::utf8_to_fs_path(app.fne_host.lib_dir_utf8());
    if (!edk::pkg::has_core_ert(target, "win32")) {
        target = core::utf8_to_fs_path(app.fne_host.core().path_utf8).parent_path();
    }
    std::error_code ec;
    if (!fs::is_regular_file(tool, ec) || !fs::is_regular_file(legacy / "krnln.fne", ec) ||
        !edk::pkg::has_core_ert(target, "win32")) {
        log_out(app, ALG_CONSOLE_ERROR,
                "自动升级旧版 .e 需要 easy_migrate.exe、旧库目录中的 krnln.fne 和独立的 ert.fne。旧库目录：" +
                core::fs_path_to_utf8(legacy));
        open_upgrade_fallback_readonly(app, std::move(doc), "缺少旧版升级工具，已只读打开原工程");
        return;
    }
    const std::string source = doc->path_utf8;
    const fs::path input = core::utf8_to_fs_path(source);
    const std::string stem = core::fs_path_to_utf8(input.stem());
    const fs::path base_dir = input.parent_path();
    const fs::path primary_eproj = base_dir / core::utf8_to_fs_path(stem + ".eproj");

    auto pick_fallback_eproj = [&]() -> fs::path {
        fs::path cand = base_dir / core::utf8_to_fs_path(stem + "_easy.eproj");
        for (int suffix = 2; suffix < 100; ++suffix) {
            std::error_code fec;
            const std::string cstem = core::fs_path_to_utf8(cand.stem());
            const fs::path csrc = base_dir / core::utf8_to_fs_path(cstem + ".src");
            const fs::path crep = core::utf8_to_fs_path(core::fs_path_to_utf8(cand) + ".migration.json");
            if (!fs::exists(cand, fec) && !fs::exists(csrc, fec) && !fs::exists(crep, fec)) {
                break;
            }
            cand = base_dir / core::utf8_to_fs_path(stem + "_easy_" + std::to_string(suffix) + ".eproj");
        }
        return cand;
    };

    auto launch_migration = [&app, tool, source, hash = doc->file_sha256, legacy, target, doc](
                                const fs::path& dest_eproj_path) {
        if (app.migration.valid()) return;
        std::error_code lec;
        const std::string dest_eproj = core::fs_path_to_utf8(dest_eproj_path);
        const std::string report = dest_eproj + ".migration.json";
        if (fs::exists(dest_eproj_path, lec) || fs::exists(core::utf8_to_fs_path(report), lec)) {
            log_out(app, ALG_CONSOLE_WARN,
                    "目标 .eproj 工程或转换报告已存在，无法自动覆盖：" + dest_eproj);
            open_upgrade_fallback_readonly(app, doc, "目标文件冲突，已只读打开原工程");
            return;
        }
        const auto timer = alg_timer_start(app.engine, 150, 150, poll_project_migration, &app);
        if (!timer) {
            log_out(app, ALG_CONSOLE_ERROR, "无法启动工程转换任务");
            open_upgrade_fallback_readonly(app, doc, "无法启动升级任务，已只读打开原工程");
            return;
        }
        app.migration_fallback_doc = doc;
        app.migration = std::async(std::launch::async, [=] {
            IdeApp::MigrationResult result{dest_eproj, report, {}};
            if (ec::platform::sha256_file_hex(source) != hash) {
                result.diagnostic = "原文件已变化，请重新打开。";
                return result;
            }
            constexpr size_t kMaxCaptureBytes = 8u * 1024u * 1024u;
            const bool started = ec::platform::run_process_capture(core::fs_path_to_utf8(tool),
                {"to-ez", source, "--legacy-dir", core::fs_path_to_utf8(legacy),
                 "--target-dir", core::fs_path_to_utf8(target), "--out", dest_eproj, "--report", report},
                core::fs_path_to_utf8(tool.parent_path()), [&](const std::string& line) {
                    if (result.diagnostic.size() < kMaxCaptureBytes) {
                        result.diagnostic += line;
                        result.diagnostic.push_back(0x0A);
                    }
                }, result.code);
            if (!started) {
                result.code = -1;
                result.diagnostic = "无法启动 easy_migrate.exe";
            }
            return result;
        });
        log_out(app, ALG_CONSOLE_INFO, "正在自动迁移旧版 .e 工程，目标：" + dest_eproj);
        sync_status_and_title(app, "正在自动升级旧版 .e 工程并打开…");
    };

    fs::path dest_eproj_path = primary_eproj;
    const fs::path primary_report = core::utf8_to_fs_path(core::fs_path_to_utf8(primary_eproj) + ".migration.json");
    if (fs::is_regular_file(primary_eproj, ec) && !ec) {
        const std::string existing_utf8 = core::fs_path_to_utf8(primary_eproj);
        std::error_code tec;
        const auto t_src = fs::last_write_time(input, tec);
        const auto t_ep = fs::last_write_time(primary_eproj, tec);
        if (!tec && t_ep >= t_src) {
            log_out(app, ALG_CONSOLE_INFO,
                    "检测到同名 Easy 工程且不比原 .e 旧，直接打开已有工程：" + existing_utf8);
            sync_status_and_title(app, "已自动打开同名 Easy 工程");
            defer_ui_task(app, [&app, existing_utf8]() {
                request_open_eproject(app, existing_utf8, /*prompt_trust=*/false);
            });
            return;
        }
        dest_eproj_path = pick_fallback_eproj();
        log_out(app, ALG_CONSOLE_INFO,
                "同名 Easy 工程早于原 .e，将自动迁移到新工程文件：" + core::fs_path_to_utf8(dest_eproj_path));
    } else if (fs::exists(primary_report, ec)) {
        dest_eproj_path = pick_fallback_eproj();
    }
    log_out(app, ALG_CONSOLE_INFO,
            "检测到旧版核心 .e 工程，正在自动升级为 ERT + Easy 工程；目标：" +
            core::fs_path_to_utf8(dest_eproj_path) + "（原 .e 文件保持不变）");
    if (doc->source_charset == eobjparse::text::Charset::Gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 编码，升级时将自动转换为 UTF-8 纯文本。");
    }
#ifdef _WIN32
    project_io_detail::reveal_output_pane(app);
#endif
    launch_migration(dest_eproj_path);
}

static void ALG_CALL poll_module_migration(alg_engine engine, alg_timer id, void* context) {
    auto& app = *static_cast<IdeApp*>(context);
    if (!app.module_migration.valid()) {
        alg_timer_cancel(engine, id);
        return;
    }
    if (app.module_migration.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    alg_timer_cancel(engine, id);
    auto batch = app.module_migration.get();
    auto on_done = std::move(app.module_migration_on_done);
    app.module_migration_on_done = {};

    size_t ok_count = 0;
    size_t fail_count = 0;
    for (const auto& item : batch.items) {
        if (item.reused_existing || item.code == 0 || item.code == 2) {
            std::string upd_err;
            if (core::update_upgraded_module_reference(
                    app.project_doc.raw, item.mod_index, item.output_path, app.project_doc.path_utf8, upd_err)) {
                app.project_doc.dirty = true;
                app.ec_status_cache.erase(item.source_path);
                app.ec_status_cache.erase(item.output_path);
                ++ok_count;
                if (item.reused_existing) {
                    log_out(app, ALG_CONSOLE_INFO, "已复用现有 ERT 兼容易模块并更新引用：" + item.output_path);
                } else {
                    const bool repair = (item.code == 2);
                    IdeApp::MigrationResult mr{item.output_path, item.report_path, item.diagnostic, item.code};
                    const auto diag = load_migration_diagnostic(mr);
                    const bool has_warnings = !diag.issues.empty();
                    log_out(app, (repair || has_warnings) ? ALG_CONSOLE_WARN : ALG_CONSOLE_INFO,
                            std::string(repair ? "旧版易模块已升级（含待修复项）并更新引用：" : "旧版易模块升级完成并更新引用：") +
                            item.output_path);
                    for (size_t k = 0; k < diag.issues.size() && k < 20u; ++k) {
                        log_out(app, ALG_CONSOLE_WARN, "  " + diag.issues[k].display_line);
                    }
                    if (has_warnings) {
                        project_io_detail::reveal_output_pane(app);
                    }
                    if (!item.report_path.empty()) {
                        log_out(app, ALG_CONSOLE_INFO, "模块转换报告：" + item.report_path);
                    }
                }
            } else {
                ++fail_count;
                log_out(app, ALG_CONSOLE_ERROR, "更新易模块引用失败：" + upd_err);
            }
        } else {
            ++fail_count;
            IdeApp::MigrationResult mr{item.output_path, item.report_path, item.diagnostic, item.code};
            const auto diag = load_migration_diagnostic(mr);
            log_out(app, ALG_CONSOLE_ERROR, "易模块升级失败 (" + item.source_path + ")：" + diag.summary_line);
            if (!diag.top_error.empty()) {
                log_out(app, ALG_CONSOLE_ERROR, "错误详情：" + diag.top_error);
            }
            constexpr size_t kMaxLoggedIssues = 30u;
            for (size_t k = 0; k < diag.issues.size() && k < kMaxLoggedIssues; ++k) {
                const auto& iss = diag.issues[k];
                const auto lvl = (iss.severity == "warning" || iss.severity == "repair")
                    ? ALG_CONSOLE_WARN : ALG_CONSOLE_ERROR;
                log_out(app, lvl, "  " + iss.display_line);
            }
            if (!diag.parsed_json && diag.plain_lines.size() > 1u) {
                for (size_t k = 1; k < diag.plain_lines.size() && k < 15u; ++k) {
                    log_out(app, ALG_CONSOLE_ERROR, "  " + diag.plain_lines[k]);
                }
            }
            if (!item.report_path.empty()) {
                log_out(app, ALG_CONSOLE_INFO, "模块转换报告：" + item.report_path);
            }
        }
    }

    if (ok_count > 0) {
        populate_program_tree(app);
    }
    if (fail_count > 0) {
        project_io_detail::reveal_output_pane(app);
        sync_status_and_title(app, ("旧版易模块升级完成 " + std::to_string(ok_count) +
                                    " 个，失败 " + std::to_string(fail_count) + " 个（详见输出）").c_str());
    } else if (ok_count > 0) {
        sync_status_and_title(app, ("已自动升级 " + std::to_string(ok_count) +
                                    " 个旧版易模块为 ERT 兼容模块并更新引用").c_str());
    }
    if (on_done) on_done();
}
#endif

void offer_legacy_ec_migration(IdeApp& app,
                               std::vector<size_t> mod_indices,
                               alg_window owner_win,
                               std::function<void()> on_done) {
    if (mod_indices.empty() || !app.has_loaded_project) return;
#ifndef _WIN32
    (void)owner_win;
    (void)on_done;
    log_out(app, ALG_CONSOLE_WARN, "请先在 Windows 下使用 easy_migrate 工具升级旧版易模块。");
    return;
#else
    namespace fs = std::filesystem;
    if (app.module_migration.valid()) {
        sync_status_and_title(app, "已有易模块正在升级");
        return;
    }

    struct PlanItem {
        size_t      mod_index = 0;
        std::string display_name;
        std::string source_path;
        std::string output_path;
        std::string report_path;
        std::string source_hash;
    };
    const auto root = core::utf8_to_fs_path(ec::platform::executable_dir());
    const auto tool = root / "easy_migrate.exe";
    auto derive_legacy_ec_from_ert = [](const std::string& p) -> std::string {
        if (p.size() <= 7u) return {};
        std::string tail = p.substr(p.size() - 7u);
        for (char& c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (tail != ".ert.ec") return {};
        return p.substr(0, p.size() - 7u) + ".ec";
    };

    std::vector<PlanItem> plan;
    const auto& mods = app.project_doc.raw.moduleRecords.modules;
    for (size_t mi : mod_indices) {
        if (mi >= mods.size()) continue;
        const auto& m = mods[mi];
        const std::string resolved = core::resolve_module_reference_path_cached(
            m.path, app.project_doc.path_utf8, app.general_settings.module_dirs);
        if (resolved.empty()) continue;
        const std::string pw = core::lookup_module_password(app.project_doc, m.path, m.name);
        core::EcModuleSummary sum;
        std::string err;
        if (!core::inspect_ec_module_file(resolved, pw, sum, err)) continue;
        if (sum.is_legacy_unencrypted()) {
            PlanItem it;
            it.mod_index = mi;
            it.display_name = core::fs_path_to_utf8(core::utf8_to_fs_path(resolved).filename());
            it.source_path = resolved;
            it.output_path = core::derive_ert_module_output_path(resolved);
            it.report_path = it.output_path + ".migration.json";
            it.source_hash = ec::platform::sha256_file_hex(resolved);
            plan.push_back(std::move(it));
        } else if (sum.loaded && sum.runtime_kind == core::EcRuntimeKind::Ert && sum.has_pending_statements) {
            const std::string legacy_src = derive_legacy_ec_from_ert(resolved);
            if (legacy_src.empty()) continue;
            std::error_code tec, oec, sec;
            const auto out_p = core::utf8_to_fs_path(resolved);
            const auto src_p = core::utf8_to_fs_path(legacy_src);
            if (!fs::is_regular_file(src_p, sec) || sec) continue;
            const auto tool_t = fs::last_write_time(tool, tec);
            const auto out_t = fs::last_write_time(out_p, oec);
            if (tec || oec || !(tool_t > out_t)) continue;
            core::EcModuleSummary src_sum;
            std::string src_err;
            if (!core::inspect_ec_module_file(legacy_src, pw, src_sum, src_err) ||
                !src_sum.is_legacy_unencrypted()) {
                continue;
            }
            PlanItem it;
            it.mod_index = mi;
            it.display_name = core::fs_path_to_utf8(src_p.filename());
            it.source_path = legacy_src;
            it.output_path = resolved;
            it.report_path = it.output_path + ".migration.json";
            it.source_hash = ec::platform::sha256_file_hex(legacy_src);
            plan.push_back(std::move(it));
        }
    }
    if (plan.empty()) return;

    const auto override_dir = ec::platform::env_get("EASYCORE_LEGACY_LIB_DIR");
    const auto legacy = override_dir.empty() ? root / "ToBeDel" : core::utf8_to_fs_path(override_dir);
    fs::path target = core::utf8_to_fs_path(app.fne_host.lib_dir_utf8());
    if (!edk::pkg::has_core_ert(target, "win32")) {
        target = core::utf8_to_fs_path(app.fne_host.core().path_utf8).parent_path();
    }
    std::error_code ec;
    if (!fs::is_regular_file(tool, ec) || !fs::is_regular_file(legacy / "krnln.fne", ec) ||
        !edk::pkg::has_core_ert(target, "win32")) {
        log_out(app, ALG_CONSOLE_ERROR,
                "升级旧版易模块需要 easy_migrate.exe、旧库目录中的 krnln.fne 和独立的 ert.fne。旧库目录：" +
                core::fs_path_to_utf8(legacy));
        project_io_detail::reveal_output_pane(app);
        return;
    }

    log_out(app, ALG_CONSOLE_INFO,
            "检测到 " + std::to_string(plan.size()) + " 个旧版易模块，正在自动升级为 ERT 兼容模块（保留原 .ec 文件）：");
    for (const auto& p : plan) {
        const auto out_fname = core::fs_path_to_utf8(core::utf8_to_fs_path(p.output_path).filename());
        log_out(app, ALG_CONSOLE_INFO, "  • " + p.display_name + "  ->  " + out_fname);
    }
#ifdef _WIN32
    project_io_detail::reveal_output_pane(app);
#endif
    if (app.module_migration.valid()) return;
    const auto timer = alg_timer_start(app.engine, 150, 150, poll_module_migration, &app);
    if (!timer) {
        log_out(app, ALG_CONSOLE_ERROR, "无法启动旧版易模块转换任务");
#ifdef _WIN32
        project_io_detail::reveal_output_pane(app);
#endif
        return;
    }
    app.module_migration_on_done = std::move(on_done);
    app.module_migration = std::async(std::launch::async, [tool, legacy, target, plan = std::move(plan)]() {
        IdeApp::ModuleMigrationBatchResult batch;
        batch.items.reserve(plan.size());
        constexpr size_t kMaxCaptureBytes = 8u * 1024u * 1024u;
        for (const auto& p : plan) {
            IdeApp::ModuleMigrationItemResult r;
            r.mod_index = p.mod_index;
            r.source_path = p.source_path;
            r.output_path = p.output_path;
            r.report_path = p.report_path;

            // 若目标 .ert.ec 已存在、有效且未过时（不含迁移器更新前的降级待编译语句），直接复用并更新工程引用
            std::error_code fec;
            const fs::path out_p = core::utf8_to_fs_path(p.output_path);
            if (fs::is_regular_file(out_p, fec) && !fec) {
                core::EcModuleSummary existing_sum;
                std::string existing_err;
                if (core::inspect_ec_module_file(p.output_path, {}, existing_sum, existing_err) &&
                    existing_sum.loaded && existing_sum.runtime_kind == core::EcRuntimeKind::Ert) {
                    bool need_refresh = false;
                    std::error_code tec, oec, sec;
                    const auto out_t = fs::last_write_time(out_p, oec);
                    const auto src_t = fs::last_write_time(core::utf8_to_fs_path(p.source_path), sec);
                    if (!oec && !sec && src_t > out_t) need_refresh = true;
                    if (!need_refresh && existing_sum.has_pending_statements) {
                        const auto tool_t = fs::last_write_time(tool, tec);
                        if (!oec && !tec && tool_t > out_t) need_refresh = true;
                    }
                    if (!need_refresh) {
                        r.code = 0;
                        r.reused_existing = true;
                        batch.items.push_back(std::move(r));
                        continue;
                    }
                }
            }

            if (!p.source_hash.empty() && ec::platform::sha256_file_hex(p.source_path) != p.source_hash) {
                r.code = -1;
                r.diagnostic = "原模块文件已变化，请重新打开工程。";
                batch.items.push_back(std::move(r));
                continue;
            }
            const std::string staged_out = p.output_path + ".staging.ec";
            const std::string staged_report = p.report_path + ".staging.json";
            const fs::path staged_out_p = core::utf8_to_fs_path(staged_out);
            const fs::path staged_rep_p = core::utf8_to_fs_path(staged_report);
            const fs::path final_rep_p = core::utf8_to_fs_path(p.report_path);
            {
                std::error_code rm_ec;
                fs::remove(staged_out_p, rm_ec);
                fs::remove(staged_rep_p, rm_ec);
            }
            const bool started = ec::platform::run_process_capture(
                core::fs_path_to_utf8(tool),
                {"convert", p.source_path, "--legacy-dir", core::fs_path_to_utf8(legacy),
                 "--target-dir", core::fs_path_to_utf8(target),
                 "--out", staged_out, "--report", staged_report},
                core::fs_path_to_utf8(tool.parent_path()),
                [&](const std::string& line) {
                    if (r.diagnostic.size() < kMaxCaptureBytes) {
                        r.diagnostic += line;
                        r.diagnostic.push_back(0x0A);
                    }
                },
                r.code);
            if (!started) {
                r.code = -1;
                r.diagnostic = "无法启动 easy_migrate.exe";
            } else {
                auto replace_staged = [](const fs::path& src, const fs::path& dst) -> bool {
                    std::error_code ec_chk;
                    if (!fs::is_regular_file(src, ec_chk) || ec_chk) return false;
#ifdef _WIN32
                    if (::MoveFileExW(src.c_str(), dst.c_str(),
                                      MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE) {
                        return true;
                    }
#endif
                    std::error_code ec_rm, ec_rn;
                    fs::remove(dst, ec_rm);
                    fs::rename(src, dst, ec_rn);
                    return !ec_rn;
                };
                if (r.code == 0 || r.code == 2) {
                    if (!replace_staged(staged_out_p, out_p)) {
                        r.code = -1;
                        r.diagnostic = "无法写入升级后的易模块文件（可能正被占用）：" + p.output_path;
                    }
                }
                std::error_code rep_ec;
                if (fs::is_regular_file(staged_rep_p, rep_ec) && !rep_ec) {
                    (void)replace_staged(staged_rep_p, final_rep_p);
                }
                std::error_code cl_ec;
                fs::remove(staged_out_p, cl_ec);
                fs::remove(staged_rep_p, cl_ec);
            }
            batch.items.push_back(std::move(r));
        }
        return batch;
    });
    sync_status_and_title(app, "正在自动升级旧版易模块为 ERT 兼容模块…");
    (void)owner_win;
#endif
}

static void expand_binary_e_doc_to_ez_and_open(
    IdeApp& app,
    std::shared_ptr<core::IdeProjectDoc> pending,
    const std::filesystem::path& target_eproj,
    const std::string& source_dir_override = {}) {
    if (!pending) return;
    namespace fs = std::filesystem;
    const std::string orig_e_path = pending->path_utf8;

    std::string enc_err;
    (void)eobjparse::UpgradeProjectToUtf8(pending->raw, &enc_err);
    if (!enc_err.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "升级 .e 工程编码失败：" + enc_err);
        open_upgrade_fallback_readonly(app, pending, "升级编码失败，已只读打开原工程（详见输出）");
        return;
    }

    // 导出 .ez / .ui.ez 前先按槽位加载原 .e 工程引用的支持库元数据，确保组件类型与命令名无损展开。
    (void)sync_project_library_directory(app, orig_e_path, /*force_rescan=*/true);
    std::vector<MissingLibIssue> export_missing;
    load_project_libraries_for_raw(app, pending->raw, /*trusted=*/true, &export_missing);
    if (app.fne_host.core_loaded() &&
        pending->source_charset == eobjparse::text::Charset::Gbk &&
        !pending->win32_props_converted_from_gbk &&
        !pending->raw.resource.forms.empty()) {
        (void)app.fne_host.convert_project_win32_properties(pending->raw, /*to_gbk=*/false);
        pending->win32_props_converted_from_gbk = true;
    }

    const std::string proj_label = easy_lang::is_eproj_path(target_eproj)
        ? core::fs_path_to_utf8(target_eproj.stem())
        : core::fs_path_to_utf8(target_eproj.filename());
    if (!proj_label.empty() &&
        (pending->raw.userInfo.programName.empty() ||
         pending->raw.userInfo.programName == "新建程序")) {
        pending->raw.userInfo.programName = proj_label;
    }

    core::EzSaveOptions ez_opts;
    ez_opts.source_dir = source_dir_override;
    for (const auto& [slot, summary] : app.fne_host.active_libraries()) {
        const std::string stem = lib_stem_lower(summary.file_name);
        if (!stem.empty()) ez_opts.ide_enabled_libraries.push_back(stem);
    }
    if (const auto* act_cond = pending->raw.compileConditions.ActiveLabel()) {
        ez_opts.active_condition_profile = *act_cond;
    }

    auto attempt_save_ez = [&](const fs::path& dest, const std::string& src_rel, std::string& out_err,
                               fs::path& out_manifest) -> bool {
        core::EzSaveOptions opts = ez_opts;
        opts.source_dir = src_rel;
        return core::save_project_as_ez_dir(*pending, app.sdk_meta, dest, opts, out_err, &out_manifest);
    };

    std::string err;
    fs::path written_manifest;
    fs::path final_target = target_eproj;
    bool saved = attempt_save_ez(target_eproj, source_dir_override, err, written_manifest);
    if (!saved) {
        // 源目录不可写或存在冲突时，自动改写到本地升级缓存目录，仍不弹窗。
        const fs::path cache_base = upgrade_cache_base_dir();
        if (!cache_base.empty()) {
            std::error_code cec;
            const std::string sha16 = pending->file_sha256.empty() ? "unknown" : pending->file_sha256.substr(0, 16);
            fs::path cache_dir = cache_base / core::utf8_to_fs_path(sha16);
            for (int n = 2; fs::exists(cache_dir, cec) && n < 100; ++n) {
                cache_dir = cache_base / core::utf8_to_fs_path(sha16 + "-" + std::to_string(n));
            }
            std::error_code mkec;
            fs::create_directories(cache_dir, mkec);
            if (!mkec) {
                const fs::path cache_dest = cache_dir / target_eproj.filename();
                std::string err2;
                fs::path man2;
                if (attempt_save_ez(cache_dest, {}, err2, man2)) {
                    log_out(app, ALG_CONSOLE_WARN,
                            "原目录无法写入 Easy 升级文件（" + err + "），已自动改写到备用目录：" +
                            core::fs_path_to_utf8(cache_dest));
                    saved = true;
                    final_target = cache_dest;
                    written_manifest = man2;
                } else {
                    err += "；备用目录同样失败：" + err2;
                }
            }
        }
    }
    if (!saved) {
        if (app.has_loaded_project && app.project_doc.loaded) {
            (void)sync_project_library_directory(app, app.project_doc.path_utf8, /*force_rescan=*/true);
            load_trusted_project_libraries(app, !app.safe_view_only, nullptr);
        }
        log_out(app, ALG_CONSOLE_ERROR, "升级展开 .e 为 Easy 文本工程失败：" + err);
        open_upgrade_fallback_readonly(app, pending, "升级展开失败，已只读打开原工程（详见输出）");
        return;
    }

    const fs::path manifest_path = !written_manifest.empty() ? written_manifest : final_target;
    const std::string manifest_utf8 = core::fs_path_to_utf8(manifest_path);
    const std::string manifest_sha = ec::platform::sha256_file_hex(manifest_utf8);
    app.trust_registry.trust_project(pending->raw, manifest_sha);
    log_out(app, ALG_CONSOLE_INFO,
            "已将旧版 .e 工程自动升级展开为 Easy 工程：" + manifest_utf8 +
            "（原 .e 文件完整保留：" + orig_e_path + "）");
    log_out(app, ALG_CONSOLE_INFO, "正在自动打开生成的 Easy 工程…");
#ifdef _WIN32
    project_io_detail::reveal_output_pane(app);
#endif
    request_open_eproject(app, manifest_utf8, /*prompt_trust=*/false);
}


static void install_or_upgrade_project_proceed(
    IdeApp& app, core::IdeProjectDoc doc, bool trusted, bool confirm_upgrade,
    std::function<void(bool)> on_after_install) {
    if (trusted && doc.raw.program.libraries.empty()) {
        log_out(app, ALG_CONSOLE_ERROR, "工程没有声明核心运行时，请先检查依赖。");
        return;
    }
    if (trusted) {
        using edk::runtime::CoreKind;
        const auto& dependency = doc.raw.program.libraries.front();
        const auto project = edk::runtime::from_guid(dependency.guid);
        if (project != CoreKind::Unknown &&
            !edk::runtime::matches(core::normalize_core_aware_lib_stem(dependency.file), dependency.guid)) {
            log_out(app, ALG_CONSOLE_ERROR, "工程的核心库文件名与 GUID 不匹配，请检查依赖。");
            return;
        }
        if (project != CoreKind::Ert) {
            if (project == CoreKind::Legacy && !core::predates_ert_source(doc.raw.systemInfo)) {
                log_out(app, ALG_CONSOLE_ERROR, "源码版本要求 ERT，但工程仍声明旧核心，请检查工程依赖。");
                return;
            }
#ifdef _WIN32
            if (project == CoreKind::Legacy) {
                offer_ert_migration(app, std::make_shared<core::IdeProjectDoc>(std::move(doc)));
                return;
            }
#endif
            log_out(app, ALG_CONSOLE_ERROR, "请先使用 Windows 转换工具核对旧库身份并升级工程。");
            return;
        }
    }
    if (!confirm_upgrade || !trusted || doc.project_format != core::ProjectFormat::BinaryE) {
        install_project_doc(app, std::move(doc), trusted, false);
        if (on_after_install) on_after_install(trusted);
        return;
    }

    namespace fs = std::filesystem;
    auto pending = std::make_shared<core::IdeProjectDoc>(std::move(doc));
    const fs::path orig_path = core::utf8_to_fs_path(pending->path_utf8);
    const fs::path orig_dir = orig_path.parent_path();
    const std::string orig_stem = core::fs_path_to_utf8(orig_path.stem());
    const fs::path default_eproj = orig_dir / core::utf8_to_fs_path(orig_stem + ".eproj");
    const std::string default_src_rel = orig_stem + ".src";
    std::error_code ec;
    if (fs::is_regular_file(default_eproj, ec) && !ec) {
        const std::string existing_utf8 = core::fs_path_to_utf8(default_eproj);
        std::error_code tec;
        const auto t_src = fs::last_write_time(orig_path, tec);
        const auto t_ep = fs::last_write_time(default_eproj, tec);
        if (!tec && t_ep >= t_src) {
            log_out(app, ALG_CONSOLE_INFO,
                    "检测到同名 Easy 工程且不比原 .e 旧，直接打开已有工程（未重新展开 .e）：" + existing_utf8);
            sync_status_and_title(app, "已自动打开同名 Easy 工程");
            defer_ui_task(app, [&app, existing_utf8]() {
                request_open_eproject(app, existing_utf8, /*prompt_trust=*/false);
            });
            return;
        }
    }
    auto path_taken = [&](const fs::path& ep) {
        std::error_code cec;
        if (fs::exists(ep, cec) && !cec) return true;
        const std::string stem = core::fs_path_to_utf8(ep.stem());
        const fs::path src_dir = orig_dir / core::utf8_to_fs_path(stem + ".src");
        if (fs::exists(src_dir, cec) && !cec) return true;
        if (fs::exists(core::utf8_to_fs_path(core::fs_path_to_utf8(ep) + ".migration.json"), cec) && !cec) return true;
        return false;
    };
    fs::path target_eproj = default_eproj;
    std::string src_dir_rel = default_src_rel;
    if (path_taken(target_eproj)) {
        for (int suffix = 2; suffix < 100; ++suffix) {
            const fs::path cand = orig_dir / core::utf8_to_fs_path(orig_stem + "_easy_" + std::to_string(suffix) + ".eproj");
            if (!path_taken(cand)) {
                target_eproj = cand;
                src_dir_rel = orig_stem + "_easy_" + std::to_string(suffix) + ".src";
                break;
            }
        }
        if (target_eproj == default_eproj) {
            const fs::path cache_base = upgrade_cache_base_dir();
            if (!cache_base.empty()) {
                const std::string sha16 = pending->file_sha256.empty() ? "unknown" : pending->file_sha256.substr(0, 16);
                const fs::path cache_dir = cache_base / core::utf8_to_fs_path(sha16 + "-" + orig_stem);
                std::error_code mkec;
                fs::create_directories(cache_dir, mkec);
                if (!mkec) {
                    target_eproj = cache_dir / core::utf8_to_fs_path(orig_stem + ".eproj");
                    src_dir_rel.clear();
                }
            }
        }
        log_out(app, ALG_CONSOLE_INFO,
                "同名 Easy 工程已存在或早于原 .e，将自动展开到新工程文件：" + core::fs_path_to_utf8(target_eproj));
    } else {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版二进制 .e 工程，正在自动升级为 Easy 工程（原 .e 文件保持不变）");
    }
    log_out(app, ALG_CONSOLE_INFO, "目标工程：" + core::fs_path_to_utf8(target_eproj));
    if (pending->source_charset == eobjparse::text::Charset::Gbk) {
        log_out(app, ALG_CONSOLE_INFO, "检测到旧版 GBK 编码，升级时将自动转换为 UTF-8 纯文本。");
    }
#ifdef _WIN32
    project_io_detail::reveal_output_pane(app);
#endif
    sync_status_and_title(app, "正在自动升级为 Easy 工程并打开…");
    defer_ui_task(app, [&app, pending, target_eproj, src_dir_rel] {
        expand_binary_e_doc_to_ez_and_open(app, pending, target_eproj, src_dir_rel);
    });
}


void install_or_upgrade_project(IdeApp& app, core::IdeProjectDoc doc, bool trusted,
                                bool confirm_upgrade, std::function<void(bool)> on_after_install) {
    if (trusted) {
        const std::string prev_proj_path = app.has_loaded_project ? app.project_doc.path_utf8 : std::string{};
        auto untrusted = collect_untrusted_project_libraries(app, doc.raw, doc.path_utf8);
        if (!untrusted.empty() && !app.suppress_mru_persist && app.window) {
            auto held = std::make_shared<core::IdeProjectDoc>(std::move(doc));
            ensure_libraries_trusted(
                app, "安全信任确认 — 工程引用了未认证支持库", std::move(untrusted),
                /*allow_safe_view=*/true,
                [&app, held, confirm_upgrade, prev_proj_path, cb = std::move(on_after_install)](int decision) mutable {
                    if (decision == 2) {
                        install_or_upgrade_project_proceed(
                            app, std::move(*held), /*trusted=*/true, confirm_upgrade, std::move(cb));
                    } else if (decision == 1) {
                        log_out(app, ALG_CONSOLE_WARN,
                                "已跳过未信任支持库，按只读安全查看模式打开工程（零未授权 DLL 执行）。");
                        install_project_doc(app, std::move(*held), /*trusted=*/false, false);
                        if (cb) cb(false);
                    } else {
                        (void)sync_project_library_directory(app, prev_proj_path, /*force_rescan=*/false);
                        sync_status_and_title(app, "已取消打开包含未信任支持库的工程");
                    }
                });
            return;
        }
    }
    install_or_upgrade_project_proceed(
        app, std::move(doc), trusted, confirm_upgrade, std::move(on_after_install));
}

} // namespace easycore_ide
