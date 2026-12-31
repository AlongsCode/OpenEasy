#include "ide_git_panel.hpp"

#include "ide_app.hpp"
#include "ide_diff_view.hpp"
#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_git_hosting.hpp"
#include "ide_core/ide_git_service.hpp"
#include "ide_core/ide_settings.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#endif

namespace easycore_ide {

namespace fs = std::filesystem;

struct IdeGitPanelState {
    IdeApp*                       app = nullptr;
    alg_engine                    engine = 0;
    std::atomic<bool>             alive{true};
    std::mutex                    mtx;
    std::condition_variable       cv;
    std::deque<std::function<void()>> tasks;
    bool                          stop = false;
    std::thread                   worker;

    // 数据快照（仅 UI 线程读写）
    core::GitAccountStore         accounts;
    core::GitRepoStatus           status;
    std::vector<core::GitBranchInfo> branches;
    std::vector<std::string>      branch_labels;
    std::vector<core::GitCommitInfo> commits;
    std::vector<core::GitCommitFile> selected_commit_files;
    std::string                   selected_commit_hash;
    int32_t                       active_subtab = 0; // 0=更改, 1=历史, 2=远程
    bool                          busy = false;
    bool                          branch_syncing = false;
    std::string                   busy_text;
    std::string                   cached_workdir;

    // 面板控件句柄
    alg_widget root = 0;
    alg_widget banner_nogit = 0;
    alg_widget lbl_nogit = 0;
    alg_widget btn_install_git = 0;
    alg_widget btn_dl_git = 0;
    alg_widget btn_retry_git = 0;

    alg_widget banner_legacy_e = 0;
    alg_widget lbl_legacy_e = 0;
    alg_widget btn_convert_e26 = 0;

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
};

namespace {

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
    if (!s || !s->alive.load(std::memory_order_acquire) || !s->app) return;
    if (t->fn) t->fn(*s);
}

void post_to_ui(const std::shared_ptr<IdeGitPanelState>& st,
                std::function<void(IdeGitPanelState&)> fn) {
    if (!st || !st->engine || !st->alive.load(std::memory_order_acquire)) return;
    auto* task = new GitUiTask{st, std::move(fn)};
    if (!alg_engine_post_ex(st->engine, &run_git_ui_task, task, &release_git_ui_task)) {
        delete task;
    }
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
                std::unique_lock<std::mutex> lk(locked->mtx);
                locked->cv.wait(lk, [&]() { return locked->stop || !locked->tasks.empty(); });
                if (locked->stop) return;
                fn = std::move(locked->tasks.front());
                locked->tasks.pop_front();
            }
            if (fn) fn();
        }
    });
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

void open_url_in_browser(const char* url) {
    if (!url || !url[0]) return;
#ifdef _WIN32
    const std::wstring wurl = core::utf8_to_fs_path(url).wstring();
    ::ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
}

std::string read_file_utf8_best_effort(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return {};
    return std::string((std::istreambuf_iterator<char>(ifs)), {});
}

bool write_file_utf8_atomic(const fs::path& p, const std::string& content) {
    std::error_code ec;
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
    return static_cast<bool>(ofs);
}

void style_git_btn(alg_widget btn, bool lt, bool primary = false, bool active = false, bool danger = false) {
    if (!btn) return;
    alg_color bg, hbg, pbg, fg, bd;
    if (primary) {
        bg  = lt ? alg_color{104, 88, 224, 255} : alg_color{124, 108, 236, 255};
        hbg = lt ? alg_color{90, 74, 212, 255}  : alg_color{140, 126, 246, 255};
        pbg = lt ? alg_color{76, 60, 196, 255}  : alg_color{108, 92, 218, 255};
        fg  = alg_color{255, 255, 255, 255};
        bd  = alg_color{0, 0, 0, 0};
    } else if (active) {
        bg  = lt ? alg_color{104, 88, 224, 30}  : alg_color{145, 132, 238, 56};
        hbg = lt ? alg_color{104, 88, 224, 46}  : alg_color{145, 132, 238, 76};
        pbg = lt ? alg_color{104, 88, 224, 62}  : alg_color{145, 132, 238, 96};
        fg  = lt ? alg_color{76, 58, 198, 255}  : alg_color{236, 232, 255, 255};
        bd  = lt ? alg_color{104, 88, 224, 180} : alg_color{160, 148, 248, 200};
    } else if (danger) {
        bg  = lt ? alg_color{252, 236, 238, 255} : alg_color{76, 36, 44, 255};
        hbg = lt ? alg_color{248, 218, 222, 255} : alg_color{100, 44, 54, 255};
        pbg = lt ? alg_color{240, 196, 204, 255} : alg_color{118, 50, 62, 255};
        fg  = lt ? alg_color{176, 36, 52, 255}   : alg_color{255, 180, 190, 255};
        bd  = lt ? alg_color{236, 186, 194, 255} : alg_color{124, 58, 68, 255};
    } else {
        bg  = lt ? alg_color{244, 246, 251, 255} : alg_color{46, 48, 56, 255};
        hbg = lt ? alg_color{232, 235, 245, 255} : alg_color{58, 60, 72, 255};
        pbg = lt ? alg_color{218, 222, 236, 255} : alg_color{70, 72, 86, 255};
        fg  = lt ? alg_color{34, 38, 52, 255}    : alg_color{226, 230, 242, 255};
        bd  = lt ? alg_color{204, 208, 222, 255} : alg_color{72, 74, 88, 255};
    }
    const alg_color dbg = lt ? alg_color{236, 238, 244, 255} : alg_color{38, 40, 48, 255};
    const alg_color dfg = lt ? alg_color{158, 164, 180, 255} : alg_color{106, 110, 126, 255};
    const alg_color dbd = lt ? alg_color{218, 222, 232, 255} : alg_color{54, 56, 66, 255};
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, bg, ALG_STATE_NORMAL);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, hbg, ALG_STATE_HOVER);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, pbg, ALG_STATE_PRESSED);
    alg_widget_set_style_color(btn, ALG_STYLE_BACKGROUND, dbg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_TEXT_COLOR, fg);
    alg_widget_set_style_color(btn, ALG_STYLE_TEXT_COLOR, dfg, ALG_STATE_DISABLED);
    alg_widget_set_style_color_all(btn, ALG_STYLE_BORDER_COLOR, bd);
    alg_widget_set_style_color(btn, ALG_STYLE_BORDER_COLOR, dbd, ALG_STATE_DISABLED);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, primary ? 0.0f : 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STATE_DISABLED);
    alg_widget_set_style_number(btn, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_X, 6.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(btn, ALG_STYLE_PADDING_Y, 0.0f, ALG_STYLE_ANY_STATE);
}

