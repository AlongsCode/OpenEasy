#include "git/git_panel_ui_internal.hpp"
#include "dialog_host.h"
#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easycore_ide::git::detail {

namespace fs = std::filesystem;

void style_git_btn(alg_widget btn, bool lt, bool primary, bool active, bool danger) {
    if (!btn) return;
    alg_color bg{}, hbg{}, pbg{}, fg{}, bd{};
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

void open_git_working_diff_for_file(IdeGitPanelState& st, const core::GitFileStatus& f) {
    if (!st.host || !st.status.is_repo) return;
    const std::string repo = st.status.repo_root;
    const std::string rel = f.path;
    const bool untracked = f.untracked;
    const bool conflicted = f.conflicted;
    const bool staged_only = f.staged && !f.unstaged;
    const bool has_commits = st.status.has_commits;
    auto shared_st = st.host->git_state();
    enqueue_git_bg(shared_st, [shared_st, repo, rel, untracked, conflicted, staged_only, has_commits]() {
        std::string left_text;
        std::string right_text;
        std::string left_lbl = "HEAD (上次提交)";
        std::string right_lbl = "工作区 (当前修改)";
        if (conflicted) {
            std::string base_text;
            (void)core::git_read_conflict_versions(repo, rel, base_text, right_text, left_text);
            if (right_text.empty()) {
                right_text = read_file_utf8_best_effort(
                    core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
            }
            left_lbl = "远程传入 (Theirs · :3)";
            right_lbl = "本地当前 (Ours · :2，右侧修改将自动标记已解决)";
        } else if (untracked) {
            left_lbl = "(新文件 · 未跟踪)";
            right_text = read_file_utf8_best_effort(
                core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
        } else if (staged_only) {
            if (has_commits) (void)core::git_show_file_at_ref(repo, "HEAD", rel, left_text);
            else left_lbl = "(初始提交前)";
            (void)core::git_show_file_at_ref(repo, ":0", rel, right_text);
            right_lbl = "暂存区 (Staged)";
        } else {
            if (has_commits) (void)core::git_show_file_at_ref(repo, "HEAD", rel, left_text);
            else left_lbl = "(初始提交前)";
            right_text = read_file_utf8_best_effort(
                core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel));
        }

        std::weak_ptr<IdeGitPanelState> weak_st = shared_st;
        post_to_ui(shared_st, [weak_st, repo, rel, untracked, conflicted, staged_only, left_lbl, right_lbl,
                               left_text = std::move(left_text),
                               right_text = std::move(right_text)](IdeGitPanelState& s) mutable {
            if (!s.host) return;
            DiffTabRequest req;
            req.key = (conflicted ? "diff:git:conflict:" : "diff:git:wt:") + rel;
            req.tab_title = (conflicted ? "冲突: " : "差异: ") +
                            core::fs_path_to_utf8(core::utf8_to_fs_path(rel).filename());
            req.left_label = left_lbl + "  ·  " + rel;
            req.right_label = right_lbl + "  ·  " + rel;
            req.left_text = std::move(left_text);
            req.right_text = std::move(right_text);
            req.side_by_side = true;

            if (conflicted) {
                req.on_apply_right_text = [weak_st, repo, rel](const std::string& next_utf8) -> bool {
                    auto gp = weak_st.lock();
                    if (!gp || !gp->alive.load(std::memory_order_acquire) || !gp->host) return false;
                    const fs::path abs_p = core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel);
                    if (!write_file_utf8_atomic(abs_p, next_utf8)) {
                        gp->host->show_toast("写回解决后的文件失败", 3);
                        return false;
                    }
                    (void)core::git_stage_file(repo, rel);
                    gp->host->reload_after_working_tree_change(repo, rel);
                    trigger_git_refresh(*gp->host, false);
                    gp->host->show_toast("已应用冲突块并标记为已解决");
                    return true;
                };
                req.on_revert_whole_file = [weak_st, repo, rel]() {
                    auto gp = weak_st.lock();
                    if (!gp || !gp->alive.load(std::memory_order_acquire) || !gp->host) return;
                    gp->host->open_confirm_dialog(
                        "采用远程传入版本 (Theirs)",
                        "确定整文件采用远程传入版本来覆盖「" + rel + "」并标记冲突已解决吗？",
                        [weak_st, repo, rel]() {
                            auto gp2 = weak_st.lock();
                            if (!gp2 || !gp2->alive.load(std::memory_order_acquire)) return;
                            enqueue_git_bg(gp2, [gp2, repo, rel]() {
                                const auto r = core::git_resolve_conflict_side(repo, rel, true);
                                post_to_ui(gp2, [r, repo, rel](IdeGitPanelState& s2) {
                                    if (!s2.host) return;
                                    s2.host->show_toast(r.summary, r.ok ? 1 : 3);
                                    if (r.ok) {
                                        s2.host->reload_after_working_tree_change(repo, rel);
                                        trigger_git_refresh(*s2.host, false);
                                    }
                                });
                            });
                        });
                };
            } else if (!staged_only && !untracked) {
                req.on_apply_right_text = [weak_st, repo, rel](const std::string& next_utf8) -> bool {
                    auto gp = weak_st.lock();
                    if (!gp || !gp->alive.load(std::memory_order_acquire) || !gp->host) return false;
                    const fs::path abs_p = core::utf8_to_fs_path(repo) / core::utf8_to_fs_path(rel);
                    if (!write_file_utf8_atomic(abs_p, next_utf8)) {
                        gp->host->show_toast("写回文件失败", 3);
                        return false;
                    }
                    gp->host->reload_after_working_tree_change(repo, rel);
                    trigger_git_refresh(*gp->host, false);
                    gp->host->show_toast("已撤回当前差异块");
                    return true;
                };
                req.on_revert_whole_file = [weak_st, repo, rel]() {
                    auto gp = weak_st.lock();
                    if (!gp || !gp->alive.load(std::memory_order_acquire) || !gp->host) return;
                    gp->host->open_confirm_dialog(
                        "确认还原整个文件",
                        "确定要将「" + rel + "」的所有修改回滚到 HEAD 版本吗？未提交改动将丢失。",
                        [weak_st, repo, rel]() {
                            auto gp2 = weak_st.lock();
                            if (!gp2 || !gp2->alive.load(std::memory_order_acquire)) return;
                            enqueue_git_bg(gp2, [gp2, repo, rel]() {
                                const auto r = core::git_discard_file(repo, rel, false);
                                post_to_ui(gp2, [r, repo, rel](IdeGitPanelState& s2) {
                                    if (!s2.host) return;
                                    s2.host->show_toast(r.summary, r.ok ? 1 : 3);
                                    if (r.ok) {
                                        s2.host->reload_after_working_tree_change(repo, rel);
                                        trigger_git_refresh(*s2.host, false);
                                    }
                                });
                            });
                        });
                };
            }
            s.host->open_diff_tab(std::move(req));
        });
    });
}

void open_git_commit_file_diff(IdeGitPanelState& st,
                               const std::string& commit_hash,
                               const core::GitCommitFile& cf) {
    if (!st.host || !st.status.is_repo || commit_hash.empty()) return;
    const std::string repo = st.status.repo_root;
    const std::string rel = cf.path;
    const std::string orig = cf.orig_path.empty() ? cf.path : cf.orig_path;
    const std::string short_h = commit_hash.substr(0, std::min<size_t>(7, commit_hash.size()));
    auto shared_st = st.host->git_state();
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
            if (!s.host) return;
            DiffTabRequest req;
            req.key = "diff:git:commit:" + short_h + ":" + rel;
            req.tab_title = "提交 " + short_h + ": " +
                            core::fs_path_to_utf8(core::utf8_to_fs_path(rel).filename());
            req.left_label = short_h + "^ (提交前)  ·  " + rel;
            req.right_label = short_h + " (本次提交)  ·  " + rel;
            req.left_text = std::move(left_text);
            req.right_text = std::move(right_text);
            req.side_by_side = true;
            s.host->open_diff_tab(std::move(req));
        });
    });
}

