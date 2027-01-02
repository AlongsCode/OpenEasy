#include "git/git_panel_ui_internal.hpp"
#include "dialog_host.h"

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide::git::detail {

void bind_panel_events(IdeGitHost& host, IdeGitPanelState& st) {
    IdeGitHost* hp = &host;

    alg_widget_on_click(st.btn_install_git, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        if (!h.launch_toolchain_manager("git")) {
            h.show_toast("无法启动环境配置（请检查 tools\\easy_toolchain.exe）", 2);
        }
    }, hp);
    alg_widget_on_click(st.btn_dl_git, [](alg_widget, void*) {
        open_url_in_browser("https://git-scm.com/download/win");
    }, nullptr);
    alg_widget_on_click(st.btn_retry_git, [](alg_widget, void* u) {
        trigger_git_refresh(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_convert_easy, [](alg_widget, void* u) {
        static_cast<IdeGitHost*>(u)->request_export_ez_project();
    }, hp);

    alg_widget_on_click(st.btn_init_repo, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        const std::string wd = h.active_project_workdir_utf8();
        if (wd.empty()) {
            h.show_toast("请先保存当前工程到磁盘，再初始化 Git 仓库", 2);
            return;
        }
        auto gp = h.git_state();
        if (!gp) return;
        set_git_busy(*gp, true, "正在初始化 Git 仓库…");
        enqueue_git_bg(gp, [gp, wd]() {
            const auto r = core::git_init_repo(wd, true, "main");
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                set_git_busy(s, false);
                if (!s.host) return;
                s.host->show_toast(r.summary, r.ok ? 1 : 3);
                trigger_git_refresh(*s.host, true);
            });
        });
    }, hp);

    alg_widget_on_click(st.btn_norepo_publish, [](alg_widget, void* u) {
        (void)open_publish_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_norepo_clone, [](alg_widget, void* u) {
        (void)open_clone_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_norepo_accounts, [](alg_widget, void* u) {
        (void)open_accounts_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_accounts, [](alg_widget, void* u) {
        (void)open_accounts_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_refresh, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        if (auto gp = h.git_state()) {
            set_git_busy(*gp, true, "正在抓取远端并刷新状态…");
            trigger_git_refresh(h, true, true);
        }
    }, hp);
    alg_widget_on_click(st.btn_publish, [](alg_widget, void* u) {
        (void)open_publish_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_submit_pkg, [](alg_widget, void* u) {
        (void)open_submit_pkg_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);
    alg_widget_on_click(st.btn_rem_publish, [](alg_widget, void* u) {
        (void)open_publish_dialog_ui(*static_cast<IdeGitHost*>(u), true);
    }, hp);

    alg_widget_on_click(st.btn_new_branch, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_text_input_dialog(
            "新建 Git 分支", "请输入新分支名称（例如 feature/ui）：", "",
            [weak_st, repo](const std::string& name) {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                set_git_busy(*s_ptr, true, "正在创建并切换分支…");
                enqueue_git_bg(s_ptr, [s_ptr, repo, name]() {
                    const auto r = core::git_create_branch(repo, name, true);
                    post_to_ui(s_ptr, [r](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        trigger_git_refresh(*s.host, true);
                    });
                });
            });
    }, hp);

    algui_combo_box_on_change(st.cb_branch, [](alg_widget cb, int32_t idx, void* u) {
        (void)cb;
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || gp->branch_syncing) return;
        if (idx < 0 || static_cast<size_t>(idx) >= gp->branch_labels.size()) return;
        const std::string target = gp->branch_labels[static_cast<size_t>(idx)];
        if (target == gp->status.branch) return;
        const std::string repo = gp->status.repo_root;
        set_git_busy(*gp, true, "正在切换到分支 " + target + "…");
        enqueue_git_bg(gp, [gp, repo, target]() {
            const auto r = core::git_checkout_branch(repo, target);
            post_to_ui(gp, [r, repo](IdeGitPanelState& s) {
                set_git_busy(s, false);
                if (!s.host) return;
                s.host->show_toast(r.summary, r.ok ? 1 : 3);
                if (r.ok) s.host->reload_after_working_tree_change(repo, {});
                trigger_git_refresh(*s.host, true);
            });
        });
    }, hp);

    alg_widget_on_click(st.btn_pull, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_sync_op(*gp, 0);
    }, hp);
    alg_widget_on_click(st.btn_push, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_sync_op(*gp, 1);
    }, hp);
    alg_widget_on_click(st.btn_sync, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_sync_op(*gp, 3);
    }, hp);
    alg_widget_on_click(st.btn_dual_push, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_sync_op(*gp, 2);
    }, hp);

    alg_widget_on_click(st.btn_conf_ours_all, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        std::vector<std::string> paths;
        for (const auto& f : gp->status.files) {
            if (f.conflicted) paths.push_back(f.path);
        }
        if (paths.empty()) return;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_confirm_dialog(
            "全部采用本地版本 (Ours)",
            "确定将全部 " + std::to_string(paths.size()) + " 个冲突文件都保留为本地版本并标记已解决吗？",
            [weak_st, repo, paths]() {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                set_git_busy(*s_ptr, true, "正在批量采用本地版本解决冲突…");
                enqueue_git_bg(s_ptr, [s_ptr, repo, paths]() {
                    int ok_cnt = 0;
                    for (const auto& p : paths) {
                        if (core::git_resolve_conflict_side(repo, p, false).ok) ++ok_cnt;
                    }
                    post_to_ui(s_ptr, [repo, ok_cnt, total = static_cast<int>(paths.size())](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.host) return;
                        s.host->show_toast(
                            "已采用本地版本解决 " + std::to_string(ok_cnt) + "/" +
                                std::to_string(total) + " 个冲突",
                            1);
                        s.host->reload_after_working_tree_change(repo, {});
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
    }, hp);

    alg_widget_on_click(st.btn_conf_theirs_all, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        std::vector<std::string> paths;
        for (const auto& f : gp->status.files) {
            if (f.conflicted) paths.push_back(f.path);
        }
        if (paths.empty()) return;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_confirm_dialog(
            "全部采用远程版本 (Theirs)",
            "确定将全部 " + std::to_string(paths.size()) + " 个冲突文件都替换为远程版本并标记已解决吗？",
            [weak_st, repo, paths]() {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                set_git_busy(*s_ptr, true, "正在批量采用远程版本解决冲突…");
                enqueue_git_bg(s_ptr, [s_ptr, repo, paths]() {
                    int ok_cnt = 0;
                    for (const auto& p : paths) {
                        if (core::git_resolve_conflict_side(repo, p, true).ok) ++ok_cnt;
                    }
                    post_to_ui(s_ptr, [repo, ok_cnt, total = static_cast<int>(paths.size())](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.host) return;
                        s.host->show_toast(
                            "已采用远程版本解决 " + std::to_string(ok_cnt) + "/" +
                                std::to_string(total) + " 个冲突",
                            1);
                        s.host->reload_after_working_tree_change(repo, {});
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
    }, hp);

    alg_widget_on_click(st.btn_conf_abort, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_confirm_dialog(
            "中止当前合并 / 变基",
            "确定中止当前合并并恢复到拉取前的状态吗？",
            [weak_st, repo]() {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                set_git_busy(*s_ptr, true, "正在中止合并…");
                enqueue_git_bg(s_ptr, [s_ptr, repo]() {
                    const auto r = core::git_abort_merge(repo);
                    post_to_ui(s_ptr, [repo, r](IdeGitPanelState& s) {
                        set_git_busy(s, false);
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok) s.host->reload_after_working_tree_change(repo, {});
                        trigger_git_refresh(*s.host, true);
                    });
                });
            });
    }, hp);

    alg_widget_on_click(st.btn_rem_dual, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_sync_op(*gp, 2);
    }, hp);

    alg_widget_on_click(st.btn_tab_changes, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) {
            gp->active_subtab = 0;
            sync_panel_ui(*gp);
        }
    }, hp);
    alg_widget_on_click(st.btn_tab_history, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp) return;
        gp->active_subtab = 1;
        sync_panel_ui(*gp);
        if (gp->commits.empty() && gp->status.has_commits) {
            trigger_git_refresh(h, true);
        }
    }, hp);
    alg_widget_on_click(st.btn_tab_remotes, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) {
            gp->active_subtab = 2;
            sync_panel_ui(*gp);
        }
    }, hp);

    alg_widget_on_click(st.btn_commit, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_commit_now(*gp);
    }, hp);
    alg_widget_on_key(st.ed_commit_msg, [](alg_widget, int32_t key, int32_t, int32_t ctrl, int32_t, void* u) -> int32_t {
        if (key == ALG_KEY_ENTER && ctrl) {
            if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_git_commit_now(*gp);
            return 1;
        }
        return 0;
    }, hp);
    alg_widget_on_click(st.btn_ai_msg, [](alg_widget, void* u) {
        if (auto gp = static_cast<IdeGitHost*>(u)->git_state()) trigger_ai_commit_message(*gp);
    }, hp);

    alg_widget_on_click(st.btn_stage_all, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        enqueue_git_bg(gp, [gp, repo]() {
            const auto r = core::git_stage_all(repo);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (s.host) {
                    if (!r.ok) s.host->show_toast(r.summary, 3);
                    trigger_git_refresh(*s.host, false);
                }
            });
        });
    }, hp);

    alg_widget_on_click(st.btn_unstage_all, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        enqueue_git_bg(gp, [gp, repo]() {
            const auto r = core::git_unstage_all(repo);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (s.host) {
                    if (!r.ok) s.host->show_toast(r.summary, 3);
                    trigger_git_refresh(*s.host, false);
                }
            });
        });
    }, hp);

    alg_widget_on_click(st.btn_diff_sel, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->lv_changes) return;
        const int32_t row = algui_list_view_selected(gp->lv_changes);
        if (row >= 0 && static_cast<size_t>(row) < gp->status.files.size()) {
            open_git_working_diff_for_file(*gp, gp->status.files[static_cast<size_t>(row)]);
        }
    }, hp);

    alg_widget_on_click(st.btn_discard_sel, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->lv_changes) return;
        const int32_t row = algui_list_view_selected(gp->lv_changes);
        if (row < 0 || static_cast<size_t>(row) >= gp->status.files.size()) return;
        const auto f = gp->status.files[static_cast<size_t>(row)];
        const std::string repo = gp->status.repo_root;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_confirm_dialog(
            f.untracked ? "删除未跟踪文件" : "确认回滚文件",
            "确定要" + std::string(f.untracked ? "删除" : "丢弃未提交更改并回滚") + "「" + f.path + "」吗？",
            [weak_st, repo, f]() {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                enqueue_git_bg(s_ptr, [s_ptr, repo, f]() {
                    const auto r = core::git_discard_file(repo, f.path, f.untracked);
                    post_to_ui(s_ptr, [r, repo, f](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok && !f.untracked) {
                            s.host->reload_after_working_tree_change(repo, f.path);
                        }
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
    }, hp);

    algui_list_view_on_activate(st.lv_changes, [](alg_widget, int32_t row, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || row < 0 || static_cast<size_t>(row) >= gp->status.files.size()) return;
        open_git_working_diff_for_file(*gp, gp->status.files[static_cast<size_t>(row)]);
    }, hp);

    algui_list_view_on_context_menu(st.lv_changes, [](alg_widget lv, float x, float y, void* u) -> int32_t {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        const int32_t row = algui_list_view_selected(lv);
        if (!gp || row < 0) return 0;
        show_git_change_context_menu(*gp, row, x, y);
        return 1;
    }, hp);

    algui_list_view_on_select(st.lv_commits, [](alg_widget, int32_t row, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || row < 0 || static_cast<size_t>(row) >= gp->commits.size()) return;
        load_commit_files_async(*gp, gp->commits[static_cast<size_t>(row)].hash);
    }, hp);

    algui_list_view_on_activate(st.lv_commit_files, [](alg_widget, int32_t row, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || row < 0 || static_cast<size_t>(row) >= gp->selected_commit_files.size()) return;
        open_git_commit_file_diff(*gp, gp->selected_commit_hash,
                                  gp->selected_commit_files[static_cast<size_t>(row)]);
    }, hp);

    alg_widget_on_click(st.btn_hist_diff, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->lv_commit_files) return;
        const int32_t row = algui_list_view_selected(gp->lv_commit_files);
        if (row >= 0 && static_cast<size_t>(row) < gp->selected_commit_files.size()) {
            open_git_commit_file_diff(*gp, gp->selected_commit_hash,
                                      gp->selected_commit_files[static_cast<size_t>(row)]);
        }
    }, hp);

    alg_widget_on_click(st.btn_hist_restore, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->lv_commit_files) return;
        const int32_t row = algui_list_view_selected(gp->lv_commit_files);
        if (row < 0 || static_cast<size_t>(row) >= gp->selected_commit_files.size()) return;
        const auto cf = gp->selected_commit_files[static_cast<size_t>(row)];
        const std::string hash = gp->selected_commit_hash;
        const std::string repo = gp->status.repo_root;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_confirm_dialog(
            "还原历史版本文件",
            "确定要将「" + cf.path + "」还原到提交 " +
                hash.substr(0, std::min<size_t>(7, hash.size())) + " 吗？",
            [weak_st, repo, hash, cf]() {
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                enqueue_git_bg(s_ptr, [s_ptr, repo, hash, cf]() {
                    const auto r = core::git_restore_file_from_commit(repo, hash, cf.path);
                    post_to_ui(s_ptr, [r, repo, cf](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        if (r.ok) s.host->reload_after_working_tree_change(repo, cf.path);
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
    }, hp);

    alg_widget_on_click(st.btn_rem_add, [](alg_widget, void* u) {
        auto& h = *static_cast<IdeGitHost*>(u);
        auto gp = h.git_state();
        if (!gp || !gp->status.is_repo) return;
        const std::string repo = gp->status.repo_root;
        std::weak_ptr<IdeGitPanelState> weak_st = gp;
        h.open_text_input_dialog(
            "添加远程仓库",
            "输入远程地址（格式：名称 URL，例如 gitee https://gitee.com/user/repo.git）：",
            "origin https://",
            [weak_st, repo](const std::string& raw) {
                const size_t sp = raw.find(' ');
                std::string rname = "origin";
                std::string rurl = raw;
                if (sp != std::string::npos) {
                    rname = raw.substr(0, sp);
                    rurl = raw.substr(sp + 1);
                }
                auto s_ptr = weak_st.lock();
                if (!s_ptr || !s_ptr->alive.load(std::memory_order_acquire)) return;
                enqueue_git_bg(s_ptr, [s_ptr, repo, rname, rurl]() {
                    const auto r = core::git_set_remote(repo, rname, rurl);
                    post_to_ui(s_ptr, [r](IdeGitPanelState& s) {
                        if (!s.host) return;
                        s.host->show_toast(r.summary, r.ok ? 1 : 3);
                        trigger_git_refresh(*s.host, false);
                    });
                });
            });
    }, hp);

    alg_widget_on_click(st.btn_rem_push, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->lv_remotes) return;
        const int32_t row = algui_list_view_selected(gp->lv_remotes);
        std::string rname;
        if (row >= 0 && static_cast<size_t>(row) < gp->status.remotes.size()) {
            rname = gp->status.remotes[static_cast<size_t>(row)].name;
        }
        trigger_git_sync_op(*gp, 1, rname);
    }, hp);

    alg_widget_on_click(st.btn_rem_del, [](alg_widget, void* u) {
        auto gp = static_cast<IdeGitHost*>(u)->git_state();
        if (!gp || !gp->lv_remotes) return;
        const int32_t row = algui_list_view_selected(gp->lv_remotes);
        if (row < 0 || static_cast<size_t>(row) >= gp->status.remotes.size()) return;
        const std::string rname = gp->status.remotes[static_cast<size_t>(row)].name;
        const std::string repo = gp->status.repo_root;
        enqueue_git_bg(gp, [gp, repo, rname]() {
            const auto r = core::git_remove_remote(repo, rname);
            post_to_ui(gp, [r](IdeGitPanelState& s) {
                if (!s.host) return;
                s.host->show_toast(r.summary, r.ok ? 1 : 3);
                trigger_git_refresh(*s.host, false);
            });
        });
    }, hp);
}

} // namespace easycore_ide::git::detail