void style_git_edit(alg_widget ed, bool lt) {
    if (!ed) return;
    alg_widget_set_style_color_all(ed, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{26, 27, 32, 255});
    alg_widget_set_style_color_all(ed, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{28, 30, 40, 255} : alg_color{236, 238, 246, 255});
    alg_widget_set_style_color_all(ed, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{204, 208, 222, 255} : alg_color{70, 72, 86, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_PLACEHOLDER_COLOR,
                                   lt ? alg_color{142, 146, 162, 255} : alg_color{128, 132, 148, 255});
    alg_widget_set_style_color_all(ed, ALGUI_STYLE_CARET_COLOR,
                                   lt ? alg_color{30, 32, 42, 255} : alg_color{240, 242, 248, 255});
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(ed, ALG_STYLE_BORDER_RADIUS, 4.0f, ALG_STYLE_ANY_STATE);
}

void style_git_listview(alg_widget lv, bool lt) {
    if (!lv) return;
    alg_widget_set_style_color_all(lv, ALG_STYLE_BACKGROUND,
                                   lt ? alg_color{255, 255, 255, 255} : alg_color{28, 29, 34, 255});
    alg_widget_set_style_color_all(lv, ALG_STYLE_TEXT_COLOR,
                                   lt ? alg_color{32, 36, 48, 255} : alg_color{226, 230, 242, 255});
    alg_widget_set_style_color_all(lv, ALG_STYLE_BORDER_COLOR,
                                   lt ? alg_color{214, 218, 230, 255} : alg_color{56, 58, 70, 255});
    alg_widget_set_style_number(lv, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
}

void open_ide_confirm_dialog(IdeApp& app, const char* title, const std::string& message,
                             const char*, const char*, std::function<void()> on_confirm) {
    open_ide_message_dialog(
        app, title, title, message.c_str(), nullptr,
        ALG_MDLG_BUTTON_YES | ALG_MDLG_BUTTON_NO, nullptr,
        [cb = std::move(on_confirm)](int32_t btn, bool) {
            if (btn == ALG_MDLG_BUTTON_YES && cb) cb();
        },
        true);
}

void sync_git_panel_ui(IdeGitPanelState& st);

void reload_ide_after_working_tree_change(IdeApp& app, const std::string& repo_root,
                                          const std::string& rel_path) {
    if (!app.project_doc.loaded || app.project_doc.path_utf8.empty()) return;
    if (rel_path.empty()) {
        // 整库拉取/切分支后，直接无感重载当前工程
        request_open_eproject(app, app.project_doc.path_utf8, /*prompt_trust=*/false);
        return;
    }
    const fs::path abs_file = core::utf8_to_fs_path(repo_root) / core::utf8_to_fs_path(rel_path);
    const std::string low_name = [&]() {
        std::string s = core::fs_path_to_utf8(abs_file.filename());
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }();
    // 若改动的是打开中的某个 .ez 程序集，先尝试无缝热重载该代码页；否则直接重载整个工程
    if (app.project_doc.project_format == core::ProjectFormat::EzDir && low_name.ends_with(".ez") &&
        !low_name.ends_with(".ui.ez")) {
        const std::string new_src = read_file_utf8_best_effort(abs_file);
        const std::string stem = core::fs_path_to_utf8(abs_file.stem());
        for (size_t i = 0; i < app.doc_list.size(); ++i) {
            auto& tab = app.doc_list[i];
            if (tab.kind != DocTabInfo::Kind::Code || !tab.editor) continue;
            const bool match =
                (tab.title == stem) ||
                (low_name.ends_with(".cls.ez") && tab.title + ".cls" == stem) ||
                (low_name.ends_with(".win.ez") && tab.title == "窗口程序集_" + stem.substr(0, stem.size() > 4 ? stem.size() - 4 : 0));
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

void open_git_working_diff_for_file(IdeGitPanelState& st, const core::GitFileStatus& f) {
    if (!st.app || !st.status.is_repo) return;
    const std::string repo = st.status.repo_root;
    const std::string rel = f.path;
    const bool untracked = f.untracked;
    const bool conflicted = f.conflicted;
    const bool staged_only = f.staged && !f.unstaged;
    const bool has_commits = st.status.has_commits;
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, repo, rel, untracked, conflicted, staged_only, has_commits]() {
        std::string left_text;
        std::string right_text;
        std::string left_lbl = "HEAD (上次提交)";
        std::string right_lbl = "工作区 (当前修改)";
        if (conflicted) {
            std::string base_text;
            (void)core::git_read_conflict_versions(repo, rel, base_text, right_text, left_text);
            if (right_text.empty()) {
                right_text = read_file_utf8_best_effort(core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
            }
            left_lbl = "远程传入 (Theirs · :3)";
            right_lbl = "本地当前 (Ours · :2，右侧修改将自动标记已解决)";
        } else if (untracked) {
            left_lbl = "(新文件 · 未跟踪)";
            right_text = read_file_utf8_best_effort(core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
        } else if (staged_only) {
            if (has_commits) (void)core::git_show_file_at_ref(repo, "HEAD", rel, left_text);
            else left_lbl = "(初始提交前)";
            (void)core::git_show_file_at_ref(repo, ":0", rel, right_text);
            right_lbl = "暂存区 (Staged)";
        } else {
            if (has_commits) (void)core::git_show_file_at_ref(repo, "HEAD", rel, left_text);
            else left_lbl = "(初始提交前)";
            right_text = read_file_utf8_best_effort(core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
        }

        post_to_ui(shared_st, [repo, rel, untracked, conflicted, staged_only, left_lbl, right_lbl,
                               left_text = std::move(left_text),
                               right_text = std::move(right_text)](IdeGitPanelState& s) mutable {
            if (!s.app) return;
            IdeApp& app = *s.app;
            DiffTabRequest req;
            req.key = (conflicted ? "diff:git:conflict:" : "diff:git:wt:") + rel;
            req.tab_title = (conflicted ? "冲突: " : "差异: ") + core::fs_path_to_utf8(core::utf8_to_fs_path(rel).filename());
            req.left_label = left_lbl + "  ·  " + rel;
            req.right_label = right_lbl + "  ·  " + rel;
            req.left_text = std::move(left_text);
            req.right_text = std::move(right_text);
            req.side_by_side = true;

            if (conflicted) {
                req.on_apply_right_text = [&app, repo, rel](const std::string& next_utf8) -> bool {
                    const fs::path abs_p = core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel);
                    if (!write_file_utf8_atomic(abs_p, next_utf8)) {
                        show_ide_toast(app, "写回解决后的文件失败", 3);
                        return false;
                    }
                    (void)core::git_stage_file(repo, rel);
                    reload_ide_after_working_tree_change(app, repo, rel);
                    refresh_git_panel_status(app, false);
                    show_ide_toast(app, "已应用冲突块并标记为已解决");
                    return true;
                };
                req.on_revert_whole_file = [&app, repo, rel]() {
                    open_ide_confirm_dialog(
                        app, "采用远程传入版本 (Theirs)",
                        "确定整文件采用远程传入版本来覆盖「" + rel + "」并标记冲突已解决吗？",
                        "采用远程", "取消",
                        [&app, repo, rel]() {
                            auto gp = app.git_panel;
                            enqueue_git_bg(gp, [gp, repo, rel]() {
                                const auto r = core::git_resolve_conflict_side(repo, rel, true);
                                post_to_ui(gp, [r, repo, rel](IdeGitPanelState& s2) {
                                    if (!s2.app) return;
                                    show_ide_toast(*s2.app, r.summary.c_str(), r.ok ? 1 : 3);
                                    if (r.ok) {
                                        reload_ide_after_working_tree_change(*s2.app, repo, rel);
                                        refresh_git_panel_status(*s2.app, false);
                                    }
                                });
                            });
                        });
                };
            } else if (!staged_only && !untracked) {
                req.on_apply_right_text = [&app, repo, rel](const std::string& next_utf8) -> bool {
                    const fs::path abs_p = core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel);
                    if (!write_file_utf8_atomic(abs_p, next_utf8)) {
                        show_ide_toast(app, "写回文件失败", 3);
                        return false;
                    }
                    reload_ide_after_working_tree_change(app, repo, rel);
                    refresh_git_panel_status(app, false);
                    show_ide_toast(app, "已撤回当前差异块");
                    return true;
                };
                req.on_revert_whole_file = [&app, repo, rel]() {
                    open_ide_confirm_dialog(
                        app, "确认还原整个文件",
                        "确定要将「" + rel + "」的所有修改回滚到 HEAD 版本吗？未提交改动将丢失。",
                        "还原", "取消",
                        [&app, repo, rel]() {
                            auto gp = app.git_panel;
                            enqueue_git_bg(gp, [gp, repo, rel]() {
                                const auto r = core::git_discard_file(repo, rel, false);
                                post_to_ui(gp, [r, repo, rel](IdeGitPanelState& s2) {
                                    if (!s2.app) return;
                                    show_ide_toast(*s2.app, r.summary.c_str(), r.ok ? 1 : 3);
                                    if (r.ok) {
                                        reload_ide_after_working_tree_change(*s2.app, repo, rel);
                                        refresh_git_panel_status(*s2.app, false);
                                    }
                                });
                            });
                        });
                };
            }
            open_or_update_diff_tab(app, std::move(req));
        });
    });
}

void open_git_commit_file_diff(IdeGitPanelState& st, const std::string& commit_hash,
                               const core::GitCommitFile& cf) {
    if (!st.app || !st.status.is_repo || commit_hash.empty()) return;
    const std::string repo = st.status.repo_root;
    const std::string rel = cf.path;
    const std::string orig = cf.orig_path.empty() ? cf.path : cf.orig_path;
    const std::string short_h = commit_hash.substr(0, std::min<size_t>(7, commit_hash.size()));
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, repo, commit_hash, short_h, rel, orig, st_ch = cf.status]() {
        std::string left_text;
        std::string right_text;
        if (st_ch != 'A') {
            (void)core::git_show_file_at_ref(repo, commit_hash + "^", orig, left_text);
        }
        if (st_ch != 'D') {
            (void)core::git_show_file_at_ref(repo, commit_hash, rel, right_text);
        }
        post_to_ui(shared_st, [short_h, rel, left_text = std::move(left_text),
                               right_text = std::move(right_text)](IdeGitPanelState& s) mutable {
            if (!s.app) return;
            DiffTabRequest req;
            req.key = "diff:git:commit:" + short_h + ":" + rel;
            req.tab_title = "提交 " + short_h + ": " + core::fs_path_to_utf8(core::utf8_to_fs_path(rel).filename());
            req.left_label = short_h + "^ (提交前)  ·  " + rel;
            req.right_label = short_h + " (本次提交)  ·  " + rel;
            req.left_text = std::move(left_text);
            req.right_text = std::move(right_text);
            req.side_by_side = true;
            open_or_update_diff_tab(*s.app, std::move(req));
        });
    });
}

void set_git_busy(IdeGitPanelState& st, bool on, const std::string& msg = {}) {
    st.busy = on;
    st.busy_text = msg;
    if (st.lbl_footer) {
        if (on && !msg.empty()) {
            alg_widget_set_text(st.lbl_footer, msg.c_str());
        } else if (st.status.is_repo) {
            std::string s = "分支: " + st.status.branch;
            if (st.status.ahead > 0 || st.status.behind > 0) {
                s += "  ↑" + std::to_string(st.status.ahead) + " ↓" + std::to_string(st.status.behind);
            }
            if (!st.status.remotes.empty()) {
                s += "  ·  " + std::to_string(st.status.remotes.size()) + " 个远程";
            }
            alg_widget_set_text(st.lbl_footer, s.c_str());
        } else if (!st.status.git_available) {
            alg_widget_set_text(st.lbl_footer, "未检测到 Git，请通过环境配置安装便携版 MinGit");
        } else {
            alg_widget_set_text(st.lbl_footer, "当前工程尚未初始化 Git 仓库");
        }
    }
}

void sync_git_panel_ui(IdeGitPanelState& st) {
    if (!st.root || !st.app) return;
    const bool lt = st.app->light_theme;
    const bool has_git = st.status.git_available;
    const bool is_repo = has_git && st.status.is_repo;
    const bool is_legacy_e = st.app->project_doc.loaded &&
                             !st.app->project_doc.path_utf8.empty() &&
                             st.app->project_doc.project_format != core::ProjectFormat::EzDir;

    if (st.banner_nogit) alg_widget_set_visible(st.banner_nogit, has_git ? 0 : 1);
    if (st.banner_legacy_e) alg_widget_set_visible(st.banner_legacy_e, is_legacy_e ? 1 : 0);
    if (st.card_norepo) alg_widget_set_visible(st.card_norepo, (has_git && !is_repo) ? 1 : 0);
    if (st.repo_area) alg_widget_set_visible(st.repo_area, is_repo ? 1 : 0);

    if (is_repo) {
        // 分支下拉框
        st.branch_syncing = true;
        st.branch_labels.clear();
        int32_t cur_sel = 0;
        for (size_t i = 0; i < st.branches.size(); ++i) {
            st.branch_labels.push_back(st.branches[i].name);
            if (st.branches[i].is_current) cur_sel = static_cast<int32_t>(i);
        }
        if (st.branch_labels.empty()) {
            st.branch_labels.push_back(st.status.branch.empty() ? "main" : st.status.branch);
        }
        if (st.cb_branch) {
            const alg_item_model bm = make_string_vec_model(&st.branch_labels);
            algui_combo_box_set_model(st.cb_branch, &bm);
            algui_combo_box_set_selected(st.cb_branch, cur_sel);
        }
        st.branch_syncing = false;

        // 同步按钮文案与可见性
        if (st.btn_pull) {
            std::string lbl = "拉取";
            if (st.status.behind > 0) lbl += " ↓" + std::to_string(st.status.behind);
            alg_widget_set_text(st.btn_pull, lbl.c_str());
            alg_widget_set_enabled(st.btn_pull, st.status.remotes.empty() ? 0 : 1);
        }
        if (st.btn_push) {
            std::string lbl = "推送";
            if (st.status.ahead > 0) lbl += " ↑" + std::to_string(st.status.ahead);
            alg_widget_set_text(st.btn_push, lbl.c_str());
            alg_widget_set_enabled(st.btn_push, st.status.remotes.empty() ? 0 : 1);
        }
        if (st.btn_sync) {
            std::string lbl = "同步";
            if (st.status.ahead > 0 || st.status.behind > 0) {
                lbl += " ↑" + std::to_string(st.status.ahead) + "↓" + std::to_string(st.status.behind);
            }
            alg_widget_set_text(st.btn_sync, lbl.c_str());
            alg_widget_set_enabled(st.btn_sync, st.status.remotes.empty() ? 0 : 1);
        }
        if (st.btn_dual_push) {
            alg_widget_set_visible(st.btn_dual_push, st.status.remotes.size() >= 2 ? 1 : 0);
        }

        // 合并冲突处理条
        const bool in_conflict = (st.status.conflict_count > 0 || st.status.merge_in_progress || st.status.rebase_in_progress);
        if (st.banner_conflict) alg_widget_set_visible(st.banner_conflict, in_conflict ? 1 : 0);
        if (st.lbl_conflict && in_conflict) {
            std::string ct;
            if (st.status.conflict_count > 0) {
                ct = "存在 " + std::to_string(st.status.conflict_count) + " 个合并冲突：双击对比或右键选保留方";
            } else if (st.status.rebase_in_progress) {
                ct = "变基进行中：冲突已清空，可继续或中止";
            } else {
                ct = "合并冲突已全部解决：请填写说明后点击「提交」完成合并";
            }
            alg_widget_set_text(st.lbl_conflict, ct.c_str());
        }

        // 子页签切换
        if (st.btn_tab_changes) {
            const std::string t = "更改 (" + std::to_string(st.status.files.size()) + ")";
            alg_widget_set_text(st.btn_tab_changes, t.c_str());
        }
        if (st.view_changes) alg_widget_set_visible(st.view_changes, st.active_subtab == 0 ? 1 : 0);
        if (st.view_history) alg_widget_set_visible(st.view_history, st.active_subtab == 1 ? 1 : 0);
        if (st.view_remotes) alg_widget_set_visible(st.view_remotes, st.active_subtab == 2 ? 1 : 0);

        style_git_btn(st.btn_tab_changes, lt, false, st.active_subtab == 0);
        style_git_btn(st.btn_tab_history, lt, false, st.active_subtab == 1);
        style_git_btn(st.btn_tab_remotes, lt, false, st.active_subtab == 2);

        // 填充更改列表
        if (st.lv_changes) {
            algui::ListView lv(st.lv_changes);
            lv.clear_rows();
            for (const auto& f : st.status.files) {
                const std::string b = f.badge();
                const char* area = f.conflicted ? "冲突"
                                 : f.untracked ? "未跟踪"
                                 : (f.staged && f.unstaged) ? "暂存+改"
                                 : f.staged ? "已暂存" : "工作区";
                const char* cells[3] = {b.c_str(), area, f.path.c_str()};
                algui_list_view_add_row(st.lv_changes, cells, 3);
            }
        }

        // 填充提交历史列表
        if (st.lv_commits) {
            algui::ListView lv(st.lv_commits);
            lv.clear_rows();
            for (const auto& c : st.commits) {
                const char* cells[3] = {c.short_hash.c_str(), c.subject.c_str(), c.date.c_str()};
                algui_list_view_add_row(st.lv_commits, cells, 3);
            }
        }

        // 填充远程列表
        if (st.lv_remotes) {
            algui::ListView lv(st.lv_remotes);
            lv.clear_rows();
            for (const auto& r : st.status.remotes) {
                const char* cells[3] = {r.name.c_str(), core::git_host_display_name(r.host), r.push_url.c_str()};
                algui_list_view_add_row(st.lv_remotes, cells, 3);
            }
        }
    }

    set_git_busy(st, st.busy, st.busy_text);
    if (st.app->window) {
        sync_status_and_title(*st.app, nullptr);
        alg_widget_invalidate(st.root);
    }
}

void trigger_git_refresh_internal(IdeApp& app, bool reload_commits, bool fetch_remote = false) {
    auto st = app.git_panel;
    if (!st || !st->alive.load(std::memory_order_acquire)) return;
    const std::string wd = core::resolve_project_git_workdir(app.project_doc.path_utf8);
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
            sync_git_panel_ui(s);
        });
    });
}

void trigger_ai_commit_message(IdeGitPanelState& st) {
    if (!st.app || !st.status.is_repo || st.status.files.empty()) return;
    const auto ai_cfg = core::load_ide_ai_settings();
    if (ai_cfg.api_key.empty() || ai_cfg.model.empty()) {
        show_ide_toast(*st.app, "请先在右侧 AI 助手中配置模型与 API Key", 2);
        return;
    }
    std::string summary = "请为以下易语言工程的 Git 改动生成一条简洁清晰的中文提交说明（单行，不超过 40 字，不要加引号或前缀解释）：\n";
    const size_t lim = std::min<size_t>(st.status.files.size(), 25);
    for (size_t i = 0; i < lim; ++i) {
        summary += "- [" + st.status.files[i].badge() + "] " + st.status.files[i].path + "\n";
    }
    set_git_busy(st, true, "正在用 AI 生成提交说明…");
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, ai_cfg, summary]() {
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
        post_to_ui(shared_st, [resp](IdeGitPanelState& s) {
            set_git_busy(s, false);
            if (!resp.ok || resp.text.empty()) {
                if (s.app) show_ide_toast(*s.app, ("AI 生成失败：" + resp.error).c_str(), 3);
                return;
            }
            std::string msg = resp.text;
            while (!msg.empty() && (msg.front() == ' ' || msg.front() == '\n' || msg.front() == '\r')) msg.erase(msg.begin());
            while (!msg.empty() && (msg.back() == ' ' || msg.back() == '\n' || msg.back() == '\r')) msg.pop_back();
            if (s.ed_commit_msg) alg_widget_set_text(s.ed_commit_msg, msg.c_str());
        });
    });
}

void trigger_git_commit_now(IdeGitPanelState& st) {
    if (!st.app || !st.status.is_repo || !st.ed_commit_msg) return;
    const char* raw_msg = alg_widget_get_text(st.ed_commit_msg);
    std::string msg = raw_msg ? raw_msg : "";
    while (!msg.empty() && (msg.front() == ' ' || msg.front() == '\t' || msg.front() == '\r' || msg.front() == '\n')) msg.erase(msg.begin());
    while (!msg.empty() && (msg.back() == ' ' || msg.back() == '\t' || msg.back() == '\r' || msg.back() == '\n')) msg.pop_back();
    if (msg.empty()) {
        show_ide_toast(*st.app, "请输入提交说明后再提交", 2);
        return;
    }
    if (st.status.user_name.empty() || st.status.user_email.empty()) {
        show_ide_toast(*st.app, "请先在「账号/身份」中设置 Git 用户名与邮箱", 2);
        (void)open_git_accounts_dialog(*st.app, true);
        return;
    }
    bool any_staged = false;
    for (const auto& f : st.status.files) {
        if (f.staged) { any_staged = true; break; }
    }
    const std::string repo = st.status.repo_root;
    set_git_busy(st, true, "正在提交更改…");
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, repo, msg, auto_stage = !any_staged]() {
        if (auto_stage) {
            const auto sr = core::git_stage_all(repo);
            if (!sr.ok) {
                post_to_ui(shared_st, [sr](IdeGitPanelState& s) {
                    set_git_busy(s, false);
                    if (s.app) show_ide_toast(*s.app, sr.summary.c_str(), 3);
                });
                return;
            }
        }
        const auto cr = core::git_commit(repo, msg);
        post_to_ui(shared_st, [cr](IdeGitPanelState& s) {
            set_git_busy(s, false);
            if (!s.app) return;
            if (cr.ok) {
                if (s.ed_commit_msg) alg_widget_set_text(s.ed_commit_msg, "");
                log_out(*s.app, ALG_CONSOLE_INFO, "[Git] " + cr.summary);
                show_ide_toast(*s.app, "Git 提交成功", 1);
                refresh_git_panel_status(*s.app, true);
            } else {
                log_out(*s.app, ALG_CONSOLE_ERROR, "[Git] " + cr.error);
                show_ide_toast(*s.app, cr.summary.c_str(), 3);
            }
        });
    });
}

