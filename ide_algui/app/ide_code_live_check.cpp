#include "ide_code_workspace_internal.hpp"
#include "ide_core/ide_project_store.hpp"
#include "ide_core/ide_text_utils.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

namespace {

template <typename Pred>
bool clear_editor_row_live_diags(IdeApp& app, alg_widget ed, int32_t row,
                                 uint32_t& out_cur_flags, Pred&& match_diag) {
    const size_t before = app.build_diagnostics.size();
    std::erase_if(app.build_diagnostics, std::forward<Pred>(match_diag));
    const bool removed_stale = (app.build_diagnostics.size() != before);
    constexpr uint32_t kDiagMask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    out_cur_flags = algui_code_editor_row_flags(ed, row);
    if (out_cur_flags & kDiagMask) {
        algui_code_editor_set_row_flags(ed, row, out_cur_flags & ~kDiagMask);
    }
    return removed_stale;
}

std::string record_editor_row_live_diag(IdeApp& app, alg_widget ed, int32_t row,
                                        uint32_t orig_flags, const std::string& tab_title,
                                        bool is_error, const std::string& code,
                                        const std::string& message,
                                        const char* err_prefix, const char* warn_prefix,
                                        bool allow_rebuild_list) {
    constexpr uint32_t kDiagMask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    const uint32_t add_fl = is_error ? ALGUI_CODE_ROW_ERROR : ALGUI_CODE_ROW_WARNING;
    algui_code_editor_set_row_flags(ed, row, (orig_flags & ~kDiagMask) | add_fl);
    const std::string proj_name = app.project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app.project_doc.raw.userInfo.programName;
    core::BuildDiagnostic bd;
    bd.kind = is_error ? 0 : 1;
    bd.code = code;
    bd.message = message;
    bd.project = proj_name;
    bd.file = tab_title;
    bd.line = row + 1;
    app.build_diagnostics.push_back(std::move(bd));
    if (allow_rebuild_list) rebuild_error_list(app);
    return std::string(is_error ? err_prefix : warn_prefix) + message;
}

} // namespace

namespace code_ws_detail {

std::string editor_tab_title(const IdeApp& app, alg_widget ed) {
    if (const DocTabInfo* tab = find_doc_tab_for_editor(app, ed)) return tab->title;
    return {};
}

bool is_live_stmt_diag_code(const std::string& c) noexcept {
    return c == "E1001" || c == "E1002" || c == "E1003" || c == "E1004" ||
           c == "W1005" || c == "W2001";
}

// 校验当前编辑行上的扩展属性单元格（属性名/属性值），实时在行首/波浪线与错误列表呈现红错或黄警
std::string validate_editor_attr_row(IdeApp& app, alg_widget ed, int32_t row, int32_t col) {
    if (!ed || row < 0 || row >= algui_code_editor_row_count(ed)) return {};
    const int32_t dk = algui_code_editor_row_decl_kind(ed, row);
    if (dk == ALGUI_CODE_DECL_NONE) return {};

    int32_t host_dk = dk;
    if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
        for (int32_t r = row - 1; r >= 0; --r) {
            const int32_t pdk = algui_code_editor_row_decl_kind(ed, r);
            if (pdk == ALGUI_CODE_DECL_ATTRIBUTE) continue;
            if (pdk != ALGUI_CODE_DECL_NONE) host_dk = pdk;
            break;
        }
    }
    const int32_t attr_nc = decl_kind_attr_name_col(host_dk);
    if (attr_nc < 0 || (col != attr_nc && col != attr_nc + 1)) return {};

    const char* raw_n = algui_code_editor_cell_text(ed, row, attr_nc);
    const char* raw_v = algui_code_editor_cell_text(ed, row, attr_nc + 1);
    const std::string_view aname = core::trim_ascii_sv(raw_n ? std::string_view(raw_n) : std::string_view{});
    const std::string_view aval  = core::trim_ascii_sv(raw_v ? std::string_view(raw_v) : std::string_view{});