void trigger_ai_commit_message(IdeGitPanelState& st) {
    if (!st.host || !st.status.is_repo || st.status.files.empty()) return;
    auto shared_st = st.host->git_state();
    if (!shared_st) return;
    std::weak_ptr<IdeGitPanelState> weak_st = shared_st;
    const bool started = st.host->request_ai_commit_message(
        st.status.files,
        [weak_st](bool ok, const std::string& text_or_err) {
            auto s = weak_st.lock();
            if (!s || !s->alive.load(std::memory_order_acquire)) return;
            set_git_busy(*s, false);
            if (!ok || text_or_err.empty()) {
                if (s->host) s->host->show_toast("AI 生成失败：" + text_or_err, 3);
                return;
            }
            if (s->ed_commit_msg) alg_widget_set_text(s->ed_commit_msg, text_or_err.c_str());
        });
    if (started) {
        set_git_busy(st, true, "正在用 AI 生成提交说明…");
    }
}

void trigger_git_commit_now(IdeGitPanelState& st) {
    if (!st.host || !st.status.is_repo || !st.ed_commit_msg) return;
    const char* raw_msg = alg_widget_get_text(st.ed_commit_msg);
    std::string msg = raw_msg ? raw_msg : "";
    while (!msg.empty() &&
           (msg.front() == ' ' || msg.front() == '\t' || msg.front() == '\r' || msg.front() == '\n')) {
        msg.erase(msg.begin());
    }
    while (!msg.empty() &&
           (msg.back() == ' ' || msg.back() == '\t' || msg.back() == '\r' || msg.back() == '\n')) {
        msg.pop_back();
    }
    if (msg.empty()) {
        st.host->show_toast("请输入提交说明后再提交", 2);
        return;
    }
    if (st.status.user_name.empty() || st.status.user_email.empty()) {
        st.host->show_toast("请先在「账号/身份」中设置 Git 用户名与邮箱", 2);
        (void)open_accounts_dialog_ui(*st.host, true);
        return;
    }
    bool any_staged = false;
    for (const auto& f : st.status.files) {
        if (f.staged) {
            any_staged = true;
            break;
        }
    }
    const std::string repo = st.status.repo_root;
    set_git_busy(st, true, "正在提交更改…");
    auto shared_st = st.host->git_state();
    enqueue_git_bg(shared_st, [shared_st, repo, msg, auto_stage = !any_staged]() {
        if (auto_stage) {
            const auto sr = core::git_stage_all(repo);
            if (!sr.ok) {
                post_to_ui(shared_st, [sr](IdeGitPanelState& s) {
                    set_git_busy(s, false);
                    if (s.host) s.host->show_toast(sr.summary, 3);
                });
                return;
            }
        }
        const auto cr = core::git_commit(repo, msg);
        post_to_ui(shared_st, [cr](IdeGitPanelState& s) {
            set_git_busy(s, false);
            if (!s.host) return;
            if (cr.ok) {
                if (s.ed_commit_msg) alg_widget_set_text(s.ed_commit_msg, "");
                s.host->log_output(GitLogLevel::Info, "[Git] " + cr.summary);
                s.host->show_toast("Git 提交成功", 1);
                trigger_git_refresh(*s.host, true);
            } else {
                s.host->log_output(GitLogLevel::Error, "[Git] " + cr.error);
                s.host->show_toast(cr.summary, 3);
            }
        });
    });
}

