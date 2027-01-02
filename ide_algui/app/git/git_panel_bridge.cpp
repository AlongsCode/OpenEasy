#include "git/git_subsystem.hpp"
#include "ide_app.hpp"
#include "dialogs_ide.h"
#include "ide_diff_view.hpp"
#include "ide_git_panel.hpp"
#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_settings.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <string>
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
#include <shellapi.h>
#endif

namespace easycore_ide {

IdeGitPanelState::~IdeGitPanelState() {
    alive.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(mtx);
        stop = true;
        tasks.clear();
    }
    cv.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
}

namespace git {

namespace {

namespace fs = std::filesystem;

struct GitUiTask {
    std::weak_ptr<IdeGitPanelState> state;
    std::function<void(IdeGitPanelState&)> fn;
};

void ALG_CALL release_git_ui_task(void* u) {
    delete static_cast<GitUiTask*>(u);
}

void ALG_CALL run_git_ui_task(void* u) {
    auto* t = static_cast<GitUiTask*>(u);
    if (!t) return;
    auto s = t->state.lock();
    if (!s || !s->alive.load(std::memory_order_acquire) || !s->host) return;
    if (t->fn) t->fn(*s);
}

void ensure_git_worker(const std::shared_ptr<IdeGitPanelState>& st) {
    if (!st) return;
    std::lock_guard<std::mutex> lk(st->mtx);
    if (st->worker.joinable()) return;
    std::weak_ptr<IdeGitPanelState> weak_st = st;
    st->worker = std::thread([weak_st]() {
        for (;;) {
            std::function<void()> fn;
            {
                auto locked = weak_st.lock();
                if (!locked) return;
                std::unique_lock<std::mutex> lock(locked->mtx);
                locked->cv.wait(lock, [&]() { return locked->stop || !locked->tasks.empty(); });
                if (locked->stop) return;
                fn = std::move(locked->tasks.front());
                locked->tasks.pop_front();
            }
            if (fn) fn();
        }
    });
}

void reload_ide_after_working_tree_change(IdeApp& app,
                                          const std::string& repo_root,
                                          const std::string& rel_path) {
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) return;
    if (rel_path.empty()) {
        // 整库拉取/切分支后，直接静默重载当前工程
        request_open_eproject(app, app.project_doc.path_utf8, /*prompt_trust=*/false);
        return;
    }
    const fs::path abs_file = core::utf8_to_fs_path(repo_root) / core::utf8_to_fs_path(rel_path);
    const std::string low_name = [&]() {
        std::string s = core::fs_path_to_utf8(abs_file.filename());
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }();
    // 若改动的是打开中的某个 .ez 程序集，先尝试直接热重载该代码页；否则重载整个工程
    if (app.project_doc.project_format == core::ProjectFormat::EzDir &&
        low_name.ends_with(".ez") && !low_name.ends_with(".ui.ez")) {
        const std::string new_src = read_file_utf8_best_effort(abs_file);
        const std::string stem = core::fs_path_to_utf8(abs_file.stem());
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            auto& tab = app.doc_list[i];
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
            const bool match =
                (tab.title == stem) ||
                (low_name.ends_with(".cls.ez") && tab.title + ".cls" == stem) ||
                (low_name.ends_with(".win.ez") &&
                 tab.title == "窗口程序集_" + stem.substr(0, stem.size() > 4 ? stem.size() - 4 : 0));
            if (match && !new_src.empty()) {
                int32_t err_ln = 0;
                if (algui_code_editor_load_source(tab.editor, new_src.c_str(), &err_ln)) {
                    tab.dirty = true;
                    (void)sync_code_tab_to_doc(app, i, CodeSync::Changes);
                    tab.unsaved = false;
                    sync_doc_tab_dirty_ui(app, i);
                    return;
                }
            }
        }
    }
    request_open_eproject(app, app.project_doc.path_utf8, /*prompt_trust=*/false);
}

class IdeAppGitHost final : public IdeGitHost {
public:
    explicit IdeAppGitHost(IdeApp& app) noexcept : app_(app) {}

    alg_engine engine() const noexcept override { return app_.engine; }
    alg_window main_window() const noexcept override { return app_.window; }
    alg_widget dock() const noexcept override { return app_.dock; }
    alg_widget git_slot() const noexcept override { return git_panel_slot(app_); }
    bool is_light_theme() const noexcept override { return app_.light_theme; }

    void show_toast(const std::string& msg, int32_t kind) override {
        show_ide_toast(app_, msg, kind);
    }

    void log_output(GitLogLevel level, const std::string& msg) override {
        int32_t console_lv = ALG_CONSOLE_INFO;
        if (level == GitLogLevel::Warn) console_lv = ALG_CONSOLE_WARN;
        else if (level == GitLogLevel::Error) console_lv = ALG_CONSOLE_ERROR;
        log_out(app_, console_lv, msg);
    }