    const std::string tab_title = editor_tab_title(app, ed);
    const int32_t line_1 = row + 1;
    auto is_attr_diag_code = [](const std::string& c) {
        return c == "E1011" || c == "E1018" || c == "E1019" || c == "E1020" || c == "W1019";
    };
    uint32_t cur_fl = 0;
    const bool removed_stale = clear_editor_row_live_diags(
        app, ed, row, cur_fl, [&](const core::BuildDiagnostic& bd) {
            return bd.file == tab_title && bd.line == line_1 && is_attr_diag_code(bd.code);
        });

    if (aname.empty() && aval.empty()) {
        if (removed_stale) rebuild_error_list(app);
        return {};
    }

    const auto outcome = core::validate_extended_attribute(
        app.sdk_meta, aname, aval, decl_kind_to_attr_target(host_dk));
    if (!outcome.ok || outcome.warning) {
        return record_editor_row_live_diag(
            app, ed, row, cur_fl, tab_title, !outcome.ok, outcome.code, outcome.message,
            "扩展属性错误: ", "扩展属性警告: ", true);
    }
    if (removed_stale) rebuild_error_list(app);
    return {};
}

void revalidate_errored_statement_rows(IdeApp& app, alg_widget ed) {
    if (!ed || !is_assembly_code_tab(app, ed)) return;
    const int32_t rc = algui_code_editor_row_count(ed);
    const uint32_t diag_mask = ALGUI_CODE_ROW_ERROR | ALGUI_CODE_ROW_WARNING;
    bool touched = false;
    for (int32_t r = 0; r < rc; ++r) {
        if (algui_code_editor_row_decl_kind(ed, r) != ALGUI_CODE_DECL_NONE) continue;
        if ((algui_code_editor_row_flags(ed, r) & diag_mask) == 0u) continue;
        (void)validate_editor_statement_row(app, ed, r, /*allow_rebuild_list=*/false);
        touched = true;
    }
    if (touched) rebuild_error_list(app);
}

} // namespace code_ws_detail

// 实时轻量校验单行语句：不弹模态框阻断输入，改为行波浪线标红/标黄 + 悬停诊断 + 错误列表同步
std::string validate_editor_statement_row(IdeApp& app, alg_widget ed, int32_t row, bool allow_rebuild_list) {
    if (!ed || row < 0 || row >= algui_code_editor_row_count(ed)) return {};
    if (!is_assembly_code_tab(app, ed)) return {};
    if (algui_code_editor_row_decl_kind(ed, row) != ALGUI_CODE_DECL_NONE) return {};

    const std::string tab_title = code_ws_detail::editor_tab_title(app, ed);
    const int32_t line_1 = row + 1;
    uint32_t cur_fl = 0;
    const bool removed_stale = clear_editor_row_live_diags(
        app, ed, row, cur_fl, [&](const core::BuildDiagnostic& bd) {
            return bd.target_kind == core::BuildDiagTargetKind::None && bd.handler_id == 0 &&
                   bd.file == tab_title && bd.line == line_1 && code_ws_detail::is_live_stmt_diag_code(bd.code);
        });

    if (cur_fl & ALGUI_CODE_ROW_INACTIVE) {
        if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
        return {};
    }

    const char* raw_stmt = algui_code_editor_cell_text(ed, row, 0);
    const std::string_view stmt = raw_stmt ? std::string_view(raw_stmt) : std::string_view{};
    if (core::trim_ascii_sv(stmt).empty()) {
        if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
        return {};
    }

    const eobjparse::sections::Assembly* ed_asm = resolve_editor_assembly(app, ed);
    const std::string live_src = export_code_editor_source_utf8(ed);
    const std::string sub_name = find_enclosing_sub_name(ed, row);
    std::vector<std::string> extra_storage;
    std::vector<std::string_view> extra_views;
    collect_live_extra_sources(app, ed, extra_storage, extra_views);

    // 当前行是否位于 .尝试 块内：单行实时校验没有块栈，需按缩进向上找所属块头，
    // 否则 .尝试 内调用 @可错误 子程序会误报 E1001。
    bool inside_try = false;
    {
        auto leading_indent = [](std::string_view sv) {
            int n = 0;
            for (char c : sv) {
                if (c == ' ') n += 1;
                else if (c == '\t') n += 4;
                else break;
            }
            return n;
        };
        auto dir_is = [](std::string_view sv, std::string_view name) {
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            if (!sv.empty() && sv.front() == '.') sv.remove_prefix(1);
            return sv.starts_with(name);
        };
        int cur_indent = leading_indent(stmt);
        for (int32_t r = row - 1; r >= 0; --r) {
            if (algui_code_editor_row_decl_kind(ed, r) == ALGUI_CODE_DECL_SUB) break;
            const char* t = algui_code_editor_cell_text(ed, r, 0);
            if (!t) continue;
            std::string_view sv(t);
            const int ind = leading_indent(sv);
            while (!sv.empty() && (sv.front() == ' ' || sv.front() == '\t')) sv.remove_prefix(1);
            while (!sv.empty() && (sv.back() == ' ' || sv.back() == '\t')) sv.remove_suffix(1);
            if (sv.empty() || sv.front() == '\'' || sv.starts_with("//")) continue;
            if (ind >= cur_indent) continue;
            if (dir_is(sv, "尝试结束") || dir_is(sv, "尝试")) {
                inside_try = dir_is(sv, "尝试") && !dir_is(sv, "尝试结束");
                break;
            }
            if (dir_is(sv, "出错")) { inside_try = false; break; }
            if (dir_is(sv, "如果结束") || dir_is(sv, "如果真结束") || dir_is(sv, "判断结束") ||
                dir_is(sv, "并发结束") || dir_is(sv, "条件判断结束")) {
                inside_try = false;
                break;
            }
            cur_indent = ind;
        }
    }
    const auto outcome = core::validate_live_statement(
        app.project_doc.raw, ed_asm, app.sdk_meta,
        live_src, sub_name, stmt, extra_views, false, inside_try, false);
    if (!outcome.ok || outcome.is_warning) {
        return record_editor_row_live_diag(
            app, ed, row, cur_fl, tab_title, !outcome.ok, outcome.code, outcome.message,
            "语句错误: ", "语句提示: ", allow_rebuild_list);
    }
    if (removed_stale && allow_rebuild_list) rebuild_error_list(app);
    return {};
}