void trigger_git_sync_op(IdeGitPanelState& st, int op_kind, const std::string& specific_remote = {}) {
    // op_kind: 0=pull, 1=push, 2=dual_push, 3=sync(pull+push)
    if (!st.app || !st.status.is_repo) return;
    if (st.status.remotes.empty()) {
        show_ide_toast(*st.app, "尚未关联远程仓库，请先点击「发布仓库…」创建或绑定仓库", 2);
        return;
    }
    const std::string repo = st.status.repo_root;
    const std::string branch = st.status.detached_head ? std::string{} : st.status.branch;
    const std::string remote = !specific_remote.empty() ? specific_remote : st.status.remotes.front().name;
    std::string remote_url = st.status.remotes.front().push_url;
    for (const auto& r : st.status.remotes) {
        if (r.name == remote) { remote_url = r.push_url; break; }
    }
    const core::GitAccountStore accts = core::load_git_accounts();
    const bool has_upstream = !st.status.upstream.empty();

    set_git_busy(st, true, op_kind == 0 ? "正在拉取远程更新…"
                          : op_kind == 2 ? "正在同步推送到全部远程…"
                          : op_kind == 3 ? "正在同步（拉取并推送）…" : "正在推送到远程仓库…");
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, op_kind, repo, remote, remote_url, branch, has_upstream, accts]() {
        core::GitOpResult res;
        if (op_kind == 0) {
            const auto cred = core::resolve_git_credential_for_url(accts, remote_url);
            res = core::git_pull(repo, remote, branch, cred);
        } else if (op_kind == 1) {
            const auto cred = core::resolve_git_credential_for_url(accts, remote_url);
            res = core::git_push(repo, remote, branch, !has_upstream, cred);
        } else if (op_kind == 3) {
            const auto cred = core::resolve_git_credential_for_url(accts, remote_url);
            res = core::git_sync(repo, remote, branch, !has_upstream, cred);
        } else {
            res = core::git_push_all_remotes(repo, branch, [&accts](std::string_view url) {
                return core::resolve_git_credential_for_url(accts, url);
            });
        }
        post_to_ui(shared_st, [op_kind, repo, res](IdeGitPanelState& s) {
            set_git_busy(s, false);
            if (!s.app) return;
            log_out(*s.app, res.ok ? ALG_CONSOLE_INFO : ALG_CONSOLE_ERROR,
                    "[Git] " + res.summary + (res.output.empty() ? "" : ("\n" + res.output)));
            show_ide_toast(*s.app, res.summary.c_str(), res.ok ? 1 : 3);
            if (res.ok && (op_kind == 0 || op_kind == 3)) {
                reload_ide_after_working_tree_change(*s.app, repo, {});
            }
            refresh_git_panel_status(*s.app, true);
        });
    });
}

void load_commit_files_async(IdeGitPanelState& st, const std::string& commit_hash) {
    if (!st.app || !st.status.is_repo || commit_hash.empty()) return;
    st.selected_commit_hash = commit_hash;
    const std::string repo = st.status.repo_root;
    auto shared_st = st.app->git_panel;
    enqueue_git_bg(shared_st, [shared_st, repo, commit_hash]() {
        auto files = core::git_commit_files(repo, commit_hash);
        post_to_ui(shared_st, [commit_hash, files = std::move(files)](IdeGitPanelState& s) mutable {
            if (s.selected_commit_hash != commit_hash) return;
            s.selected_commit_files = std::move(files);
            if (s.lv_commit_files) {
                algui::ListView lv(s.lv_commit_files);
                lv.clear_rows();
                for (const auto& f : s.selected_commit_files) {
                    const char st_s[2] = {f.status, '\0'};
                    const char* cells[2] = {st_s, f.path.c_str()};
                    algui_list_view_add_row(s.lv_commit_files, cells, 2);
                }
            }
        });
    });
}