    void sync_status_and_title() override {
        easycore_ide::sync_status_and_title(app_, nullptr);
    }

    alg_widget prepare_context_menu() override {
        return easycore_ide::prepare_context_menu(app_);
    }

    void add_context_menu_item(int32_t parent_id,
                               const char* label,
                               const char* shortcut,
                               int32_t flags,
                               std::function<void()> action) override {
        (void)ctx_menu_add(app_, parent_id, label, shortcut, flags, std::move(action));
    }

    void open_confirm_dialog(const char* title,
                             const std::string& message,
                             std::function<void()> on_confirm) override {
        open_ide_message_dialog(
            app_, title, title, message.c_str(), nullptr,
            ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
            [cb = std::move(on_confirm)](int32_t btn, bool) {
                if (btn == ALG_MDLG_BUTTON_YES && cb) cb();
            },
            true);
    }

    void open_text_input_dialog(const char* title,
                                const char* prompt,
                                const char* initial_value,
                                std::function<void(const std::string&)> on_accept) override {
        (void)open_ide_text_input_dialog(app_, title, prompt, initial_value, std::move(on_accept));
    }

    std::unique_ptr<DialogSession> open_inline_dialog(
        const char* title,
        int32_t width,
        int32_t height,
        bool resizable,
        const char* layout_json,
        std::function<void(DialogSession&)> on_setup,
        std::function<void(DialogSession&, const char*, const char*)> on_command,
        bool show) override {
        return open_inline_decl_dialog(
            app_, title, width, height, resizable, layout_json,
            std::move(on_setup), std::move(on_command), show);
    }

    std::string default_clone_dir_utf8() const override {
        return resolve_ide_file_dialog_dir(app_, ALGUI_FILE_DLG_OPEN);
    }

    bool pick_folder(const char* title, std::string& out_dir_utf8) override {
        return pick_native_folder(app_, title, out_dir_utf8);
    }

    bool has_loaded_project() const noexcept override { return app_.project_doc.loaded; }
    std::string project_path_utf8() const override { return app_.project_doc.path_utf8; }
    std::string active_project_workdir_utf8() const override {
        return core::resolve_project_git_workdir(app_.project_doc.path_utf8);
    }
    std::string project_program_name_utf8() const override {
        return app_.project_doc.raw.userInfo.programName;
    }
    bool is_legacy_binary_project() const noexcept override {
        return app_.project_doc.loaded &&
               !app_.project_doc.path_utf8.empty() &&
               app_.project_doc.project_format != core::ProjectFormat::EzDir;
    }

    void open_diff_tab(DiffTabRequest req) override {
        open_or_update_diff_tab(app_, std::move(req));
    }

    void reload_after_working_tree_change(const std::string& repo_root,
                                          const std::string& rel_path) override {
        reload_ide_after_working_tree_change(app_, repo_root, rel_path);
    }

    void open_project(const std::string& path_utf8, bool prompt_trust) override {
        request_open_eproject(app_, path_utf8, prompt_trust);
    }

    void request_export_ez_project() override {
        request_export_ez_project_dialog(app_);
    }

    bool launch_toolchain_manager(const char* section) override {
        return easycore_ide::launch_toolchain_manager(app_, section);
    }

    bool request_ai_commit_message(
        const std::vector<core::GitFileStatus>& files,
        std::function<void(bool ok, const std::string& text_or_error)> on_complete) override {
        if (files.empty()) return false;
        const auto ai_cfg = core::load_ide_ai_settings();
        if (ai_cfg.api_key.empty() || ai_cfg.model.empty()) {
            show_ide_toast(app_, "请先在右侧 AI 助手中配置模型与 API Key", 2);
            return false;
        }
        auto shared_st = app_.git_panel;
        if (!shared_st) return false;

        std::string summary =
            "请为以下易语言工程的 Git 改动生成一条简洁清晰的中文提交说明（单行，不超过 40 字，不要加引号或前缀解释）：\n";
        const size_t lim = std::min<size_t>(files.size(), 25);
        for (size_t i = 0; i < lim; ++i) {
            summary += "- [" + files[i].badge() + "] " + files[i].path + "\n";
        }
        enqueue_git_bg(shared_st, [shared_st, ai_cfg, summary, cb = std::move(on_complete)]() mutable {
            core::AiCompletionRequest req;
            req.settings = ai_cfg;
            req.stream = false;
            req.max_tokens = 128;
            core::AiChatMessage sys_msg;
            sys_msg.role = core::AiMessageRole::System;
            sys_msg.content = "你是严谨的软件工程助手，只输出一行简短中文 Git commit message。";
            core::AiChatMessage usr_msg;
            usr_msg.role = core::AiMessageRole::User;
            usr_msg.content = summary;
            req.messages = {std::move(sys_msg), std::move(usr_msg)};
            const auto resp = core::stream_ai_completion(req);
            post_to_ui(shared_st, [resp, cb = std::move(cb)](IdeGitPanelState&) {
                if (!cb) return;
                if (!resp.ok || resp.text.empty()) {
                    cb(false, resp.error);
                    return;
                }
                std::string msg = resp.text;
                while (!msg.empty() &&
                       (msg.front() == ' ' || msg.front() == '\n' || msg.front() == '\r')) {
                    msg.erase(msg.begin());
                }
                while (!msg.empty() &&
                       (msg.back() == ' ' || msg.back() == '\n' || msg.back() == '\r')) {
                    msg.pop_back();
                }
                cb(!msg.empty(), msg.empty() ? resp.error : msg);
            });
        });
        return true;
    }