std::string revalidate_code_tab(IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return {};
    if (!is_assembly_code_tab(app, tab.editor)) return {};
    const int32_t rows = algui_code_editor_row_count(tab.editor);
    std::string last;
    // 语句级实时检查统一由后台单遍 commit_assembly_source + easycl check 异步完成，
    // 绝不在 UI 线程逐行 O(N^2) 重导全文与重建符号表；此处仅做轻量的扩展属性行校验。
    for (int32_t r = 0; r < rows; ++r) {
        const int32_t dk = algui_code_editor_row_decl_kind(tab.editor, r);
        if (dk == ALGUI_CODE_DECL_NONE) continue;
        int32_t host_dk = dk;
        if (dk == ALGUI_CODE_DECL_ATTRIBUTE) {
            for (int32_t k = r - 1; k >= 0; --k) {
                const int32_t pdk = algui_code_editor_row_decl_kind(tab.editor, k);
                if (pdk == ALGUI_CODE_DECL_ATTRIBUTE) continue;
                if (pdk != ALGUI_CODE_DECL_NONE) host_dk = pdk;
                break;
            }
        }
        const int32_t attr_nc = decl_kind_attr_name_col(host_dk);
        if (attr_nc >= 0) {
            const std::string d = code_ws_detail::validate_editor_attr_row(app, tab.editor, r, attr_nc);
            if (!d.empty()) last = d;
        }
    }
    (void)refresh_code_tab_compile_diagnostics(app, tab);
    return last;
}

struct IdeApp::LiveCheckWorker {
    struct Job {
        uint64_t                gen = 0;
        alg_widget              editor = 0;
        uint32_t                asm_id = 0;
        int32_t                 asm_index = -1;
        std::string             title;
        std::string             proj_name;
        std::string             project_path;
        std::string             easycl;
        std::string             toolchain;
        bool                    check_dead_loop = true;
        std::string             src;
        core::SdkMetadataIndex  sdk;
        core::IdeProjectDoc     tdoc;
    };