void show_git_change_context_menu(IdeGitPanelState& st, int32_t row, float x, float y) {
    if (!st.app || row < 0 || static_cast<size_t>(row) >= st.status.files.size()) return;
    IdeApp& app = *st.app;
    const core::GitFileStatus f = st.status.files[static_cast<size_t>(row)];
    alg_widget m = prepare_context_menu(app);
    if (!m) return;

    ctx_menu_add(app, -1, f.conflicted ? "对比冲突 (远程 vs 本地)" : "对比差异 (Diff)", "", 0, [&app, f]() {
        if (app.git_panel) open_git_working_diff_for_file(*app.git_panel, f);
    });
    if (f.conflicted) {
        ctx_menu_add(app, -1, "采用本地版本 (Ours) 并标记解决", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_resolve_conflict_side(repo, p, false);
                post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                    if (!s.app) return;
                    show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                    if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, p);
                    refresh_git_panel_status(*s.app, false);
                });
            });
        });
        ctx_menu_add(app, -1, "采用远程版本 (Theirs) 并标记解决", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_resolve_conflict_side(repo, p, true);
                post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                    if (!s.app) return;
                    show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                    if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, p);
                    refresh_git_panel_status(*s.app, false);
                });
            });
        });
        ctx_menu_add(app, -1, "保留双方内容并标记解决", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_resolve_conflict_both(repo, p);
                post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                    if (!s.app) return;
                    show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                    if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, p);
                    refresh_git_panel_status(*s.app, false);
                });
            });
        });
        ctx_menu_add(app, -1, "标记当前文件为已解决 (git add)", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_stage_file(repo, p);
                post_to_ui(gp, [r](IdeGitPanelState& s) {
                    if (s.app) {
                        show_ide_toast(*s.app, r.ok ? "已标记冲突解决" : r.summary.c_str(), r.ok ? 1 : 3);
                        refresh_git_panel_status(*s.app, false);
                    }
                });
            });
        });
        algui_menu_add_separator(m, -1);
    }
    if (!f.staged || f.unstaged) {
        ctx_menu_add(app, -1, "暂存此文件 (+)", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_stage_file(repo, p);
                post_to_ui(gp, [r](IdeGitPanelState& s) {
                    if (s.app) {
                        if (!r.ok) show_ide_toast(*s.app, r.summary.c_str(), 3);
                        refresh_git_panel_status(*s.app, false);
                    }
                });
            });
        });
    }
    if (f.staged) {
        ctx_menu_add(app, -1, "取消暂存 (-)", "", 0, [&app, f]() {
            if (!app.git_panel) return;
            auto gp = app.git_panel;
            const std::string repo = gp->status.repo_root;
            enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                const auto r = core::git_unstage_file(repo, p);
                post_to_ui(gp, [r](IdeGitPanelState& s) {
                    if (s.app) {
                        if (!r.ok) show_ide_toast(*s.app, r.summary.c_str(), 3);
                        refresh_git_panel_status(*s.app, false);
                    }
                });
            });
        });
    }
    algui_menu_add_separator(m, -1);
    ctx_menu_add(app, -1, f.untracked ? "删除未跟踪文件…" : "丢弃更改并回滚到 HEAD…", "", 0, [&app, f]() {
        if (!app.git_panel) return;
        const std::string repo = app.git_panel->status.repo_root;
        open_ide_confirm_dialog(
            app, f.untracked ? "删除未跟踪文件" : "确认回滚文件更改",
            "确定要" + std::string(f.untracked ? "删除" : "丢弃修改并还原") + "「" + f.path + "」吗？此操作不可撤销。",
            "确定", "取消",
            [&app, repo, f]() {
                auto gp = app.git_panel;
                enqueue_git_bg(gp, [gp, repo, f]() {
                    const auto r = core::git_discard_file(repo, f.path, f.untracked);
                    post_to_ui(gp, [r, repo, f](IdeGitPanelState& s) {
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        if (r.ok && !f.untracked) reload_ide_after_working_tree_change(*s.app, repo, f.path);
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    });
    algui_menu_popup(m, x, y);
}

} // namespace

void mount_git_panel(IdeApp& app) {
    if (!app.slot_git) return;
    auto st = std::make_shared<IdeGitPanelState>();
    st->app = &app;
    st->engine = app.engine;
    st->accounts = core::load_git_accounts();
    app.git_panel = st;

    alg_widget root = algui::column(algui::Ui(app.slot_git))
        .fill_parent(true)
        .gap(6.0f)
        .padding(6.0f, 6.0f, 6.0f, 6.0f)
        .handle();
    st->root = root;

    auto make_btn = [](alg_widget parent, const char* txt, float w, float h = 24.0f) -> alg_widget {
        alg_widget b = alg_button_create(parent, &kZeroRect, txt);
        alg_widget_set_font_size(b, 11.5f);
        alg_widget_set_focusable(b, 0);
        if (w > 0.0f) algui::layout_item(b).width(w).height(h).flex_shrink(0.0f);
        else algui::layout_item(b).flex_grow(1.0f).height(h);
        return b;
    };
    auto make_vbtn = [](alg_widget parent, const char* txt, float h = 26.0f) -> alg_widget {
        alg_widget b = alg_button_create(parent, &kZeroRect, txt);
        alg_widget_set_font_size(b, 11.5f);
        alg_widget_set_focusable(b, 0);
        algui::layout_item(b).height(h).flex_shrink(0.0f);
        return b;
    };

    // 1) 未检测到 Git 提示卡
    st->banner_nogit = algui::column(algui::Ui(root)).gap(6.0f).padding(8.0f, 8.0f, 8.0f, 8.0f).handle();
    algui::layout_item(st->banner_nogit).height(132.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st->banner_nogit, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->banner_nogit, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    st->lbl_nogit = alg_label_create(st->banner_nogit, &kZeroRect,
        "未检测到 Git 环境。\n可通过「环境配置」一键安装便携版 MinGit\n（不污染系统 PATH）。");
    alg_widget_set_font_size(st->lbl_nogit, 11.5f);
    algui::layout_item(st->lbl_nogit).height(50.0f).flex_shrink(0.0f);
    st->btn_install_git = make_vbtn(st->banner_nogit, "打开环境配置安装 Git (MinGit)", 26.0f);
    alg_widget ng_row = algui::row(algui::Ui(st->banner_nogit)).gap(6.0f).handle();
    algui::layout_item(ng_row).height(24.0f).flex_shrink(0.0f);
    st->btn_dl_git = make_btn(ng_row, "Git 官网", 0.0f);
    st->btn_retry_git = make_btn(ng_row, "重新检测", 0.0f);

    // 2) 旧版二进制 .e 工程提示条
    st->banner_legacy_e = algui::row(algui::Ui(root)).gap(6.0f).padding(6.0f, 5.0f, 6.0f, 5.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st->banner_legacy_e).height(34.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st->banner_legacy_e, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->banner_legacy_e, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    st->lbl_legacy_e = alg_label_create(st->banner_legacy_e, &kZeroRect, "二进制 .e 工程建议转 e26 以支持行级 Diff");
    alg_widget_set_font_size(st->lbl_legacy_e, 11.0f);
    algui::layout_item(st->lbl_legacy_e).flex_grow(1.0f).height(22.0f);
    st->btn_convert_e26 = make_btn(st->banner_legacy_e, "转 e26", 54.0f, 22.0f);

    // 3) 非 Git 仓库引导卡
    st->card_norepo = algui::column(algui::Ui(root)).gap(8.0f).padding(10.0f, 10.0f, 10.0f, 10.0f).handle();
    algui::layout_item(st->card_norepo).height(216.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st->card_norepo, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->card_norepo, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    st->lbl_norepo = alg_label_create(st->card_norepo, &kZeroRect,
        "当前工程尚未启用 Git 版本控制。\n启用后支持行级 Diff、随时回滚\n与 GitHub / Gitee 云端同步。");
    alg_widget_set_font_size(st->lbl_norepo, 11.5f);
    algui::layout_item(st->lbl_norepo).height(52.0f).flex_shrink(0.0f);
    st->btn_init_repo = make_vbtn(st->card_norepo, "初始化本地 Git 仓库", 28.0f);
    st->btn_norepo_publish = make_vbtn(st->card_norepo, "一键发布到 GitHub / Gitee…", 26.0f);
    st->btn_norepo_clone = make_vbtn(st->card_norepo, "从 GitHub / Gitee 克隆工程…", 26.0f);
    st->btn_norepo_accounts = make_vbtn(st->card_norepo, "GitHub / Gitee 账号与身份…", 24.0f);

    // 4) 活跃仓库主区域
    st->repo_area = algui::column(algui::Ui(root)).gap(6.0f).handle();
    algui::layout_item(st->repo_area).flex_grow(1.0f);

    // 分支行
    st->row_branch = algui::row(algui::Ui(st->repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st->row_branch).height(26.0f).flex_shrink(0.0f);
    st->cb_branch = alg_widget_create_ex(st->row_branch, ALGUI_CLASS_COMBO_BOX, &kZeroRect);
    alg_widget_set_font_size(st->cb_branch, 11.5f);
    algui::layout_item(st->cb_branch).flex_grow(1.0f).height(24.0f);
    st->btn_new_branch = make_btn(st->row_branch, "+分支", 44.0f);
    st->btn_refresh = make_btn(st->row_branch, "刷新", 40.0f);
    st->btn_accounts = make_btn(st->row_branch, "账号", 40.0f);

    // 云端同步行
    st->row_sync = algui::row(algui::Ui(st->repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st->row_sync).height(24.0f).flex_shrink(0.0f);
    st->btn_pull = make_btn(st->row_sync, "拉取", 0.0f);
    st->btn_push = make_btn(st->row_sync, "推送", 0.0f);
    st->btn_sync = make_btn(st->row_sync, "同步", 0.0f);
    st->btn_dual_push = make_btn(st->row_sync, "双推", 42.0f);

    // 发布与包市场投稿行
    st->row_publish = algui::row(algui::Ui(st->repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st->row_publish).height(24.0f).flex_shrink(0.0f);
    st->btn_publish = make_btn(st->row_publish, "发布仓库…", 0.0f);
    st->btn_submit_pkg = make_btn(st->row_publish, "提交包审核…", 0.0f);

    // 合并冲突提示与一键解决卡（仅存在冲突/合并/变基时显示）
    st->banner_conflict = algui::column(algui::Ui(st->repo_area)).gap(5.0f).padding(7.0f, 6.0f, 7.0f, 6.0f).handle();
    algui::layout_item(st->banner_conflict).height(64.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st->banner_conflict, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st->banner_conflict, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    st->lbl_conflict = alg_label_create(st->banner_conflict, &kZeroRect, "存在合并冲突");
    alg_widget_set_font_size(st->lbl_conflict, 11.0f);
    algui::layout_item(st->lbl_conflict).height(20.0f).flex_shrink(0.0f);
    alg_widget conf_row = algui::row(algui::Ui(st->banner_conflict)).gap(4.0f).handle();
    algui::layout_item(conf_row).height(22.0f).flex_shrink(0.0f);
    st->btn_conf_ours_all = make_btn(conf_row, "全用本地", 0.0f, 22.0f);
    st->btn_conf_theirs_all = make_btn(conf_row, "全用远程", 0.0f, 22.0f);
    st->btn_conf_abort = make_btn(conf_row, "中止合并", 0.0f, 22.0f);
    alg_widget_set_visible(st->banner_conflict, 0);

    // 子页切换行
    st->row_tabs = algui::row(algui::Ui(st->repo_area)).gap(4.0f).handle();
    algui::layout_item(st->row_tabs).height(24.0f).flex_shrink(0.0f);
    st->btn_tab_changes = make_btn(st->row_tabs, "更改 (0)", 0.0f);
    st->btn_tab_history = make_btn(st->row_tabs, "历史", 0.0f);
    st->btn_tab_remotes = make_btn(st->row_tabs, "远程", 0.0f);

    // ---- 子页 0：更改 ----
    st->view_changes = algui::column(algui::Ui(st->repo_area)).gap(5.0f).handle();
    algui::layout_item(st->view_changes).flex_grow(1.0f);

    st->ed_commit_msg = alg_widget_create_ex(st->view_changes, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(st->ed_commit_msg, 11.5f);
    algui_edit_box_set_multiline(st->ed_commit_msg, 1);
    algui_edit_box_set_placeholder(st->ed_commit_msg, "输入提交说明（Ctrl+Enter 快速提交）...");
    algui::layout_item(st->ed_commit_msg).height(52.0f).flex_shrink(0.0f);

    alg_widget cm_row = algui::row(algui::Ui(st->view_changes)).gap(4.0f).handle();
    algui::layout_item(cm_row).height(26.0f).flex_shrink(0.0f);
    st->btn_commit = make_btn(cm_row, "提交 (Commit)", 0.0f, 26.0f);
    st->btn_ai_msg = make_btn(cm_row, "AI 写说明", 70.0f, 26.0f);

    alg_widget act_row = algui::row(algui::Ui(st->view_changes)).gap(4.0f).handle();
    algui::layout_item(act_row).height(22.0f).flex_shrink(0.0f);
    st->btn_stage_all = make_btn(act_row, "+全暂", 0.0f, 22.0f);
    st->btn_unstage_all = make_btn(act_row, "-取消", 0.0f, 22.0f);
    st->btn_diff_sel = make_btn(act_row, "对比", 0.0f, 22.0f);
    st->btn_discard_sel = make_btn(act_row, "回滚", 0.0f, 22.0f);

    st->lv_changes = alg_widget_create_ex(st->view_changes, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st->lv_changes).flex_grow(1.0f);
    {
        const float widths[3] = {30.0f, 52.0f, 0.0f};
        const char* titles[3] = {"态", "区", "文件（双击查看 Diff）"};
        algui_list_view_set_columns(st->lv_changes, widths, titles, 3);
        algui_list_view_set_view_mode(st->lv_changes, ALG_LIST_VIEW_REPORT);
    }

    // ---- 子页 1：历史 ----
    st->view_history = algui::column(algui::Ui(st->repo_area)).gap(5.0f).handle();
    algui::layout_item(st->view_history).flex_grow(1.0f);

    st->lv_commits = alg_widget_create_ex(st->view_history, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st->lv_commits).flex_grow(1.0f);
    {
        const float widths[3] = {58.0f, 0.0f, 100.0f};
        const char* titles[3] = {"提交", "说明", "时间"};
        algui_list_view_set_columns(st->lv_commits, widths, titles, 3);
        algui_list_view_set_view_mode(st->lv_commits, ALG_LIST_VIEW_REPORT);
    }

    alg_widget hist_act = algui::row(algui::Ui(st->view_history)).gap(4.0f).handle();
    algui::layout_item(hist_act).height(22.0f).flex_shrink(0.0f);
    st->btn_hist_diff = make_btn(hist_act, "查看文件 Diff", 0.0f, 22.0f);
    st->btn_hist_restore = make_btn(hist_act, "还原到此版本", 0.0f, 22.0f);

    st->lv_commit_files = alg_widget_create_ex(st->view_history, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st->lv_commit_files).height(140.0f).flex_shrink(0.0f);
    {
        const float widths[2] = {28.0f, 0.0f};
        const char* titles[2] = {"态", "本次提交涉及的文件"};
        algui_list_view_set_columns(st->lv_commit_files, widths, titles, 2);
        algui_list_view_set_view_mode(st->lv_commit_files, ALG_LIST_VIEW_REPORT);
    }

    // ---- 子页 2：远程 ----
    st->view_remotes = algui::column(algui::Ui(st->repo_area)).gap(5.0f).handle();
    algui::layout_item(st->view_remotes).flex_grow(1.0f);

    st->lv_remotes = alg_widget_create_ex(st->view_remotes, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st->lv_remotes).flex_grow(1.0f);
    {
        const float widths[3] = {56.0f, 54.0f, 0.0f};
        const char* titles[3] = {"名称", "平台", "仓库地址"};
        algui_list_view_set_columns(st->lv_remotes, widths, titles, 3);
        algui_list_view_set_view_mode(st->lv_remotes, ALG_LIST_VIEW_REPORT);
    }

    alg_widget rem_row1 = algui::row(algui::Ui(st->view_remotes)).gap(4.0f).handle();
    algui::layout_item(rem_row1).height(24.0f).flex_shrink(0.0f);
    st->btn_rem_publish = make_btn(rem_row1, "发布到 GitHub/Gitee…", 0.0f);
    st->btn_rem_add = make_btn(rem_row1, "+添加远程", 74.0f);

    alg_widget rem_row2 = algui::row(algui::Ui(st->view_remotes)).gap(4.0f).handle();
    algui::layout_item(rem_row2).height(24.0f).flex_shrink(0.0f);
    st->btn_rem_push = make_btn(rem_row2, "推送选中", 0.0f);
    st->btn_rem_dual = make_btn(rem_row2, "一键双推", 0.0f);
    st->btn_rem_del = make_btn(rem_row2, "移除", 46.0f);

    // 底部状态行
    st->lbl_footer = alg_label_create(root, &kZeroRect, "就绪");
    alg_widget_set_font_size(st->lbl_footer, 11.0f);
    algui::layout_item(st->lbl_footer).height(18.0f).flex_shrink(0.0f);

    // ---- 绑定事件 ----
    alg_widget_on_click(st->btn_install_git, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!launch_toolchain_manager(a, "git")) {
            show_ide_toast(a, "无法启动环境配置（请检查 tools\\easy_toolchain.exe）", 2);
        }
    }, &app);
    alg_widget_on_click(st->btn_dl_git, [](alg_widget, void*) {
        open_url_in_browser("https://git-scm.com/download/win");
    }, nullptr);
    alg_widget_on_click(st->btn_retry_git, [](alg_widget, void* u) {
        refresh_git_panel_status(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_convert_e26, [](alg_widget, void* u) {
        request_export_ez_project_dialog(*static_cast<IdeApp*>(u));
    }, &app);

    alg_widget_on_click(st->btn_init_repo, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        const std::string wd = core::resolve_project_git_workdir(a.project_doc.path_utf8);
        if (wd.empty()) {
            show_ide_toast(a, "请先保存当前工程到磁盘，再初始化 Git 仓库", 2);
            return;
        }
        auto gp = a.git_panel;
        set_git_busy(*gp, true, "正在初始化 Git 仓库…");
        enqueue_git_bg(gp, [gp, wd]() {
            const auto r = core::git_init_repo(wd, true, "main");
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                set_git_busy(s, false);
                if (!s.app) return;
                show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                refresh_git_panel_status(*s.app, true);
            });
        });
    }, &app);

    alg_widget_on_click(st->btn_norepo_publish, [](alg_widget, void* u) {
        (void)open_git_publish_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_norepo_clone, [](alg_widget, void* u) {
        (void)open_git_clone_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_norepo_accounts, [](alg_widget, void* u) {
        (void)open_git_accounts_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_accounts, [](alg_widget, void* u) {
        (void)open_git_accounts_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_refresh, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) {
            set_git_busy(*a.git_panel, true, "正在抓取远端并刷新状态…");
            trigger_git_refresh_internal(a, true, true);
        }
    }, &app);
    alg_widget_on_click(st->btn_publish, [](alg_widget, void* u) {
        (void)open_git_publish_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_submit_pkg, [](alg_widget, void* u) {
        (void)open_git_submit_pkg_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);
    alg_widget_on_click(st->btn_rem_publish, [](alg_widget, void* u) {
        (void)open_git_publish_dialog(*static_cast<IdeApp*>(u), true);
    }, &app);

    alg_widget_on_click(st->btn_new_branch, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        const std::string repo = a.git_panel->status.repo_root;
        open_ide_text_input_dialog(a, "新建 Git 分支", "请输入新分支名称（例如 feature/ui）：", "",
            [&a, repo](const std::string& name) {
                auto gp = a.git_panel;
                set_git_busy(*gp, true, "正在创建并切换分支…");
                enqueue_git_bg(gp, [gp, repo, name]() {
                    const auto r = core::git_create_branch(repo, name, true);
                    post_to_ui(gp, [r](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        refresh_git_panel_status(*s.app, true);
                    });
                });
            });
    }, &app);

    algui_combo_box_on_change(st->cb_branch, [](alg_widget cb, int32_t idx, void* u) {
        (void)cb;
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || a.git_panel->branch_syncing) return;
        auto gp = a.git_panel;
        if (idx < 0 || static_cast<size_t>(idx) >= gp->branch_labels.size()) return;
        const std::string target = gp->branch_labels[static_cast<size_t>(idx)];
        if (target == gp->status.branch) return;
        const std::string repo = gp->status.repo_root;
        set_git_busy(*gp, true, "正在切换到分支 " + target + "…");
        enqueue_git_bg(gp, [gp, repo, target]() {
            const auto r = core::git_checkout_branch(repo, target);
            post_to_ui(gp, [r, repo](IdeGitPanelState& s) {
                set_git_busy(s, false);
                if (!s.app) return;
                show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, {});
                refresh_git_panel_status(*s.app, true);
            });
        });
    }, &app);

    alg_widget_on_click(st->btn_pull, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_sync_op(*a.git_panel, 0);
    }, &app);
    alg_widget_on_click(st->btn_push, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_sync_op(*a.git_panel, 1);
    }, &app);
    alg_widget_on_click(st->btn_sync, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_sync_op(*a.git_panel, 3);
    }, &app);
    alg_widget_on_click(st->btn_dual_push, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_sync_op(*a.git_panel, 2);
    }, &app);
    alg_widget_on_click(st->btn_conf_ours_all, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        const std::string repo = a.git_panel->status.repo_root;
        std::vector<std::string> paths;
        for (const auto& f : a.git_panel->status.files) {
            if (f.conflicted) paths.push_back(f.path);
        }
        if (paths.empty()) return;
        open_ide_confirm_dialog(
            a, "全部采用本地版本 (Ours)",
            "确定将全部 " + std::to_string(paths.size()) + " 个冲突文件都保留为本地版本并标记已解决吗？",
            "全部采用本地", "取消",
            [&a, repo, paths]() {
                auto gp = a.git_panel;
                set_git_busy(*gp, true, "正在批量采用本地版本解决冲突…");
                enqueue_git_bg(gp, [gp, repo, paths]() {
                    int ok_cnt = 0;
                    for (const auto& p : paths) {
                        if (core::git_resolve_conflict_side(repo, p, false).ok) ++ok_cnt;
                    }
                    post_to_ui(gp, [repo, ok_cnt, total = static_cast<int>(paths.size())](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.app) return;
                        show_ide_toast(*s.app, ("已采用本地版本解决 " + std::to_string(ok_cnt) + "/" + std::to_string(total) + " 个冲突").c_str(), 1);
                        reload_ide_after_working_tree_change(*s.app, repo, {});
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    }, &app);
    alg_widget_on_click(st->btn_conf_theirs_all, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        const std::string repo = a.git_panel->status.repo_root;
        std::vector<std::string> paths;
        for (const auto& f : a.git_panel->status.files) {
            if (f.conflicted) paths.push_back(f.path);
        }
        if (paths.empty()) return;
        open_ide_confirm_dialog(
            a, "全部采用远程版本 (Theirs)",
            "确定将全部 " + std::to_string(paths.size()) + " 个冲突文件都替换为远程版本并标记已解决吗？",
            "全部采用远程", "取消",
            [&a, repo, paths]() {
                auto gp = a.git_panel;
                set_git_busy(*gp, true, "正在批量采用远程版本解决冲突…");
                enqueue_git_bg(gp, [gp, repo, paths]() {
                    int ok_cnt = 0;
                    for (const auto& p : paths) {
                        if (core::git_resolve_conflict_side(repo, p, true).ok) ++ok_cnt;
                    }
                    post_to_ui(gp, [repo, ok_cnt, total = static_cast<int>(paths.size())](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.app) return;
                        show_ide_toast(*s.app, ("已采用远程版本解决 " + std::to_string(ok_cnt) + "/" + std::to_string(total) + " 个冲突").c_str(), 1);
                        reload_ide_after_working_tree_change(*s.app, repo, {});
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    }, &app);
    alg_widget_on_click(st->btn_conf_abort, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        const std::string repo = a.git_panel->status.repo_root;
        open_ide_confirm_dialog(
            a, "中止当前合并 / 变基",
            "确定中止当前合并并恢复到拉取前的状态吗？",
            "中止合并", "取消",
            [&a, repo]() {
                auto gp = a.git_panel;
                set_git_busy(*gp, true, "正在中止合并…");
                enqueue_git_bg(gp, [gp, repo]() {
                    const auto r = core::git_abort_merge(repo);
                    post_to_ui(gp, [repo, r](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, {});
                        refresh_git_panel_status(*s.app, true);
                    });
                });
            });
    }, &app);
    alg_widget_on_click(st->btn_rem_dual, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_sync_op(*a.git_panel, 2);
    }, &app);

    alg_widget_on_click(st->btn_tab_changes, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel) return;
        a.git_panel->active_subtab = 0;
        sync_git_panel_ui(*a.git_panel);
    }, &app);
    alg_widget_on_click(st->btn_tab_history, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel) return;
        a.git_panel->active_subtab = 1;
        sync_git_panel_ui(*a.git_panel);
        if (a.git_panel->commits.empty() && a.git_panel->status.has_commits) {
            refresh_git_panel_status(a, true);
        }
    }, &app);
    alg_widget_on_click(st->btn_tab_remotes, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel) return;
        a.git_panel->active_subtab = 2;
        sync_git_panel_ui(*a.git_panel);
    }, &app);

    alg_widget_on_click(st->btn_commit, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_git_commit_now(*a.git_panel);
    }, &app);
    alg_widget_on_key(st->ed_commit_msg, [](alg_widget, int32_t key, int32_t, int32_t ctrl, int32_t, void* u) -> int32_t {
        if (key == ALG_KEY_ENTER && ctrl) {
            auto& a = *static_cast<IdeApp*>(u);
            if (a.git_panel) trigger_git_commit_now(*a.git_panel);
            return 1;
        }
        return 0;
    }, &app);
    alg_widget_on_click(st->btn_ai_msg, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (a.git_panel) trigger_ai_commit_message(*a.git_panel);
    }, &app);

    alg_widget_on_click(st->btn_stage_all, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        auto gp = a.git_panel;
        const std::string repo = gp->status.repo_root;
        enqueue_git_bg(gp, [gp, repo]() {
            const auto r = core::git_stage_all(repo);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (s.app) {
                    if (!r.ok) show_ide_toast(*s.app, r.summary.c_str(), 3);
                    refresh_git_panel_status(*s.app, false);
                }
            });
        });
    }, &app);

    alg_widget_on_click(st->btn_unstage_all, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        auto gp = a.git_panel;
        const std::string repo = gp->status.repo_root;
        enqueue_git_bg(gp, [gp, repo]() {
            const auto r = core::git_unstage_all(repo);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (s.app) {
                    if (!r.ok) show_ide_toast(*s.app, r.summary.c_str(), 3);
                    refresh_git_panel_status(*s.app, false);
                }
            });
        });
    }, &app);

    alg_widget_on_click(st->btn_diff_sel, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_changes) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_changes);
        if (row >= 0 && static_cast<size_t>(row) < a.git_panel->status.files.size()) {
            open_git_working_diff_for_file(*a.git_panel, a.git_panel->status.files[static_cast<size_t>(row)]);
        }
    }, &app);

    alg_widget_on_click(st->btn_discard_sel, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_changes) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_changes);
        if (row < 0 || static_cast<size_t>(row) >= a.git_panel->status.files.size()) return;
        const auto f = a.git_panel->status.files[static_cast<size_t>(row)];
        const std::string repo = a.git_panel->status.repo_root;
        open_ide_confirm_dialog(
            a, f.untracked ? "删除未跟踪文件" : "确认回滚文件",
            "确定要" + std::string(f.untracked ? "删除" : "丢弃未提交更改并回滚") + "「" + f.path + "」吗？",
            "确定", "取消",
            [&a, repo, f]() {
                auto gp = a.git_panel;
                enqueue_git_bg(gp, [gp, repo, f]() {
                    const auto r = core::git_discard_file(repo, f.path, f.untracked);
                    post_to_ui(gp, [r, repo, f](IdeGitPanelState& s) {
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        if (r.ok && !f.untracked) reload_ide_after_working_tree_change(*s.app, repo, f.path);
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    }, &app);

    algui_list_view_on_activate(st->lv_changes, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || row < 0 || static_cast<size_t>(row) >= a.git_panel->status.files.size()) return;
        open_git_working_diff_for_file(*a.git_panel, a.git_panel->status.files[static_cast<size_t>(row)]);
    }, &app);

    algui_list_view_on_context_menu(st->lv_changes, [](alg_widget lv, float x, float y, void* u) -> int32_t {
        auto& a = *static_cast<IdeApp*>(u);
        const int32_t row = algui_list_view_selected(lv);
        if (!a.git_panel || row < 0) return 0;
        show_git_change_context_menu(*a.git_panel, row, x, y);
        return 1;
    }, &app);

    algui_list_view_on_select(st->lv_commits, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || row < 0 || static_cast<size_t>(row) >= a.git_panel->commits.size()) return;
        load_commit_files_async(*a.git_panel, a.git_panel->commits[static_cast<size_t>(row)].hash);
    }, &app);

    algui_list_view_on_activate(st->lv_commit_files, [](alg_widget, int32_t row, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || row < 0 || static_cast<size_t>(row) >= a.git_panel->selected_commit_files.size()) return;
        open_git_commit_file_diff(*a.git_panel, a.git_panel->selected_commit_hash,
                                  a.git_panel->selected_commit_files[static_cast<size_t>(row)]);
    }, &app);

    alg_widget_on_click(st->btn_hist_diff, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_commit_files) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_commit_files);
        if (row >= 0 && static_cast<size_t>(row) < a.git_panel->selected_commit_files.size()) {
            open_git_commit_file_diff(*a.git_panel, a.git_panel->selected_commit_hash,
                                      a.git_panel->selected_commit_files[static_cast<size_t>(row)]);
        }
    }, &app);

    alg_widget_on_click(st->btn_hist_restore, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_commit_files) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_commit_files);
        if (row < 0 || static_cast<size_t>(row) >= a.git_panel->selected_commit_files.size()) return;
        const auto cf = a.git_panel->selected_commit_files[static_cast<size_t>(row)];
        const std::string hash = a.git_panel->selected_commit_hash;
        const std::string repo = a.git_panel->status.repo_root;
        open_ide_confirm_dialog(
            a, "还原历史版本文件",
            "确定要将「" + cf.path + "」还原到提交 " + hash.substr(0, std::min<size_t>(7, hash.size())) + " 吗？",
            "还原", "取消",
            [&a, repo, hash, cf]() {
                auto gp = a.git_panel;
                enqueue_git_bg(gp, [gp, repo, hash, cf]() {
                    const auto r = core::git_restore_file_from_commit(repo, hash, cf.path);
                    post_to_ui(gp, [r, repo, cf](IdeGitPanelState& s) {
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        if (r.ok) reload_ide_after_working_tree_change(*s.app, repo, cf.path);
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    }, &app);

    alg_widget_on_click(st->btn_rem_add, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->status.is_repo) return;
        const std::string repo = a.git_panel->status.repo_root;
        open_ide_text_input_dialog(a, "添加远程仓库", "输入远程地址（格式：名称 URL，例如 gitee https://gitee.com/user/repo.git）：",
            "origin https://",
            [&a, repo](const std::string& raw) {
                const size_t sp = raw.find(' ');
                std::string rname = "origin", rurl = raw;
                if (sp != std::string::npos) {
                    rname = raw.substr(0, sp);
                    rurl = raw.substr(sp + 1);
                }
                auto gp = a.git_panel;
                enqueue_git_bg(gp, [gp, repo, rname, rurl]() {
                    const auto r = core::git_set_remote(repo, rname, rurl);
                    post_to_ui(gp, [r](IdeGitPanelState& s) {
                        if (!s.app) return;
                        show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                        refresh_git_panel_status(*s.app, false);
                    });
                });
            });
    }, &app);

    alg_widget_on_click(st->btn_rem_push, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_remotes) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_remotes);
        std::string rname;
        if (row >= 0 && static_cast<size_t>(row) < a.git_panel->status.remotes.size()) {
            rname = a.git_panel->status.remotes[static_cast<size_t>(row)].name;
        }
        trigger_git_sync_op(*a.git_panel, 1, rname);
    }, &app);

    alg_widget_on_click(st->btn_rem_del, [](alg_widget, void* u) {
        auto& a = *static_cast<IdeApp*>(u);
        if (!a.git_panel || !a.git_panel->lv_remotes) return;
        const int32_t row = algui_list_view_selected(a.git_panel->lv_remotes);
        if (row < 0 || static_cast<size_t>(row) >= a.git_panel->status.remotes.size()) return;
        const std::string rname = a.git_panel->status.remotes[static_cast<size_t>(row)].name;
        const std::string repo = a.git_panel->status.repo_root;
        auto gp = a.git_panel;
        enqueue_git_bg(gp, [gp, repo, rname]() {
            const auto r = core::git_remove_remote(repo, rname);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (!s.app) return;
                show_ide_toast(*s.app, r.summary.c_str(), r.ok ? 1 : 3);
                refresh_git_panel_status(*s.app, false);
            });
        });
    }, &app);

    refresh_git_panel_theme(app);
    sync_git_panel_ui(*st);
}