void trigger_git_sync_op(IdeGitPanelState& st, int op_kind, const std::string& specific_remote) {
    // op_kind: 0=pull, 1=push, 2=dual_push, 3=sync(pull+push)
    if (!st.host || !st.status.is_repo) return;
    if (st.status.remotes.empty()) {
        st.host->show_toast("尚未关联远程仓库，请先点击「发布仓库…」创建或绑定仓库", 2);
        return;
    }
    const std::string repo = st.status.repo_root;
    const std::string branch = st.status.detached_head ? std::string{} : st.status.branch;
    const std::string remote = !specific_remote.empty() ? specific_remote : st.status.remotes.front().name;
    std::string remote_url = st.status.remotes.front().push_url;
    for (const auto& r : st.status.remotes) {
        if (r.name == remote) {
            remote_url = r.push_url;
            break;
        }
    }
    const core::GitAccountStore accts = core::load_git_accounts();
    const bool has_upstream = !st.status.upstream.empty();

    set_git_busy(st, true,
                 op_kind == 0 ? "正在拉取远程更新…"
                 : op_kind == 2 ? "正在同步推送到全部远程…"
                 : op_kind == 3 ? "正在同步（拉取并推送）…" : "正在推送到远程仓库…");
    auto shared_st = st.host->git_state();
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
            if (!s.host) return;
            s.host->log_output(
                res.ok ? GitLogLevel::Info : GitLogLevel::Error,
                "[Git] " + res.summary + (res.output.empty() ? "" : ("\n" + res.output)));
            s.host->show_toast(res.summary, res.ok ? 1 : 3);
            if (res.ok && (op_kind == 0 || op_kind == 3)) {
                s.host->reload_after_working_tree_change(repo, {});
            }
            trigger_git_refresh(*s.host, true);
        });
    });
}