    IdeApp*                                  app = nullptr;
    alg_engine                               engine = 0;
    std::atomic<bool>                        alive{true};
    alg_timer                                debounce_timer = 0; // UI 线程独占
    std::unordered_map<alg_widget, uint64_t> pending_debounce;   // UI 线程独占

    std::mutex                               mtx;
    std::condition_variable                  cv;
    bool                                     stop = false;
    std::unordered_map<alg_widget, uint64_t> latest_gen;
    std::unordered_map<alg_widget, Job>      queued;
    std::vector<alg_widget>                  order;
    std::thread                              thread;
};

namespace {

struct LiveCheckUiPayload {
    std::weak_ptr<IdeApp::LiveCheckWorker> worker;
    uint64_t                               gen = 0;
    alg_widget                             editor = 0;
    uint32_t                               asm_id = 0;
    std::string                            project_path;
    std::string                            src;
    core::CodeCommitResult                 commit_res;
    core::IdeProjectDoc                    tdoc;
    std::vector<std::string>               raw_lines;
};

void ALG_CALL apply_live_check_result_on_ui(void* u) {
    auto* payload = static_cast<LiveCheckUiPayload*>(u);
    if (!payload) return;
    auto w = payload->worker.lock();
    if (!w || !w->alive.load(std::memory_order_acquire) || !w->app) return;
    IdeApp& app = *w->app;
    if (!app.project_doc.loaded || app.safe_view_only || is_debug_readonly(app)) return;
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        auto it = w->latest_gen.find(payload->editor);
        if (it == w->latest_gen.end() || it->second != payload->gen) return;
    }
    const DocTabInfo* tab = find_doc_tab_for_editor(app, payload->editor);
    if (!tab || tab->kind != DocTabInfo::Kind::Code || !tab->editor) return;
    if (tab->asm_index < 0 ||
        static_cast<size_t>(tab->asm_index) >= app.project_doc.raw.program.assemblies.size()) {
        return;
    }
    if (app.project_doc.raw.program.assemblies[static_cast<size_t>(tab->asm_index)].id != payload->asm_id) {
        return;
    }
    std::vector<core::BuildDiagnostic> merged;
    code_ws_detail::collect_commit_diagnostics_for_tab(app, *tab, payload->src, payload->commit_res, merged);
    code_ws_detail::parse_and_merge_easycl_lines(app, *tab, payload->tdoc, payload->project_path, payload->raw_lines, merged);
    code_ws_detail::apply_tab_compile_diagnostics(app, *tab, std::move(merged));
}

void ALG_CALL release_live_check_payload(void* u) {
    delete static_cast<LiveCheckUiPayload*>(u);
}