void show_git_panel(IdeApp& app) {
    if (!app.dock || !app.slot_git) return;
    algui::DockPane(app.dock).set_pane_visible(app.slot_git, true).select(app.slot_git);
    refresh_git_panel_status(app, true);
}

void refresh_git_panel_theme(IdeApp& app) {
    if (!app.git_panel || !app.git_panel->root) return;
    auto& st = *app.git_panel;
    const bool lt = app.light_theme;
    const alg_color bg = lt ? alg_color{246, 247, 251, 255} : alg_color{30, 31, 37, 255};
    const alg_color card_bg = lt ? alg_color{255, 255, 255, 255} : alg_color{38, 40, 48, 255};
    const alg_color bd = lt ? alg_color{214, 218, 230, 255} : alg_color{58, 60, 74, 255};
    const alg_color fg = lt ? alg_color{34, 38, 52, 255} : alg_color{226, 230, 242, 255};
    const alg_color muted = lt ? alg_color{106, 112, 130, 255} : alg_color{150, 156, 174, 255};

    alg_widget_set_style_color_all(st.root, ALG_STYLE_BACKGROUND, bg);
    for (alg_widget card : {st.banner_nogit, st.banner_legacy_e, st.card_norepo}) {
        if (!card) continue;
        alg_widget_set_style_color_all(card, ALG_STYLE_BACKGROUND, card_bg);
        alg_widget_set_style_color_all(card, ALG_STYLE_BORDER_COLOR, bd);
    }
    for (alg_widget lbl : {st.lbl_nogit, st.lbl_legacy_e, st.lbl_norepo}) {
        if (lbl) alg_widget_set_style_color_all(lbl, ALG_STYLE_TEXT_COLOR, fg);
    }
    if (st.lbl_footer) alg_widget_set_style_color_all(st.lbl_footer, ALG_STYLE_TEXT_COLOR, muted);

    style_git_btn(st.btn_install_git, lt, true);
    style_git_btn(st.btn_dl_git, lt);
    style_git_btn(st.btn_retry_git, lt);
    style_git_btn(st.btn_convert_e26, lt, true);
    style_git_btn(st.btn_init_repo, lt, true);
    style_git_btn(st.btn_norepo_publish, lt);
    style_git_btn(st.btn_norepo_clone, lt);
    style_git_btn(st.btn_norepo_accounts, lt);
    style_git_btn(st.btn_new_branch, lt);
    style_git_btn(st.btn_refresh, lt);
    style_git_btn(st.btn_accounts, lt);
    if (st.banner_conflict) {
        alg_widget_set_style_color_all(st.banner_conflict, ALG_STYLE_BACKGROUND,
                                       lt ? alg_color{255, 245, 232, 255} : alg_color{64, 44, 30, 255});
        alg_widget_set_style_color_all(st.banner_conflict, ALG_STYLE_BORDER_COLOR,
                                       lt ? alg_color{232, 166, 78, 255} : alg_color{168, 108, 48, 255});
    }
    if (st.lbl_conflict) {
        alg_widget_set_style_color_all(st.lbl_conflict, ALG_STYLE_TEXT_COLOR,
                                       lt ? alg_color{154, 78, 16, 255} : alg_color{255, 208, 146, 255});
    }
    style_git_btn(st.btn_pull, lt);
    style_git_btn(st.btn_push, lt);
    style_git_btn(st.btn_sync, lt);
    style_git_btn(st.btn_dual_push, lt, true);
    style_git_btn(st.btn_publish, lt);
    style_git_btn(st.btn_submit_pkg, lt, false, true);
    style_git_btn(st.btn_conf_ours_all, lt);
    style_git_btn(st.btn_conf_theirs_all, lt);
    style_git_btn(st.btn_conf_abort, lt, false, false, true);
    style_git_btn(st.btn_tab_changes, lt, false, st.active_subtab == 0);
    style_git_btn(st.btn_tab_history, lt, false, st.active_subtab == 1);
    style_git_btn(st.btn_tab_remotes, lt, false, st.active_subtab == 2);
    style_git_btn(st.btn_commit, lt, true);
    style_git_btn(st.btn_ai_msg, lt);
    style_git_btn(st.btn_stage_all, lt);
    style_git_btn(st.btn_unstage_all, lt);
    style_git_btn(st.btn_diff_sel, lt);
    style_git_btn(st.btn_discard_sel, lt, false, false, true);
    style_git_btn(st.btn_hist_diff, lt);
    style_git_btn(st.btn_hist_restore, lt, false, false, true);
    style_git_btn(st.btn_rem_publish, lt, true);
    style_git_btn(st.btn_rem_add, lt);
    style_git_btn(st.btn_rem_push, lt);
    style_git_btn(st.btn_rem_dual, lt, true);
    style_git_btn(st.btn_rem_del, lt, false, false, true);

    style_git_edit(st.ed_commit_msg, lt);
    style_git_listview(st.lv_changes, lt);
    style_git_listview(st.lv_commits, lt);
    style_git_listview(st.lv_commit_files, lt);
    style_git_listview(st.lv_remotes, lt);
    alg_widget_invalidate(st.root);
}

void refresh_git_panel_status(IdeApp& app, bool force_reload_commits) {
    if (!app.git_panel) return;
    trigger_git_refresh_internal(app, force_reload_commits);
}

std::string git_panel_statusbar_summary(const IdeApp& app) {
    if (!app.git_panel || !app.git_panel->status.is_repo) return {};
    const auto& st = app.git_panel->status;
    std::string out = "Git: " + (st.branch.empty() ? "HEAD" : st.branch);
    if (st.ahead > 0 || st.behind > 0) {
        out += " ↑" + std::to_string(st.ahead) + " ↓" + std::to_string(st.behind);
    }
    if (!st.files.empty()) {
        out += " (" + std::to_string(st.files.size()) + "改)";
    }
    return out;
}