    std::shared_ptr<IdeGitPanelState> git_state() const noexcept override {
        return app_.git_panel;
    }

private:
    IdeApp& app_;
};

} // namespace

std::unique_ptr<IdeGitHost> create_ide_app_git_host(IdeApp& app) {
    return std::make_unique<IdeAppGitHost>(app);
}

void post_to_ui(const std::shared_ptr<IdeGitPanelState>& st,
                std::function<void(IdeGitPanelState&)> fn) {
    if (!st || !st->engine || !st->alive.load(std::memory_order_acquire)) return;
    auto* task = new GitUiTask{st, std::move(fn)};
    if (!alg_engine_post_ex(st->engine, &run_git_ui_task, task, &release_git_ui_task)) {
        delete task;
    }
}

void enqueue_git_bg(const std::shared_ptr<IdeGitPanelState>& st, std::function<void()> fn) {
    if (!st || !st->alive.load(std::memory_order_acquire)) return;
    ensure_git_worker(st);
    {
        std::lock_guard<std::mutex> lk(st->mtx);
        if (st->stop) return;
        st->tasks.push_back(std::move(fn));
    }
    st->cv.notify_one();
}

void trigger_git_refresh(IdeGitHost& host, bool reload_commits, bool fetch_remote) {
    auto st = host.git_state();
    if (!st || !st->alive.load(std::memory_order_acquire)) return;
    const std::string wd = host.active_project_workdir_utf8();
    st->cached_workdir = wd;
    st->accounts = core::load_git_accounts();
    const core::GitAccountStore accts = st->accounts;

    enqueue_git_bg(st, [st, wd, reload_commits, fetch_remote, accts]() {
        core::GitRepoStatus res = core::git_query_status(wd);
        if (fetch_remote && res.is_repo && !res.remotes.empty()) {
            const auto& rm = res.remotes.front();
            const auto cred = core::resolve_git_credential_for_url(accts, rm.fetch_url);
            (void)core::git_fetch(res.repo_root, rm.name, cred);
            res = core::git_query_status(wd);
        }
        std::vector<core::GitBranchInfo> branches;
        std::vector<core::GitCommitInfo> commits;
        if (res.is_repo) {
            branches = core::git_list_branches(res.repo_root);
            if (reload_commits && res.has_commits) {
                commits = core::git_list_commits(res.repo_root, 80);
            }
        }
        post_to_ui(st, [res = std::move(res), branches = std::move(branches),
                        commits = std::move(commits), reload_commits](IdeGitPanelState& s) mutable {
            s.status = std::move(res);
            s.branches = std::move(branches);
            if (reload_commits || !s.status.is_repo || !s.status.has_commits) {
                s.commits = std::move(commits);
            }
            s.busy = false;
            s.busy_text.clear();
            sync_panel_ui(s);
        });
    });
}

void shutdown_subsystem(std::shared_ptr<IdeGitPanelState> st) {
    if (!st) return;
    st->alive.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(st->mtx);
        st->stop = true;
        st->tasks.clear();
    }
    st->cv.notify_all();
    if (st->worker.joinable()) {
        st->worker.join();
    }
    st->host.reset();
}

void open_url_in_browser(const char* url) {
    if (!url || !url[0]) return;
#ifdef _WIN32
    const std::wstring wurl = core::utf8_to_fs_path(url).wstring();
    ::ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    (void)url;
#endif
}

std::string read_file_utf8_best_effort(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return {};
    return std::string((std::istreambuf_iterator<char>(ifs)), {});
}

bool write_file_utf8_atomic(const std::filesystem::path& p, const std::string& content) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(ofs);
}

} // namespace git

} // namespace easycore_ide