std::shared_ptr<IdeApp::LiveCheckWorker> ensure_live_check_worker(IdeApp& app) {
    if (app.live_check_worker) return app.live_check_worker;
    auto w = std::make_shared<IdeApp::LiveCheckWorker>();
    w->app = &app;
    w->engine = app.engine;
    std::weak_ptr<IdeApp::LiveCheckWorker> weak_w = w;
    w->thread = std::thread([raw = w.get(), weak_w]() {
        static std::atomic<uint64_t> s_live_seq{0};
        for (;;) {
            IdeApp::LiveCheckWorker::Job job;
            {
                std::unique_lock<std::mutex> lk(raw->mtx);
                raw->cv.wait(lk, [&] { return raw->stop || !raw->order.empty(); });
                if (raw->stop) break;
                const alg_widget ed = raw->order.front();
                raw->order.erase(raw->order.begin());
                auto it = raw->queued.find(ed);
                if (it == raw->queued.end()) continue;
                job = std::move(it->second);
                raw->queued.erase(it);
                auto git = raw->latest_gen.find(ed);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }

            core::CodeCommitResult commit_res;
            if (job.asm_index >= 0 &&
                static_cast<size_t>(job.asm_index) < job.tdoc.raw.program.assemblies.size()) {
                (void)core::commit_assembly_source(job.tdoc.raw, static_cast<size_t>(job.asm_index),
                                                   job.src, job.sdk, commit_res,
                                                   core::StatementPolicy::PreservePending);
            }

            {
                std::lock_guard<std::mutex> lk(raw->mtx);
                if (raw->stop) break;
                auto git = raw->latest_gen.find(job.editor);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }

            std::vector<std::string> raw_lines;
            if (!job.easycl.empty()) {
                std::error_code ec;
                const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path(ec) / "easylens_live_check";
                if (!ec) std::filesystem::create_directories(tmp_dir, ec);
                if (!ec) {
                    const uint64_t seq = ++s_live_seq;
                    const auto stamp = static_cast<uint64_t>(
                        std::chrono::steady_clock::now().time_since_epoch().count());
                    const std::filesystem::path snap_path =
                        tmp_dir / ("live_" + std::to_string(seq) + "_" + std::to_string(stamp & 0xFFFFu) + ".e");
                    const std::string snap_utf8 = core::fs_path_to_utf8(snap_path);
                    bool written = false;
                    {
                        const auto bytes = eobjparse::WriteProjectBytes(job.tdoc.raw);
                        std::ofstream ofs(snap_path, std::ios::binary | std::ios::trunc);
                        if (ofs) {
                            ofs.write(reinterpret_cast<const char*>(bytes.data()),
                                      static_cast<std::streamsize>(bytes.size()));
                            written = static_cast<bool>(ofs);
                        }
                    }
                    if (written) {
                        std::vector<std::string> args = {"check", snap_utf8};
                        if (!job.project_path.empty()) {
                            args.push_back("--source-origin");
                            args.push_back(job.project_path);
                        }
                        if (!job.toolchain.empty()) {
                            args.push_back("--toolchain");
                            args.push_back(job.toolchain);
                        }
                        args.push_back(job.check_dead_loop ? "--check-dead-loop" : "--no-check-dead-loop");
                        int32_t exit_code = -1;
                        (void)ec::platform::run_process_capture(
                            job.easycl, args, "",
                            [&](const std::string& line) { raw_lines.push_back(line); },
                            exit_code);
                    }
                    std::filesystem::remove(snap_path, ec);
                }
            }

            {
                std::lock_guard<std::mutex> lk(raw->mtx);
                if (raw->stop) break;
                auto git = raw->latest_gen.find(job.editor);
                if (git != raw->latest_gen.end() && job.gen < git->second) continue;
            }
            if (!raw->alive.load(std::memory_order_acquire) || !raw->engine) continue;

            auto* payload = new LiveCheckUiPayload();
            payload->worker = weak_w;
            payload->gen = job.gen;
            payload->editor = job.editor;
            payload->asm_id = job.asm_id;
            payload->project_path = std::move(job.project_path);
            payload->src = std::move(job.src);
            payload->commit_res = std::move(commit_res);
            payload->tdoc = std::move(job.tdoc);
            payload->raw_lines = std::move(raw_lines);
            if (!alg_engine_post_ex(raw->engine, &apply_live_check_result_on_ui, payload,
                                    &release_live_check_payload)) {
                delete payload;
            }
        }
    });
    app.live_check_worker = w;
    return w;
}