std::unique_ptr<DialogSession> open_git_accounts_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        { "type": "label", "class": "dlg-section", "text": "Gitee（码云）账号（国内推荐 · 本机 DPAPI 加密存储）" },
        { "type": "label", "id": "ga_gitee_state", "class": "dlg-hint", "text": "状态：未登录" },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "edit_box", "id": "ga_gitee_tok", "class": "dlg-input", "style": { "flex": "1", "placeholder": "粘贴 Gitee 私人令牌（勾选 user_info / projects / pull_requests）" } },
            { "type": "button", "class": "dlg-btn", "text": "获取令牌", "command": "open_gitee_tok", "style": { "width": "76px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "验证登录", "command": "login_gitee", "style": { "width": "76px" } },
            { "type": "button", "class": "dlg-btn", "text": "退出", "command": "logout_gitee", "style": { "width": "54px" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        { "type": "label", "class": "dlg-section", "text": "GitHub 账号（支持个人访问令牌 PAT）" },
        { "type": "label", "id": "ga_gh_state", "class": "dlg-hint", "text": "状态：未登录" },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "edit_box", "id": "ga_gh_tok", "class": "dlg-input", "style": { "flex": "1", "placeholder": "粘贴 GitHub Personal Access Token (repo, read:user)" } },
            { "type": "button", "class": "dlg-btn", "text": "获取令牌", "command": "open_gh_tok", "style": { "width": "76px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "验证登录", "command": "login_gh", "style": { "width": "76px" } },
            { "type": "button", "class": "dlg-btn", "text": "退出", "command": "logout_gh", "style": { "width": "54px" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        { "type": "label", "class": "dlg-section", "text": "全局 Git 提交身份（user.name / user.email）" },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "名称：", "style": { "width": "46px" } },
            { "type": "edit_box", "id": "ga_name", "class": "dlg-input", "style": { "flex": "1", "placeholder": "例如 Along" } },
            { "type": "label", "class": "dlg-label", "text": "邮箱：", "style": { "width": "46px" } },
            { "type": "edit_box", "id": "ga_email", "class": "dlg-input", "style": { "flex": "1", "placeholder": "例如 dev@example.com" } },
            { "type": "button", "class": "dlg-btn", "text": "保存身份", "command": "save_id", "style": { "width": "76px" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "ga_msg", "class": "dlg-hint", "text": "令牌仅在本机加密保存，绝不会写入工程目录或 .git/config。", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "68px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        core::GitAccountStore store;
        alg_widget lbl_gitee = 0, lbl_gh = 0, lbl_msg = 0;
        alg_widget ed_gitee = 0, ed_gh = 0, ed_name = 0, ed_email = 0;

        void sync_labels() {
            if (lbl_gitee) {
                const std::string t = store.gitee.connected
                    ? ("已连接 Gitee 账号：@" + store.gitee.username + " (" + store.gitee.display_name + ")")
                    : "状态：未登录";
                alg_widget_set_text(lbl_gitee, t.c_str());
            }
            if (lbl_gh) {
                const std::string t = store.github.connected
                    ? ("已连接 GitHub 账号：@" + store.github.username + " (" + store.github.display_name + ")")
                    : "状态：未登录";
                alg_widget_set_text(lbl_gh, t.c_str());
            }
        }
    };
    auto* st = new State{&app};
    st->store = core::load_git_accounts();

    return open_inline_decl_dialog(
        app, "Git 托管平台账号与身份配置", 660, 410, false, kJson,
        [st](DialogSession& sess) {
            st->lbl_gitee = sess.find("ga_gitee_state");
            st->lbl_gh = sess.find("ga_gh_state");
            st->lbl_msg = sess.find("ga_msg");
            st->ed_gitee = sess.find("ga_gitee_tok");
            st->ed_gh = sess.find("ga_gh_tok");
            st->ed_name = sess.find("ga_name");
            st->ed_email = sess.find("ga_email");
            st->sync_labels();
            std::string gn, ge;
            (void)core::git_get_identity({}, true, gn, ge);
            if (st->ed_name && !gn.empty()) alg_widget_set_text(st->ed_name, gn.c_str());
            if (st->ed_email && !ge.empty()) alg_widget_set_text(st->ed_email, ge.c_str());
            sess.cleanup = [st]() {
                st->alive->store(false, std::memory_order_release);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) { sess.request_close(); return; }
            if (std::strcmp(cmd, "open_gitee_tok") == 0) {
                open_url_in_browser(core::git_host_token_create_url(core::GitHostKind::Gitee));
                return;
            }
            if (std::strcmp(cmd, "open_gh_tok") == 0) {
                open_url_in_browser(core::git_host_token_create_url(core::GitHostKind::GitHub));
                return;
            }
            if (std::strcmp(cmd, "logout_gitee") == 0) {
                st->store.gitee = core::GitHostAccount{core::GitHostKind::Gitee};
                (void)core::save_git_accounts(st->store);
                st->sync_labels();
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "已退出 Gitee 账号。");
                if (st->app) refresh_git_panel_status(*st->app, false);
                return;
            }
            if (std::strcmp(cmd, "logout_gh") == 0) {
                st->store.github = core::GitHostAccount{core::GitHostKind::GitHub};
                (void)core::save_git_accounts(st->store);
                st->sync_labels();
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "已退出 GitHub 账号。");
                if (st->app) refresh_git_panel_status(*st->app, false);
                return;
            }
            if (std::strcmp(cmd, "save_id") == 0) {
                const char* nm = st->ed_name ? alg_widget_get_text(st->ed_name) : "";
                const char* em = st->ed_email ? alg_widget_get_text(st->ed_email) : "";
                const auto r = core::git_set_identity({}, true, nm ? nm : "", em ? em : "");
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, r.summary.c_str());
                if (st->app) refresh_git_panel_status(*st->app, false);
                return;
            }
            if (std::strcmp(cmd, "login_gitee") == 0 || std::strcmp(cmd, "login_gh") == 0) {
                const core::GitHostKind host = (std::strcmp(cmd, "login_gitee") == 0)
                    ? core::GitHostKind::Gitee : core::GitHostKind::GitHub;
                alg_widget ed = (host == core::GitHostKind::Gitee) ? st->ed_gitee : st->ed_gh;
                const char* tok_c = ed ? alg_widget_get_text(ed) : "";
                const std::string tok = tok_c ? tok_c : "";
                if (tok.empty()) {
                    if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先粘贴令牌后再点击验证登录。");
                    return;
                }
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在连接平台验证令牌…");
                auto gp = st->app ? st->app->git_panel : nullptr;
                auto alive = st->alive;
                if (gp) {
                    enqueue_git_bg(gp, [gp, st, alive, host, tok]() {
                        core::GitHostAccount acct;
                        std::string err;
                        const bool ok = core::verify_git_host_token(host, tok, acct, err);
                        post_to_ui(gp, [st, alive, host, ok, acct, err](IdeGitPanelState& s) {
                            if (!alive->load(std::memory_order_acquire)) return;
                            if (!ok) {
                                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, err.c_str());
                                return;
                            }
                            if (host == core::GitHostKind::Gitee) st->store.gitee = acct;
                            else st->store.github = acct;
                            std::string serr;
                            (void)core::save_git_accounts(st->store, &serr);
                            st->sync_labels();
                            // 自动回填空的 Git 身份
                            if (st->ed_name && (!alg_widget_get_text(st->ed_name) || !alg_widget_get_text(st->ed_name)[0])) {
                                alg_widget_set_text(st->ed_name, acct.username.c_str());
                            }
                            if (st->ed_email && !acct.email.empty() &&
                                (!alg_widget_get_text(st->ed_email) || !alg_widget_get_text(st->ed_email)[0])) {
                                alg_widget_set_text(st->ed_email, acct.email.c_str());
                            }
                            if (st->lbl_msg) {
                                const std::string ok_s = std::string("登录成功：@") + acct.username + "（已加密保存）";
                                alg_widget_set_text(st->lbl_msg, ok_s.c_str());
                            }
                            if (s.app) refresh_git_panel_status(*s.app, false);
                        });
                    });
                }
            }
        },
        show);
}

std::unique_ptr<DialogSession> open_git_publish_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        { "type": "label", "class": "dlg-section", "text": "将当前工程一键发布到云端 Git 仓库" },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "托管平台：", "style": { "width": "76px" } },
            { "type": "combo_box", "id": "gp_host", "class": "dlg-combo", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "账号配置…", "command": "accounts", "style": { "width": "84px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "仓库名称：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "gp_name", "class": "dlg-input", "style": { "flex": "1", "placeholder": "例如 MyEasyApp" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "仓库简介：", "style": { "width": "76px" } },
            { "type": "edit_box", "id": "gp_desc", "class": "dlg-input", "style": { "flex": "1", "placeholder": "使用易镜 (OpenEasy) 开发的工程" } }
          ]
        },
        { "type": "check_box", "id": "gp_priv", "class": "dlg-check", "checked": true, "text": "创建为私有仓库（仅自己可见）" },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "gp_msg", "class": "dlg-hint", "text": "将自动初始化仓库、生成 .gitignore、首次提交并推送。", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "一键发布", "command": "publish", "style": { "width": "92px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "68px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        std::vector<std::string> hosts = {
            "Gitee（码云）",
            "GitHub",
            "同时发布到 Gitee + GitHub（一键双远程）",
        };
        alg_widget cb_host = 0, ed_name = 0, ed_desc = 0, chk_priv = 0, lbl_msg = 0;
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "发布工程到 GitHub / Gitee", 560, 290, false, kJson,
        [st](DialogSession& sess) {
            st->cb_host = sess.find("gp_host");
            st->ed_name = sess.find("gp_name");
            st->ed_desc = sess.find("gp_desc");
            st->chk_priv = sess.find("gp_priv");
            st->lbl_msg = sess.find("gp_msg");
            if (st->cb_host) {
                const alg_item_model hm = make_string_vec_model(&st->hosts);
                algui_combo_box_set_model(st->cb_host, &hm);
                algui_combo_box_set_selected(st->cb_host, 0);
            }
            if (st->app && st->ed_name) {
                std::string def_name = st->app->project_doc.raw.userInfo.programName;
                if (def_name.empty() && !st->app->project_doc.path_utf8.empty()) {
                    def_name = core::fs_path_to_utf8(core::utf8_to_fs_path(st->app->project_doc.path_utf8).stem());
                }
                if (def_name.empty()) def_name = "EasyProject";
                alg_widget_set_text(st->ed_name, def_name.c_str());
            }
            sess.cleanup = [st]() {
                st->alive->store(false, std::memory_order_release);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) { sess.request_close(); return; }
            if (std::strcmp(cmd, "accounts") == 0 && st->app) {
                (void)open_git_accounts_dialog(*st->app, true);
                return;
            }
            if (std::strcmp(cmd, "publish") != 0 || !st->app) return;
            const std::string wd = core::resolve_project_git_workdir(st->app->project_doc.path_utf8);
            if (wd.empty()) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先保存当前工程，再执行发布。");
                return;
            }
            const int mode = st->cb_host ? algui_combo_box_selected(st->cb_host) : 0;
            const bool want_gitee = (mode == 0 || mode == 2);
            const bool want_gh = (mode == 1 || mode == 2);
            const auto accts = core::load_git_accounts();
            if (want_gitee && !accts.gitee.connected) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先点击「账号配置…」登录 Gitee 账号。");
                return;
            }
            if (want_gh && !accts.github.connected) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先点击「账号配置…」登录 GitHub 账号。");
                return;
            }
            const char* nm_c = st->ed_name ? alg_widget_get_text(st->ed_name) : "";
            const char* ds_c = st->ed_desc ? alg_widget_get_text(st->ed_desc) : "";
            const std::string repo_name = nm_c ? nm_c : "";
            const std::string desc = ds_c ? ds_c : "";
            const bool priv = st->chk_priv ? (algui_check_box_is_checked(st->chk_priv) != 0) : true;
            if (repo_name.empty()) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请输入仓库名称。");
                return;
            }
            if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在创建云端仓库并推送代码…");
            auto gp = st->app->git_panel;
            auto alive = st->alive;
            if (!gp) return;

            enqueue_git_bg(gp, [gp, st, alive, wd, accts, want_gitee, want_gh, repo_name, desc, priv]() {
                std::string err;
                core::GitRemoteRepo r_gitee, r_gh;
                if (want_gitee && !core::create_git_host_repo(accts.gitee, repo_name, desc, priv, r_gitee, err)) {
                    post_to_ui(gp, [st, alive, err](IdeGitPanelState&) {
                        if (alive->load(std::memory_order_acquire) && st->lbl_msg)
                            alg_widget_set_text(st->lbl_msg, ("Gitee 建库失败：" + err).c_str());
                    });
                    return;
                }
                if (want_gh && !core::create_git_host_repo(accts.github, repo_name, desc, priv, r_gh, err)) {
                    post_to_ui(gp, [st, alive, err](IdeGitPanelState&) {
                        if (alive->load(std::memory_order_acquire) && st->lbl_msg)
                            alg_widget_set_text(st->lbl_msg, ("GitHub 建库失败：" + err).c_str());
                    });
                    return;
                }

                // 初始化仓库 & 首次提交（若尚未初始化/提交）
                auto q = core::git_query_status(wd);
                std::string repo_root = q.is_repo ? q.repo_root : wd;
                if (!q.is_repo) {
                    const auto ir = core::git_init_repo(wd, true, "main");
                    if (!ir.ok) {
                        post_to_ui(gp, [st, alive, ir](IdeGitPanelState&) {
                            if (alive->load(std::memory_order_acquire) && st->lbl_msg)
                                alg_widget_set_text(st->lbl_msg, ir.summary.c_str());
                        });
                        return;
                    }
                    q = core::git_query_status(wd);
                    repo_root = q.repo_root.empty() ? wd : q.repo_root;
                }
                if (q.user_name.empty() || q.user_email.empty()) {
                    const auto& primary_acct = want_gitee ? accts.gitee : accts.github;
                    const std::string em = !primary_acct.email.empty()
                        ? primary_acct.email : (primary_acct.username + "@users.noreply.easylens");
                    (void)core::git_set_identity(repo_root, false, primary_acct.username, em);
                }
                if (!q.has_commits) {
                    (void)core::git_stage_all(repo_root);
                    const auto cr = core::git_commit(repo_root, "Initial commit via EasyLens");
                    if (!cr.ok) {
                        post_to_ui(gp, [st, alive, cr](IdeGitPanelState&) {
                            if (alive->load(std::memory_order_acquire) && st->lbl_msg)
                                alg_widget_set_text(st->lbl_msg, cr.summary.c_str());
                        });
                        return;
                    }
                    q = core::git_query_status(repo_root);
                }
                const std::string br = q.branch.empty() ? "main" : q.branch;
                std::string summary;
                bool all_ok = true;
                if (want_gitee && want_gh) {
                    (void)core::git_set_remote(repo_root, "origin", r_gitee.clone_url);
                    (void)core::git_set_remote(repo_root, "github", r_gh.clone_url);
                    const auto pr = core::git_push_all_remotes(repo_root, br, [&accts](std::string_view u) {
                        return core::resolve_git_credential_for_url(accts, u);
                    });
                    all_ok = pr.ok;
                    summary = pr.ok ? ("双远程发布成功：" + r_gitee.html_url + " + " + r_gh.html_url) : pr.summary;
                } else {
                    const auto& target = want_gitee ? r_gitee : r_gh;
                    (void)core::git_set_remote(repo_root, "origin", target.clone_url);
                    const auto cred = core::resolve_git_credential_for_url(accts, target.clone_url);
                    const auto pr = core::git_push(repo_root, "origin", br, true, cred);
                    all_ok = pr.ok;
                    summary = pr.ok ? ("发布成功：" + target.html_url) : pr.summary;
                }

                post_to_ui(gp, [st, alive, all_ok, summary](IdeGitPanelState& s) {
                    if (alive->load(std::memory_order_acquire) && st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg, summary.c_str());
                    }
                    if (s.app) {
                        log_out(*s.app, all_ok ? ALG_CONSOLE_INFO : ALG_CONSOLE_ERROR, "[Git] " + summary);
                        show_ide_toast(*s.app, all_ok ? "已发布到远程仓库" : "推送失败，请查看输出", all_ok ? 1 : 3);
                        refresh_git_panel_status(*s.app, true);
                    }
                });
            });
        },
        show);
}

