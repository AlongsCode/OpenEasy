#pragma once

#include "git/git_host.hpp"
#include "ide_core/ide_git_hosting.hpp"
#include "ide_core/ide_git_service.hpp"

#include <algui/algui.hpp>
#include <algui/algui_extras.hpp>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace easycore_ide {

struct DialogSession;
struct IdeApp;

// Declared in ide_code_workspace.cpp; independent of IdeApp.
alg_item_model make_string_vec_model(std::vector<std::string>* vec);

/// Complete state for the Git version-control panel subsystem.
/// Owned opaquely by `IdeApp` via `std::shared_ptr<IdeGitPanelState>` so
/// `ide_app.hpp` does not pull in Git UI headers or widget fields.
struct IdeGitPanelState {
    std::unique_ptr<git::IdeGitHost>  host;
    alg_engine                        engine = 0;
    alg_widget                        slot = 0;
    std::atomic<bool>                 alive{true};
    std::mutex                        mtx;
    std::condition_variable           cv;
    std::deque<std::function<void()>> tasks;
    bool                              stop = false;
    std::thread                       worker;

    // 数据快照（仅 UI 线程读写）
    core::GitAccountStore             accounts;
    core::GitRepoStatus               status;
    std::vector<core::GitBranchInfo>  branches;
    std::vector<std::string>          branch_labels;
    std::vector<core::GitCommitInfo>  commits;
    std::vector<core::GitCommitFile>  selected_commit_files;
    std::string                       selected_commit_hash;
    int32_t                           active_subtab = 0; // 0=更改, 1=历史, 2=远程
    bool                              busy = false;
    bool                              branch_syncing = false;
    std::string                       busy_text;
    std::string                       cached_workdir;

    // 面板控件句柄
    alg_widget root = 0;
    alg_widget banner_nogit = 0;
    alg_widget lbl_nogit = 0;
    alg_widget btn_install_git = 0;
    alg_widget btn_dl_git = 0;
    alg_widget btn_retry_git = 0;

    alg_widget banner_legacy_e = 0;
    alg_widget lbl_legacy_e = 0;
    alg_widget btn_convert_easy = 0;

    alg_widget card_norepo = 0;
    alg_widget lbl_norepo = 0;
    alg_widget btn_init_repo = 0;
    alg_widget btn_norepo_publish = 0;
    alg_widget btn_norepo_clone = 0;
    alg_widget btn_norepo_accounts = 0;

    alg_widget repo_area = 0;
    alg_widget row_branch = 0;
    alg_widget cb_branch = 0;
    alg_widget btn_new_branch = 0;
    alg_widget btn_refresh = 0;
    alg_widget btn_accounts = 0;

    alg_widget row_sync = 0;
    alg_widget btn_pull = 0;
    alg_widget btn_push = 0;
    alg_widget btn_sync = 0;
    alg_widget btn_dual_push = 0;

    alg_widget row_publish = 0;
    alg_widget btn_publish = 0;
    alg_widget btn_submit_pkg = 0;

    alg_widget banner_conflict = 0;
    alg_widget lbl_conflict = 0;
    alg_widget btn_conf_ours_all = 0;
    alg_widget btn_conf_theirs_all = 0;
    alg_widget btn_conf_abort = 0;

    alg_widget row_tabs = 0;
    alg_widget btn_tab_changes = 0;
    alg_widget btn_tab_history = 0;
    alg_widget btn_tab_remotes = 0;

    // 子页 0：更改
    alg_widget view_changes = 0;
    alg_widget ed_commit_msg = 0;
    alg_widget btn_commit = 0;
    alg_widget btn_ai_msg = 0;
    alg_widget btn_stage_all = 0;
    alg_widget btn_unstage_all = 0;
    alg_widget btn_diff_sel = 0;
    alg_widget btn_discard_sel = 0;
    alg_widget lv_changes = 0;

    // 子页 1：历史
    alg_widget view_history = 0;
    alg_widget lv_commits = 0;
    alg_widget lv_commit_files = 0;
    alg_widget btn_hist_diff = 0;
    alg_widget btn_hist_restore = 0;

    // 子页 2：远程
    alg_widget view_remotes = 0;
    alg_widget lv_remotes = 0;
    alg_widget btn_rem_add = 0;
    alg_widget btn_rem_publish = 0;
    alg_widget btn_rem_push = 0;
    alg_widget btn_rem_dual = 0;
    alg_widget btn_rem_del = 0;

    alg_widget lbl_footer = 0;

    ~IdeGitPanelState();
};

namespace git {

inline constexpr alg_rect kZeroRect{0.0f, 0.0f, 0.0f, 0.0f};

// ---- Bridge, async worker, and utility helpers (implemented in git_panel_bridge.cpp) ----
std::unique_ptr<IdeGitHost> create_ide_app_git_host(IdeApp& app);
void post_to_ui(const std::shared_ptr<IdeGitPanelState>& st,
                std::function<void(IdeGitPanelState&)> fn);
void enqueue_git_bg(const std::shared_ptr<IdeGitPanelState>& st,
                    std::function<void()> fn);
void trigger_git_refresh(IdeGitHost& host, bool reload_commits, bool fetch_remote = false);
void shutdown_subsystem(std::shared_ptr<IdeGitPanelState> st);

void open_url_in_browser(const char* url);
std::string read_file_utf8_best_effort(const std::filesystem::path& p);
bool write_file_utf8_atomic(const std::filesystem::path& p, const std::string& content);

// ---- Panel UI, status, commit, branch, sync, and conflict UI (implemented in git_panel_ui.cpp) ----
void set_git_busy(IdeGitPanelState& st, bool on, const std::string& msg = {});
void sync_panel_ui(IdeGitPanelState& st);
void mount_panel_ui(IdeGitHost& host);
void show_panel_ui(IdeGitHost& host);
void refresh_panel_theme(IdeGitHost& host);
std::string format_statusbar_summary(const IdeGitPanelState& st);

// ---- Cloud account, publish, clone, and package registry PR dialogs (implemented in git_cloud_dialogs.cpp) ----
std::unique_ptr<DialogSession> open_accounts_dialog_ui(IdeGitHost& host, bool show);
std::unique_ptr<DialogSession> open_publish_dialog_ui(IdeGitHost& host, bool show);
std::unique_ptr<DialogSession> open_clone_dialog_ui(IdeGitHost& host, bool show);
std::unique_ptr<DialogSession> open_submit_pkg_dialog_ui(IdeGitHost& host, bool show);

} // namespace git

} // namespace easycore_ide