void ALG_CALL live_check_debounce_timer_cb(alg_engine, alg_timer, void* user) {
    auto* app = static_cast<IdeApp*>(user);
    if (!app || !app->live_check_worker) return;
    auto w = app->live_check_worker;
    w->debounce_timer = 0;
    if (!w->alive.load(std::memory_order_acquire)) return;
    if (!app->project_doc.loaded || app->safe_view_only || is_debug_readonly(*app)) {
        w->pending_debounce.clear();
        return;
    }

    auto pending = std::move(w->pending_debounce);
    w->pending_debounce.clear();
    if (pending.empty()) return;

    const std::string easycl = core::resolve_easycl_path();
    const std::string toolchain = easycl.empty() ? std::string{} : core::resolve_toolchain_root(easycl);
    const std::string proj_name = app->project_doc.raw.userInfo.programName.empty()
        ? "当前工程" : app->project_doc.raw.userInfo.programName;

    bool queued_any = false;
    for (const auto& [ed, gen] : pending) {
        const DocTabInfo* tab = find_doc_tab_for_editor(*app, ed);
        if (!tab || tab->kind != DocTabInfo::Kind::Code || !tab->editor) continue;
        if (!is_assembly_code_tab(*app, tab->editor)) continue;
        if (tab->asm_index < 0 ||
            static_cast<size_t>(tab->asm_index) >= app->project_doc.raw.program.assemblies.size()) {
            continue;
        }
        IdeApp::LiveCheckWorker::Job job;
        job.gen = gen;
        job.editor = ed;
        job.asm_id = app->project_doc.raw.program.assemblies[static_cast<size_t>(tab->asm_index)].id;
        job.asm_index = tab->asm_index;
        job.title = tab->title;
        job.proj_name = proj_name;
        job.project_path = app->project_doc.path_utf8;
        job.easycl = easycl;
        job.toolchain = toolchain;
        job.check_dead_loop = app->general_settings.check_dead_loop;
        job.src = export_code_editor_source_utf8(tab->editor);
        job.sdk = app->sdk_meta;
        job.tdoc = app->project_doc;

        {
            std::lock_guard<std::mutex> lk(w->mtx);
            if (w->stop) return;
            auto git = w->latest_gen.find(ed);
            if (git != w->latest_gen.end() && gen < git->second) continue;
            const bool existed = (w->queued.find(ed) != w->queued.end());
            w->queued[ed] = std::move(job);
            if (!existed) w->order.push_back(ed);
            queued_any = true;
        }
    }
    if (queued_any) w->cv.notify_one();
}

} // namespace

void stop_async_live_check(IdeApp& app) {
    auto w = std::move(app.live_check_worker);
    if (!w) return;
    w->alive.store(false, std::memory_order_release);
    if (w->debounce_timer && app.engine) {
        alg_timer_cancel(app.engine, w->debounce_timer);
        w->debounce_timer = 0;
    }
    w->pending_debounce.clear();
    {
        std::lock_guard<std::mutex> lk(w->mtx);
        w->stop = true;
        w->queued.clear();
        w->order.clear();
    }
    w->cv.notify_all();
    if (w->thread.joinable()) w->thread.join();
}

bool refresh_code_tab_compile_diagnostics(IdeApp& app, const DocTabInfo& tab) {
    if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) return false;
    if (!app.project_doc.loaded || app.safe_view_only || is_debug_readonly(app)) return false;
    if (tab.asm_index < 0 ||
        static_cast<size_t>(tab.asm_index) >= app.project_doc.raw.program.assemblies.size()) return false;
    if (!is_assembly_code_tab(app, tab.editor)) return false;

    // 交互态一律交由 180ms 防抖单后台线程执行 commit_assembly_source + easycl check，
    // UI 线程零深拷贝、零同步编译阻塞；无头自检模式保留轻量同步检查。
    if (!app.suppress_mru_persist && app.engine) {
        auto w = ensure_live_check_worker(app);
        uint64_t gen = 0;
        {
            std::lock_guard<std::mutex> lk(w->mtx);
            gen = ++w->latest_gen[tab.editor];
        }
        w->pending_debounce[tab.editor] = gen;
        if (w->debounce_timer) {
            alg_timer_cancel(app.engine, w->debounce_timer);
            w->debounce_timer = 0;
        }
        w->debounce_timer = alg_timer_start(app.engine, 180, 0, &live_check_debounce_timer_cb, &app);
        return true;
    }

    const std::string src = export_code_editor_source_utf8(tab.editor);
    eobjparse::Project temp = app.project_doc.raw;
    core::CodeCommitResult commit_res;
    (void)core::commit_assembly_source(temp, static_cast<size_t>(tab.asm_index), src, app.sdk_meta,
                                       commit_res, core::StatementPolicy::PreservePending);
    std::vector<core::BuildDiagnostic> commit_diags;
    code_ws_detail::collect_commit_diagnostics_for_tab(app, tab, src, commit_res, commit_diags);
    code_ws_detail::apply_tab_compile_diagnostics(app, tab, std::move(commit_diags));
    return true;
}

void revalidate_all_code_tabs(IdeApp& app) {
    bool any = false;
    for (const auto& tab : app.doc_list) {
        if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
        if (!is_assembly_code_tab(app, tab.editor)) continue;
        (void)revalidate_code_tab(app, tab);
        any = true;
    }
    if (any) rebuild_error_list(app);
}

} // namespace easycore_ide