std::unique_ptr<DialogSession> open_git_clone_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "云端仓库：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gc_filter", "class": "dlg-input", "style": { "flex": "1", "placeholder": "筛选我的 GitHub / Gitee 仓库..." } },
            { "type": "button", "class": "dlg-btn", "text": "刷新列表", "command": "reload_repos", "style": { "width": "74px" } },
            { "type": "button", "class": "dlg-btn", "text": "账号…", "command": "accounts", "style": { "width": "60px" } }
          ]
        },
        { "type": "list_view", "id": "gc_list", "class": "dlg-list", "style": { "flex": "1" } },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "仓库地址：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gc_url", "class": "dlg-input", "style": { "flex": "1" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "本地目录：", "style": { "width": "72px" } },
            { "type": "edit_box", "id": "gc_dir", "class": "dlg-input", "style": { "flex": "1", "placeholder": "选择存放克隆工程的本地目录" } },
            { "type": "button", "class": "dlg-btn", "text": "浏览…", "command": "browse", "style": { "width": "66px" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "gc_msg", "class": "dlg-hint", "text": "选中云端仓库或粘贴 Git URL，克隆完成后自动打开工程。", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "克隆并打开", "command": "clone", "style": { "width": "96px" } },
            { "type": "button", "class": "dlg-btn", "text": "取消", "command": "cancel", "style": { "width": "66px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        std::vector<core::GitRemoteRepo> all_repos;
        std::vector<size_t> visible_indices;
        alg_widget ed_filter = 0, lv = 0, ed_url = 0, ed_dir = 0, lbl_msg = 0;

        void refilter() {
            if (!lv) return;
            const char* fc = ed_filter ? alg_widget_get_text(ed_filter) : "";
            std::string q = fc ? fc : "";
            for (char& c : q) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            visible_indices.clear();
            algui::ListView view(lv);
            view.clear_rows();
            for (size_t i = 0; i < all_repos.size(); ++i) {
                const auto& r = all_repos[i];
                if (!q.empty()) {
                    std::string hay = r.full_name + " " + r.description;
                    for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    if (hay.find(q) == std::string::npos) continue;
                }
                visible_indices.push_back(i);
                const char* cells[4] = {
                    core::git_host_display_name(r.host),
                    r.full_name.c_str(),
                    r.is_private ? "私有" : "公开",
                    r.description.c_str(),
                };
                algui_list_view_add_row(lv, cells, 4);
            }
        }
    };
    auto* st = new State{&app};

    auto trigger_fetch_repos = [st]() {
        if (!st->app || !st->app->git_panel) return;
        const auto accts = core::load_git_accounts();
        if (!accts.gitee.connected && !accts.github.connected) {
            if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "未登录 GitHub/Gitee，可直接粘贴 URL 克隆，或点击「账号…」登录。");
            return;
        }
        if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在加载我的云端仓库列表…");
        auto gp = st->app->git_panel;
        auto alive = st->alive;
        enqueue_git_bg(gp, [gp, st, alive, accts]() {
            std::vector<core::GitRemoteRepo> merged;
            std::string err1, err2;
            if (accts.gitee.connected) {
                std::vector<core::GitRemoteRepo> g_repos;
                if (core::list_git_host_repos(accts.gitee, g_repos, err1)) {
                    merged.insert(merged.end(), g_repos.begin(), g_repos.end());
                }
            }
            if (accts.github.connected) {
                std::vector<core::GitRemoteRepo> gh_repos;
                if (core::list_git_host_repos(accts.github, gh_repos, err2)) {
                    merged.insert(merged.end(), gh_repos.begin(), gh_repos.end());
                }
            }
            post_to_ui(gp, [st, alive, merged = std::move(merged), err1, err2](IdeGitPanelState&) mutable {
                if (!alive->load(std::memory_order_acquire)) return;
                st->all_repos = std::move(merged);
                st->refilter();
                if (st->lbl_msg) {
                    if (!st->all_repos.empty()) {
                        const std::string m = "已加载 " + std::to_string(st->all_repos.size()) + " 个云端仓库，点选后即可克隆。";
                        alg_widget_set_text(st->lbl_msg, m.c_str());
                    } else {
                        const std::string e = !err1.empty() ? err1 : (!err2.empty() ? err2 : "未找到云端仓库");
                        alg_widget_set_text(st->lbl_msg, e.c_str());
                    }
                }
            });
        });
    };

    return open_inline_decl_dialog(
        app, "从 GitHub / Gitee 克隆工程", 740, 480, true, kJson,
        [st, trigger_fetch_repos](DialogSession& sess) {
            st->ed_filter = sess.find("gc_filter");
            st->lv = sess.find("gc_list");
            st->ed_url = sess.find("gc_url");
            if (st->ed_url) {
                algui_edit_box_set_placeholder(st->ed_url, "https://gitee.com/user/repo.git 或 https://github.com/user/repo.git");
            }
            st->ed_dir = sess.find("gc_dir");
            st->lbl_msg = sess.find("gc_msg");
            if (st->lv) {
                const float widths[4] = {64.0f, 220.0f, 52.0f, 0.0f};
                const char* titles[4] = {"平台", "仓库", "权限", "简介"};
                algui_list_view_set_columns(st->lv, widths, titles, 4);
                algui_list_view_set_view_mode(st->lv, ALG_LIST_VIEW_REPORT);
                algui_list_view_on_select(st->lv, [](alg_widget, int32_t row, void* u) {
                    auto* s = static_cast<State*>(u);
                    if (!s || row < 0 || static_cast<size_t>(row) >= s->visible_indices.size()) return;
                    const auto& r = s->all_repos[s->visible_indices[static_cast<size_t>(row)]];
                    if (s->ed_url) alg_widget_set_text(s->ed_url, r.clone_url.c_str());
                }, st);
            }
            if (st->ed_filter) {
                algui_edit_box_on_change(st->ed_filter, [](alg_widget, void* u) {
                    static_cast<State*>(u)->refilter();
                }, st);
            }
            if (st->ed_dir && st->app) {
                const std::string def_dir = resolve_ide_file_dialog_dir(*st->app, ALGUI_FILE_DLG_OPEN);
                if (!def_dir.empty()) alg_widget_set_text(st->ed_dir, def_dir.c_str());
            }
            sess.cleanup = [st]() {
                st->alive->store(false, std::memory_order_release);
                delete st;
            };
            trigger_fetch_repos();
        },
        [st, trigger_fetch_repos](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) { sess.request_close(); return; }
            if (std::strcmp(cmd, "reload_repos") == 0) { trigger_fetch_repos(); return; }
            if (std::strcmp(cmd, "accounts") == 0 && st->app) {
                (void)open_git_accounts_dialog(*st->app, true);
                return;
            }
            if (std::strcmp(cmd, "browse") == 0 && st->app) {
                std::string picked;
                if (pick_native_folder(*st->app, "选择克隆目标目录", picked) && st->ed_dir) {
                    alg_widget_set_text(st->ed_dir, picked.c_str());
                }
                return;
            }
            if (std::strcmp(cmd, "clone") != 0 || !st->app || !st->app->git_panel) return;
            const char* url_c = st->ed_url ? alg_widget_get_text(st->ed_url) : "";
            const char* dir_c = st->ed_dir ? alg_widget_get_text(st->ed_dir) : "";
            const std::string url = url_c ? url_c : "";
            const std::string base_dir = dir_c ? dir_c : "";
            if (url.empty() || base_dir.empty()) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请填写仓库地址与本地目标目录。");
                return;
            }
            // 从 URL 推导子文件夹名
            std::string repo_slug = url;
            while (!repo_slug.empty() && (repo_slug.back() == '/' || repo_slug.back() == '\\')) repo_slug.pop_back();
            const size_t sl = repo_slug.find_last_of("/:");
            if (sl != std::string::npos) repo_slug = repo_slug.substr(sl + 1);
            if (repo_slug.ends_with(".git")) repo_slug.resize(repo_slug.size() - 4);
            if (repo_slug.empty()) repo_slug = "cloned_project";
            const std::string dest = core::fs_path_to_utf8(
                core::utf8_to_fs_path(base_dir) / core::utf8_to_fs_path(repo_slug));

            if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, ("正在克隆到 " + dest + " …").c_str());
            const auto accts = core::load_git_accounts();
            const auto cred = core::resolve_git_credential_for_url(accts, url);
            auto gp = st->app->git_panel;
            auto alive = st->alive;
            enqueue_git_bg(gp, [gp, st, alive, url, dest, cred]() {
                const auto r = core::git_clone(url, dest, cred);
                // 克隆成功后自动查找 *.eproj 或 *.e
                std::string found_proj;
                if (r.ok) {
                    std::error_code ec;
                    for (const auto& entry : fs::directory_iterator(core::utf8_to_fs_path(dest), ec)) {
                        if (ec || !entry.is_regular_file(ec)) continue;
                        std::string ext = core::fs_path_to_utf8(entry.path().extension());
                        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (ext == ".eproj") { found_proj = core::fs_path_to_utf8(entry.path()); break; }
                        if (ext == ".e" && found_proj.empty()) found_proj = core::fs_path_to_utf8(entry.path());
                    }
                }
                post_to_ui(gp, [st, alive, r, dest, found_proj](IdeGitPanelState& s) {
                    if (alive->load(std::memory_order_acquire) && st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg, r.ok ? ("克隆成功：" + dest).c_str() : r.summary.c_str());
                    }
                    if (!s.app) return;
                    show_ide_toast(*s.app, r.ok ? "克隆仓库完成" : r.summary.c_str(), r.ok ? 1 : 3);
                    if (r.ok && !found_proj.empty()) {
                        request_open_eproject(*s.app, found_proj, /*prompt_trust=*/true);
                    }
                });
            });
        },
        show);
}