void load_commit_files_async(IdeGitPanelState& st, const std::string& commit_hash) {
    if (!st.host || !st.status.is_repo || commit_hash.empty()) return;
    st.selected_commit_hash = commit_hash;
    const std::string repo = st.status.repo_root;
    auto shared_st = st.host->git_state();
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
    if (!st.host || row < 0 || static_cast<size_t>(row) >= st.status.files.size()) return;
    auto shared_st = st.host->git_state();
    if (!shared_st) return;
    std::weak_ptr<IdeGitPanelState> weak_st = shared_st;
    const core::GitFileStatus f = st.status.files[static_cast<size_t>(row)];
    alg_widget m = st.host->prepare_context_menu();
    if (!m) return;

    st.host->add_context_menu_item(
        -1, f.conflicted ? "对比冲突 (远程 vs 本地)" : "对比差异 (Diff)", "", 0,
        [weak_st, f]() {
            auto gp = weak_st.lock();
            if (gp && gp->alive.load(std::memory_order_acquire)) {
                open_git_working_diff_for_file(*gp, f);
            }
        });

    if (f.conflicted) {
        st.host->add_context_menu_item(
            -1, "采用本地版本 (Ours) 并标记解决", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_resolve_conflict_side(repo, p, false);
                    post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok) s.host->reload_after_working_tree_change(repo, p);
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
        st.host->add_context_menu_item(
            -1, "采用远程版本 (Theirs) 并标记解决", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_resolve_conflict_side(repo, p, true);
                    post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok) s.host->reload_after_working_tree_change(repo, p);
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
        st.host->add_context_menu_item(
            -1, "保留双方内容并标记解决", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_resolve_conflict_both(repo, p);
                    post_to_ui(gp, [r, repo, p](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok) s.host->reload_after_working_tree_change(repo, p);
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
        st.host->add_context_menu_item(
            -1, "标记当前文件为已解决 (git add)", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_stage_file(repo, p);
                    post_to_ui(gp, [r](IdeGitPanelState& s) {
                        if (s.host) {
                            s.host->show_toast(r.ok ? "已标记冲突解决" : r.summary, r.ok ? 1 : 3);
                            trigger_git_refresh(*s.host, false);
                        }
                    });
                });
            });
        algui_menu_add_separator(m, -1);
    }

    if (!f.staged || f.unstaged) {
        st.host->add_context_menu_item(
            -1, "暂存此文件 (+)", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_stage_file(repo, p);
                    post_to_ui(gp, [r](IdeGitPanelState& s) {
                        if (s.host) {
                            if (!r.ok) s.host->show_toast(r.summary, 3);
                            trigger_git_refresh(*s.host, false);
                        }
                    });
                });
            });
    }

    if (f.staged) {
        st.host->add_context_menu_item(
            -1, "取消暂存 (-)", "", 0,
            [weak_st, f]() {
                auto gp = weak_st.lock();
                if (!gp || !gp->alive.load(std::memory_order_acquire)) return;
                const std::string repo = gp->status.repo_root;
                enqueue_git_bg(gp, [gp, repo, p = f.path]() {
                    const auto r = core::git_unstage_file(repo, p);
                    post_to_ui(gp, [r](IdeGitPanelState& s) {
                        if (s.host) {
                            if (!r.ok) s.host->show_toast(r.summary, 3);
                            trigger_git_refresh(*s.host, false);
                        }
                    });
                });
            });
    }

    algui_menu_add_separator(m, -1);
    st.host->add_context_menu_item(
        -1, f.untracked ? "删除未跟踪文件…" : "丢弃更改并回滚到 HEAD…", "", 0,
        [weak_st, f]() {
            auto gp = weak_st.lock();
            if (!gp || !gp->alive.load(std::memory_order_acquire) || !gp->host) return;
            const std::string repo = gp->status.repo_root;
            gp->host->open_confirm_dialog(
                f.untracked ? "删除未跟踪文件" : "确认回滚文件更改",
                "确定要" + std::string(f.untracked ? "删除" : "丢弃修改并还原") +
                    "「" + f.path + "」吗？此操作不可撤销。",
                [weak_st, repo, f]() {
                    auto gp2 = weak_st.lock();
                    if (!gp2 || !gp2->alive.load(std::memory_order_acquire)) return;
                    enqueue_git_bg(gp2, [gp2, repo, f]() {
                        const auto r = core::git_discard_file(repo, f.path, f.untracked);
                        post_to_ui(gp2, [r, repo, f](IdeGitPanelState& s) {
                            if (!s.host) return;
                            s.host->show_toast(r.summary, r.ok ? 1 : 3);
                            if (r.ok && !f.untracked) {
                                s.host->reload_after_working_tree_change(repo, f.path);
                            }
                            trigger_git_refresh(*s.host, false);
                        });
                    });
                });
        });

    algui_menu_popup(m, x, y);
}

} // namespace easycore_ide::git::detail