std::unique_ptr<DialogSession> open_git_submit_pkg_dialog(IdeApp& app, bool show) {
    static constexpr const char* kJson = R"json({
  "children": [
    {
      "type": "column",
      "class": "dlg-root",
      "children": [
        { "type": "label", "class": "dlg-section", "text": "上传开源工程或成品模块 (.ec) 至社区包管理审核（自动提 PR）" },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "投稿平台：", "style": { "width": "78px" } },
            { "type": "combo_box", "id": "sp_host", "class": "dlg-combo", "style": { "width": "138px" } },
            { "type": "label", "class": "dlg-label", "text": "投稿类型：", "style": { "width": "74px" } },
            { "type": "combo_box", "id": "sp_kind", "class": "dlg-combo", "style": { "flex": "1" } },
            { "type": "button", "class": "dlg-btn", "text": "账号…", "command": "accounts", "style": { "width": "60px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "包标识 ID：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_id", "class": "dlg-input", "style": { "flex": "1", "placeholder": "英文小写，如 http-helper" } },
            { "type": "label", "class": "dlg-label", "text": "展示名称：", "style": { "width": "74px" } },
            { "type": "edit_box", "id": "sp_display", "class": "dlg-input", "style": { "flex": "1", "placeholder": "中文名称" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "版本号：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_ver", "class": "dlg-input", "style": { "width": "104px", "placeholder": "1.0.0" } },
            { "type": "label", "class": "dlg-label", "text": "分类：", "style": { "width": "46px" } },
            { "type": "edit_box", "id": "sp_cat", "class": "dlg-input", "style": { "width": "92px", "placeholder": "工具/网络/界面" } },
            { "type": "label", "class": "dlg-label", "text": "协议：", "style": { "width": "46px" } },
            { "type": "edit_box", "id": "sp_lic", "class": "dlg-input", "style": { "flex": "1", "placeholder": "MIT / MPL-2.0 / Proprietary" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "包简介：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_desc", "class": "dlg-input", "style": { "flex": "1", "placeholder": "简要说明功能、依赖支持库与使用方式" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "源仓库地址：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_repo", "class": "dlg-input", "style": { "flex": "1", "placeholder": "https://github.com/you/your-repo.git（必须为公开仓库）" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "锁定 Commit：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_commit", "class": "dlg-input", "style": { "flex": "1", "placeholder": "40 位 Git Commit SHA（防止审核后被强推篡改）" } },
            { "type": "label", "class": "dlg-label", "text": "入口路径：", "style": { "width": "70px" } },
            { "type": "edit_box", "id": "sp_entry", "class": "dlg-input", "style": { "width": "148px", "placeholder": "app.eproj 或 dist/a.ec" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "成品直链：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_art_url", "class": "dlg-input", "style": { "flex": "1", "placeholder": "成品模块(.ec/.zip)必填：Release 附件直链或 raw 固定提交链接" } },
            { "type": "button", "class": "dlg-btn", "text": "选本地.ec算Hash", "command": "pick_ec", "style": { "width": "116px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "SHA-256：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_sha", "class": "dlg-input", "style": { "flex": "1", "placeholder": "64 位大写 SHA-256（选择本地 .ec/.zip 后自动计算并校验）" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "AI 技能：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_skill_url", "class": "dlg-input", "style": { "flex": "1", "placeholder": "可选：随包附带的 SKILL.md 直链（纯 AI 技能包必填，安装后 AI 立即可用）" } },
            { "type": "button", "class": "dlg-btn", "text": "选 SKILL.md", "command": "pick_skill", "style": { "width": "116px" } }
          ]
        },
        {
          "type": "row",
          "class": "dlg-row",
          "children": [
            { "type": "label", "class": "dlg-label", "text": "目标注册表：", "style": { "width": "78px" } },
            { "type": "edit_box", "id": "sp_reg", "class": "dlg-input", "style": { "flex": "1", "placeholder": "AlongsCode/OpenEasy-Registry" } }
          ]
        },
        { "type": "box", "class": "dlg-sep" },
        {
          "type": "row",
          "class": "dlg-footer-split",
          "children": [
            { "type": "label", "id": "sp_msg", "class": "dlg-hint", "text": "自动 Fork 注册表仓并提审核 PR；仅使用个人令牌，无需官方写权限。", "style": { "flex": "1" } },
            { "type": "button", "id": "sp_open_pr", "class": "dlg-btn", "text": "打开 PR", "command": "open_pr", "style": { "width": "74px" } },
            { "type": "button", "class": "dlg-btn-primary", "text": "自动提交 PR 审核", "command": "submit", "style": { "width": "126px" } },
            { "type": "button", "class": "dlg-btn", "text": "关闭", "command": "cancel", "style": { "width": "64px" } }
          ]
        }
      ]
    }
  ]
})json";

    struct State {
        IdeApp* app = nullptr;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        std::vector<std::string> hosts = {"GitHub", "Gitee（码云）"};
        std::vector<std::string> kinds = {
            "开源源码工程 (e26 · 拉取可编译)",
            "开源源码模块 (e26/源码 · 可引用编译)",
            "成品模块 (.ec · SHA-256强校验)",
            "EDK 原生支持库 (源码/发布包)",
            "AI 技能包 (SKILL.md · 供 AI 助手加载)",
        };
        std::vector<std::string> kind_keys = {"source-project", "source-module", "compiled-module", "edk-lib", "ai-skill"};
        alg_widget cb_host = 0, cb_kind = 0, ed_id = 0, ed_display = 0, ed_ver = 0, ed_cat = 0, ed_lic = 0;
        alg_widget ed_desc = 0, ed_repo = 0, ed_commit = 0, ed_entry = 0, ed_art_url = 0, ed_sha = 0, ed_skill_url = 0, ed_reg = 0;
        alg_widget lbl_msg = 0, btn_open_pr = 0;
        uint64_t   artifact_size = 0;
        std::string skill_sha256;
        std::string last_pr_url;
    };
    auto* st = new State{&app};

    return open_inline_decl_dialog(
        app, "提交仓库 / 成品模块 / AI 技能至社区包管理审核", 700, 530, true, kJson,
        [st](DialogSession& sess) {
            st->cb_host      = sess.find("sp_host");
            st->cb_kind      = sess.find("sp_kind");
            st->ed_id        = sess.find("sp_id");
            st->ed_display   = sess.find("sp_display");
            st->ed_ver       = sess.find("sp_ver");
            st->ed_cat       = sess.find("sp_cat");
            st->ed_lic       = sess.find("sp_lic");
            st->ed_desc      = sess.find("sp_desc");
            st->ed_repo      = sess.find("sp_repo");
            st->ed_commit    = sess.find("sp_commit");
            st->ed_entry     = sess.find("sp_entry");
            st->ed_art_url   = sess.find("sp_art_url");
            st->ed_sha       = sess.find("sp_sha");
            st->ed_skill_url = sess.find("sp_skill_url");
            st->ed_reg       = sess.find("sp_reg");
            st->lbl_msg      = sess.find("sp_msg");
            st->btn_open_pr  = sess.find("sp_open_pr");
            if (st->btn_open_pr) alg_widget_set_visible(st->btn_open_pr, 0);

            if (st->cb_host) {
                const alg_item_model hm = make_string_vec_model(&st->hosts);
                algui_combo_box_set_model(st->cb_host, &hm);
                algui_combo_box_set_selected(st->cb_host, 0);
            }
            if (st->cb_kind) {
                const alg_item_model km = make_string_vec_model(&st->kinds);
                algui_combo_box_set_model(st->cb_kind, &km);
                algui_combo_box_set_selected(st->cb_kind, 0);
            }
            if (st->ed_ver) alg_widget_set_text(st->ed_ver, "1.0.0");
            if (st->ed_cat) alg_widget_set_text(st->ed_cat, "工具");
            if (st->ed_lic) alg_widget_set_text(st->ed_lic, "MIT");
            if (st->ed_reg) {
                const std::string def_reg = std::string(core::kDefaultRegistryOwner) + "/" + core::kDefaultRegistryRepo;
                alg_widget_set_text(st->ed_reg, def_reg.c_str());
            }

            if (st->app) {
                std::string proj_name = st->app->project_doc.raw.userInfo.programName;
                if (proj_name.empty() && !st->app->project_doc.path_utf8.empty()) {
                    proj_name = core::fs_path_to_utf8(core::utf8_to_fs_path(st->app->project_doc.path_utf8).stem());
                }
                if (st->ed_display && !proj_name.empty()) alg_widget_set_text(st->ed_display, proj_name.c_str());
                const std::string slug = core::sanitize_registry_pkg_id(proj_name);
                if (st->ed_id && !slug.empty()) alg_widget_set_text(st->ed_id, slug.c_str());
                if (st->ed_entry && !st->app->project_doc.path_utf8.empty()) {
                    const std::string fn = core::fs_path_to_utf8(core::utf8_to_fs_path(st->app->project_doc.path_utf8).filename());
                    alg_widget_set_text(st->ed_entry, fn.c_str());
                }
                if (st->app->git_panel && st->app->git_panel->status.is_repo) {
                    const auto& gs = st->app->git_panel->status;
                    if (st->ed_commit && !gs.head_commit.empty()) alg_widget_set_text(st->ed_commit, gs.head_commit.c_str());
                    if (!gs.remotes.empty() && st->ed_repo) {
                        alg_widget_set_text(st->ed_repo, gs.remotes.front().push_url.c_str());
                        if (st->cb_host && gs.remotes.front().host == core::GitHostKind::Gitee) {
                            algui_combo_box_set_selected(st->cb_host, 1);
                        }
                        // 若仓库根目录存在 SKILL.md，自动推导不可变 raw 链接并预计算 SHA-256
                        std::error_code ec;
                        const fs::path sk_path = core::utf8_to_fs_path(gs.repo_root) / "SKILL.md";
                        if (fs::is_regular_file(sk_path, ec) && !ec) {
                            const std::string sk_raw = core::derive_immutable_raw_url(
                                gs.remotes.front().push_url, gs.head_commit, "SKILL.md");
                            if (!sk_raw.empty() && st->ed_skill_url) {
                                alg_widget_set_text(st->ed_skill_url, sk_raw.c_str());
                            }
                            std::string sk_hex, sk_err;
                            uint64_t sk_sz = 0;
                            if (core::compute_file_sha256_hex(core::fs_path_to_utf8(sk_path), sk_hex, sk_sz, sk_err)) {
                                st->skill_sha256 = sk_hex;
                            }
                        }
                    }
                    if (!gs.files.empty() || gs.ahead > 0) {
                        if (st->lbl_msg) {
                            alg_widget_set_text(st->lbl_msg, "提示：检测到本地有未提交或未推送的改动，建议先提交并推送后再提交审核。");
                        }
                    }
                }
            }

            sess.cleanup = [st]() {
                st->alive->store(false, std::memory_order_release);
                delete st;
            };
        },
        [st](DialogSession& sess, const char* cmd, const char*) {
            if (std::strcmp(cmd, "cancel") == 0) { sess.request_close(); return; }
            if (std::strcmp(cmd, "accounts") == 0 && st->app) {
                (void)open_git_accounts_dialog(*st->app, true);
                return;
            }
            if (std::strcmp(cmd, "open_pr") == 0) {
                if (!st->last_pr_url.empty()) open_url_in_browser(st->last_pr_url.c_str());
                return;
            }
            if (std::strcmp(cmd, "pick_ec") == 0) {
#ifdef _WIN32
                wchar_t buf[MAX_PATH]{};
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.lpstrFilter = L"易模块与归档 (*.ec;*.zip)\0*.ec;*.zip\0所有文件 (*.*)\0*.*\0";
                ofn.lpstrFile = buf;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrTitle = L"选择成品模块 (.ec) 或发布压缩包 (.zip) 计算 SHA-256";
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (::GetOpenFileNameW(&ofn)) {
                    const std::string picked = core::fs_path_to_utf8(fs::path(buf));
                    std::string hex, err;
                    uint64_t fsz = 0;
                    if (core::compute_file_sha256_hex(picked, hex, fsz, err)) {
                        st->artifact_size = fsz;
                        if (st->ed_sha) alg_widget_set_text(st->ed_sha, hex.c_str());
                        if (st->cb_kind) algui_combo_box_set_selected(st->cb_kind, 2);
                        // 若该文件位于当前仓库内，自动填入相对路径并推导不可变 raw 链接
                        if (st->app && st->app->git_panel && st->app->git_panel->status.is_repo) {
                            std::error_code ec;
                            const fs::path rel = fs::relative(fs::path(buf), core::utf8_to_fs_path(st->app->git_panel->status.repo_root), ec);
                            if (!ec && !rel.empty() && !rel.string().starts_with("..")) {
                                std::string rel_s = core::fs_path_to_utf8(rel);
                                for (char& c : rel_s) if (c == '\\') c = '/';
                                if (st->ed_entry) alg_widget_set_text(st->ed_entry, rel_s.c_str());
                                const char* rc = st->ed_repo ? alg_widget_get_text(st->ed_repo) : "";
                                const char* cc = st->ed_commit ? alg_widget_get_text(st->ed_commit) : "";
                                std::string rurl = rc ? rc : "";
                                std::string csha = cc ? cc : "";
                                if (rurl.ends_with(".git")) rurl.resize(rurl.size() - 4);
                                if (st->ed_art_url && !csha.empty()) {
                                    if (rurl.starts_with("https://github.com/")) {
                                        const std::string raw = "https://raw.githubusercontent.com/" + rurl.substr(19) + "/" + csha + "/" + rel_s;
                                        alg_widget_set_text(st->ed_art_url, raw.c_str());
                                    } else if (rurl.starts_with("https://gitee.com/")) {
                                        const std::string raw = rurl + "/raw/" + csha + "/" + rel_s;
                                        alg_widget_set_text(st->ed_art_url, raw.c_str());
                                    }
                                }
                            }
                        }
                        if (st->lbl_msg) {
                            const std::string ok_m = "已计算 SHA-256（大小 " + std::to_string(fsz) + " B），确认已推送到仓库后即可提交 PR。";
                            alg_widget_set_text(st->lbl_msg, ok_m.c_str());
                        }
                    } else if (st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg, ("计算 SHA-256 失败：" + err).c_str());
                    }
                }
#endif
                return;
            }
            if (std::strcmp(cmd, "pick_skill") == 0) {
#ifdef _WIN32
                wchar_t buf[MAX_PATH]{};
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.lpstrFilter = L"AI 技能规范 (SKILL.md;*.md)\0SKILL.md;*.md\0所有文件 (*.*)\0*.*\0";
                ofn.lpstrFile = buf;
                ofn.nMaxFile = MAX_PATH;
                ofn.lpstrTitle = L"选择模块或独立的 AI 技能文档 (SKILL.md)";
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (::GetOpenFileNameW(&ofn)) {
                    const std::string picked = core::fs_path_to_utf8(fs::path(buf));
                    std::string hex, err;
                    uint64_t fsz = 0;
                    if (core::compute_file_sha256_hex(picked, hex, fsz, err)) {
                        st->skill_sha256 = hex;
                        if (st->app && st->app->git_panel && st->app->git_panel->status.is_repo) {
                            std::error_code ec;
                            const fs::path rel = fs::relative(fs::path(buf), core::utf8_to_fs_path(st->app->git_panel->status.repo_root), ec);
                            if (!ec && !rel.empty() && !rel.string().starts_with("..")) {
                                std::string rel_s = core::fs_path_to_utf8(rel);
                                for (char& c : rel_s) if (c == '\\') c = '/';
                                const char* rc = st->ed_repo ? alg_widget_get_text(st->ed_repo) : "";
                                const char* cc = st->ed_commit ? alg_widget_get_text(st->ed_commit) : "";
                                const std::string raw = core::derive_immutable_raw_url(rc ? rc : "", cc ? cc : "", rel_s);
                                if (!raw.empty() && st->ed_skill_url) {
                                    alg_widget_set_text(st->ed_skill_url, raw.c_str());
                                }
                                if (st->cb_kind && algui_combo_box_selected(st->cb_kind) == 4 && st->ed_entry) {
                                    alg_widget_set_text(st->ed_entry, rel_s.c_str());
                                }
                            }
                        }
                        if (st->lbl_msg) {
                            const std::string ok_m = "已选定 SKILL.md（SHA-256: " + hex.substr(0, 12) + "…），用户安装后 AI 助手将自动加载。";
                            alg_widget_set_text(st->lbl_msg, ok_m.c_str());
                        }
                    } else if (st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg, ("读取 SKILL.md 失败：" + err).c_str());
                    }
                }
#endif
                return;
            }
            if (std::strcmp(cmd, "submit") != 0 || !st->app || !st->app->git_panel) return;

            auto get_txt = [](alg_widget w) -> std::string {
                const char* s = w ? alg_widget_get_text(w) : nullptr;
                return s ? std::string(s) : std::string{};
            };
            const int host_idx = st->cb_host ? algui_combo_box_selected(st->cb_host) : 0;
            const int kind_idx = st->cb_kind ? algui_combo_box_selected(st->cb_kind) : 0;
            const auto accts = core::load_git_accounts();
            const core::GitHostAccount acct = (host_idx == 1) ? accts.gitee : accts.github;
            if (!acct.connected) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先点击「账号…」登录对应的 GitHub 或 Gitee 账号。");
                return;
            }

            core::GitRegistrySubmission sub;
            sub.id            = core::sanitize_registry_pkg_id(get_txt(st->ed_id));
            sub.display_name  = get_txt(st->ed_display);
            sub.kind          = (kind_idx >= 0 && static_cast<size_t>(kind_idx) < st->kind_keys.size())
                                    ? st->kind_keys[static_cast<size_t>(kind_idx)] : "source-project";
            sub.version       = get_txt(st->ed_ver);
            sub.category      = get_txt(st->ed_cat);
            sub.license       = get_txt(st->ed_lic);
            sub.description   = get_txt(st->ed_desc);
            sub.repo_url      = get_txt(st->ed_repo);
            sub.commit_sha    = get_txt(st->ed_commit);
            sub.entry_path    = get_txt(st->ed_entry);
            sub.artifact_url  = get_txt(st->ed_art_url);
            sub.artifact_sha256 = get_txt(st->ed_sha);
            sub.artifact_size = st->artifact_size;
            sub.skill_url     = get_txt(st->ed_skill_url);
            sub.skill_sha256  = st->skill_sha256;
            if (sub.kind == "ai-skill" && sub.skill_url.empty() && !sub.repo_url.empty() && !sub.commit_sha.empty()) {
                sub.skill_url = core::derive_immutable_raw_url(
                    sub.repo_url, sub.commit_sha, sub.entry_path.empty() ? "SKILL.md" : sub.entry_path);
            }
            sub.host          = acct.kind;
            sub.owner         = acct.username;
            const std::string reg_spec = get_txt(st->ed_reg);
            if (const size_t sl = reg_spec.find('/'); sl != std::string::npos && sl > 0 && sl + 1 < reg_spec.size()) {
                sub.registry_owner = reg_spec.substr(0, sl);
                sub.registry_repo  = reg_spec.substr(sl + 1);
            }
            if (sub.display_name.empty()) sub.display_name = sub.id;

            if (sub.id.empty() || sub.version.empty() || sub.repo_url.empty()) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请填写包标识 ID、版本号与公开源仓库地址。");
                return;
            }
            if (sub.kind == "compiled-module" && (sub.artifact_url.empty() || sub.artifact_sha256.size() != 64)) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "成品模块投稿必须提供下载直链和 64 位 SHA-256（可点「选本地.ec算Hash」）。");
                return;
            }
            if (sub.kind == "ai-skill" && sub.skill_url.empty() && sub.commit_sha.size() < 7) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "AI 技能包投稿必须填写 SKILL.md 直链或锁定 Commit SHA（可点「选 SKILL.md」）。");
                return;
            }
            if (sub.kind != "compiled-module" && sub.kind != "ai-skill" && sub.commit_sha.size() < 7) {
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "源码投稿必须锁定 Commit SHA，请先提交并推送后再投稿。");
                return;
            }

            if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在自动 Fork 注册表仓、写入清单并创建审核 PR…");
            auto gp = st->app->git_panel;
            auto alive = st->alive;
            enqueue_git_bg(gp, [gp, st, alive, acct, sub]() {
                std::string pr_url, err;
                const bool ok = core::submit_registry_pr(acct, sub, pr_url, err);
                post_to_ui(gp, [st, alive, ok, pr_url, err](IdeGitPanelState& s) {
                    if (!alive->load(std::memory_order_acquire)) return;
                    if (ok) {
                        st->last_pr_url = pr_url;
                        if (st->btn_open_pr) alg_widget_set_visible(st->btn_open_pr, 1);
                        if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, ("提交审核 PR 成功：" + pr_url).c_str());
                        if (s.app) {
                            log_out(*s.app, ALG_CONSOLE_INFO, "[包管理投稿] 审核 PR 已创建：" + pr_url);
                            show_ide_toast(*s.app, "已自动创建包管理审核 PR！", 1);
                        }
                    } else {
                        if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, ("提交失败：" + err).c_str());
                        if (s.app) {
                            log_out(*s.app, ALG_CONSOLE_ERROR, "[包管理投稿] " + err);
                            show_ide_toast(*s.app, "提交包管理审核失败", 3);
                        }
                    }
                });
            });
        },
        show);
}

void shutdown_git_panel(IdeApp& app) {
    auto st = std::move(app.git_panel);
    if (!st) return;
    st->alive.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lk(st->mtx);
        st->stop = true;
        st->tasks.clear();
    }
    st->cv.notify_all();
    if (st->worker.joinable()) st->worker.join();
}

} // namespace easycore_ide
