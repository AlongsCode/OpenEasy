#include "git/git_subsystem.hpp"
#include "dialog_host.h"
#include "ide_core/ide_project_store.hpp"
#include "platform/ec_platform_cpp.h"

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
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
#include <commdlg.h>
#endif

namespace easycore_ide::git {

namespace {

namespace fs = std::filesystem;

} // namespace

std::unique_ptr<DialogSession> open_accounts_dialog_ui(IdeGitHost& host, bool show) {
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
        std::weak_ptr<IdeGitPanelState> panel_state;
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
    auto* st = new State{host.git_state()};
    st->store = core::load_git_accounts();

    return host.open_inline_dialog(
        "Git 托管平台账号与身份配置", 660, 410, false, kJson,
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
                if (auto gp = st->panel_state.lock(); gp && gp->host) {
                    trigger_git_refresh(*gp->host, false);
                }
                return;
            }
            if (std::strcmp(cmd, "logout_gh") == 0) {
                st->store.github = core::GitHostAccount{core::GitHostKind::GitHub};
                (void)core::save_git_accounts(st->store);
                st->sync_labels();
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "已退出 GitHub 账号。");
                if (auto gp = st->panel_state.lock(); gp && gp->host) {
                    trigger_git_refresh(*gp->host, false);
                }
                return;
            }
            if (std::strcmp(cmd, "save_id") == 0) {
                const char* nm = st->ed_name ? alg_widget_get_text(st->ed_name) : "";
                const char* em = st->ed_email ? alg_widget_get_text(st->ed_email) : "";
                const auto r = core::git_set_identity({}, true, nm ? nm : "", em ? em : "");
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, r.summary.c_str());
                if (auto gp = st->panel_state.lock(); gp && gp->host) {
                    trigger_git_refresh(*gp->host, false);
                }
                return;
            }
            if (std::strcmp(cmd, "login_gitee") == 0 || std::strcmp(cmd, "login_gh") == 0) {
                const core::GitHostKind kind = (std::strcmp(cmd, "login_gitee") == 0)
                    ? core::GitHostKind::Gitee : core::GitHostKind::GitHub;
                alg_widget ed = (kind == core::GitHostKind::Gitee) ? st->ed_gitee : st->ed_gh;
                const char* tok_c = ed ? alg_widget_get_text(ed) : "";
                const std::string tok = tok_c ? tok_c : "";
                if (tok.empty()) {
                    if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "请先粘贴令牌后再点击验证登录。");
                    return;
                }
                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在连接平台验证令牌…");
                auto gp = st->panel_state.lock();
                auto alive = st->alive;
                if (gp) {
                    enqueue_git_bg(gp, [gp, st, alive, kind, tok]() {
                        core::GitHostAccount acct;
                        std::string err;
                        const bool ok = core::verify_git_host_token(kind, tok, acct, err);
                        post_to_ui(gp, [st, alive, kind, ok, acct, err](IdeGitPanelState& s) {
                            if (!alive->load(std::memory_order_acquire)) return;
                            if (!ok) {
                                if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, err.c_str());
                                return;
                            }
                            if (kind == core::GitHostKind::Gitee) st->store.gitee = acct;
                            else st->store.github = acct;
                            std::string serr;
                            (void)core::save_git_accounts(st->store, &serr);
                            st->sync_labels();
                            // 自动回填空的 Git 身份
                            if (st->ed_name &&
                                (!alg_widget_get_text(st->ed_name) || !alg_widget_get_text(st->ed_name)[0])) {
                                alg_widget_set_text(st->ed_name, acct.username.c_str());
                            }
                            if (st->ed_email && !acct.email.empty() &&
                                (!alg_widget_get_text(st->ed_email) || !alg_widget_get_text(st->ed_email)[0])) {
                                alg_widget_set_text(st->ed_email, acct.email.c_str());
                            }
                            if (st->lbl_msg) {
                                const std::string ok_s =
                                    std::string("登录成功：@") + acct.username + "（已加密保存）";
                                alg_widget_set_text(st->lbl_msg, ok_s.c_str());
                            }
                            if (s.host) trigger_git_refresh(*s.host, false);
                        });
                    });
                }
            }
        },
        show);
}

std::unique_ptr<DialogSession> open_publish_dialog_ui(IdeGitHost& host, bool show) {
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
        std::weak_ptr<IdeGitPanelState> panel_state;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        std::vector<std::string> hosts = {
            "Gitee（码云）",
            "GitHub",
            "同时发布到 Gitee + GitHub（一键双远程）",
        };
        alg_widget cb_host = 0, ed_name = 0, ed_desc = 0, chk_priv = 0, lbl_msg = 0;
    };
    auto* st = new State{host.git_state()};

    return host.open_inline_dialog(
        "发布工程到 GitHub / Gitee", 560, 290, false, kJson,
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
            if (auto gp = st->panel_state.lock(); gp && gp->host && st->ed_name) {
                std::string def_name = gp->host->project_program_name_utf8();
                const std::string proj_path = gp->host->project_path_utf8();
                if (def_name.empty() && !proj_path.empty()) {
                    def_name = core::fs_path_to_utf8(core::utf8_to_fs_path(proj_path).stem());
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
            auto gp = st->panel_state.lock();
            if (std::strcmp(cmd, "accounts") == 0 && gp && gp->host) {
                (void)open_accounts_dialog_ui(*gp->host, true);
                return;
            }
            if (std::strcmp(cmd, "publish") != 0 || !gp || !gp->host) return;
            const std::string wd = gp->host->active_project_workdir_utf8();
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
            auto alive = st->alive;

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
                    summary = pr.ok
                        ? ("双远程发布成功：" + r_gitee.html_url + " + " + r_gh.html_url)
                        : pr.summary;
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
                    if (s.host) {
                        s.host->log_output(all_ok ? GitLogLevel::Info : GitLogLevel::Error,
                                           "[Git] " + summary);
                        s.host->show_toast(all_ok ? "已发布到远程仓库" : "推送失败，请查看输出",
                                           all_ok ? 1 : 3);
                        trigger_git_refresh(*s.host, true);
                    }
                });
            });
        },
        show);
}

std::unique_ptr<DialogSession> open_clone_dialog_ui(IdeGitHost& host, bool show) {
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
        std::weak_ptr<IdeGitPanelState> panel_state;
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
    auto* st = new State{host.git_state()};

    auto trigger_fetch_repos = [st]() {
        auto gp = st->panel_state.lock();
        if (!gp) return;
        const auto accts = core::load_git_accounts();
        if (!accts.gitee.connected && !accts.github.connected) {
            if (st->lbl_msg) {
                alg_widget_set_text(st->lbl_msg, "未登录 GitHub/Gitee，可直接粘贴 URL 克隆，或点击「账号…」登录。");
            }
            return;
        }
        if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, "正在加载我的云端仓库列表…");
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
                        const std::string m =
                            "已加载 " + std::to_string(st->all_repos.size()) + " 个云端仓库，点选后即可克隆。";
                        alg_widget_set_text(st->lbl_msg, m.c_str());
                    } else {
                        const std::string e =
                            !err1.empty() ? err1 : (!err2.empty() ? err2 : "未找到云端仓库");
                        alg_widget_set_text(st->lbl_msg, e.c_str());
                    }
                }
            });
        });
    };

    return host.open_inline_dialog(
        "从 GitHub / Gitee 克隆工程", 740, 480, true, kJson,
        [st, trigger_fetch_repos](DialogSession& sess) {
            st->ed_filter = sess.find("gc_filter");
            st->lv = sess.find("gc_list");
            st->ed_url = sess.find("gc_url");
            if (st->ed_url) {
                algui_edit_box_set_placeholder(
                    st->ed_url, "https://gitee.com/user/repo.git 或 https://github.com/user/repo.git");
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
            if (auto gp = st->panel_state.lock(); gp && gp->host && st->ed_dir) {
                const std::string def_dir = gp->host->default_clone_dir_utf8();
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
            auto gp = st->panel_state.lock();
            if (std::strcmp(cmd, "accounts") == 0 && gp && gp->host) {
                (void)open_accounts_dialog_ui(*gp->host, true);
                return;
            }
            if (std::strcmp(cmd, "browse") == 0 && gp && gp->host) {
                std::string picked;
                if (gp->host->pick_folder("选择克隆目标目录", picked) && st->ed_dir) {
                    alg_widget_set_text(st->ed_dir, picked.c_str());
                }
                return;
            }
            if (std::strcmp(cmd, "clone") != 0 || !gp || !gp->host) return;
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
            while (!repo_slug.empty() && (repo_slug.back() == '/' || repo_slug.back() == '\\')) {
                repo_slug.pop_back();
            }
            const size_t sl = repo_slug.find_last_of("/:");
            if (sl != std::string::npos) repo_slug = repo_slug.substr(sl + 1);
            if (repo_slug.ends_with(".git")) repo_slug.resize(repo_slug.size() - 4);
            if (repo_slug.empty()) repo_slug = "cloned_project";
            const std::string dest = core::fs_path_to_utf8(
                core::utf8_to_fs_path(base_dir) / core::utf8_to_fs_path(repo_slug));

            if (st->lbl_msg) alg_widget_set_text(st->lbl_msg, ("正在克隆到 " + dest + " …").c_str());
            const auto accts = core::load_git_accounts();
            const auto cred = core::resolve_git_credential_for_url(accts, url);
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
                        if (ext == ".eproj") {
                            found_proj = core::fs_path_to_utf8(entry.path());
                            break;
                        }
                        if (ext == ".e" && found_proj.empty()) {
                            found_proj = core::fs_path_to_utf8(entry.path());
                        }
                    }
                }
                post_to_ui(gp, [st, alive, r, dest, found_proj](IdeGitPanelState& s) {
                    if (alive->load(std::memory_order_acquire) && st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg,
                                            r.ok ? ("克隆成功：" + dest).c_str() : r.summary.c_str());
                    }
                    if (!s.host) return;
                    s.host->show_toast(r.ok ? "克隆仓库完成" : r.summary, r.ok ? 1 : 3);
                    if (r.ok && !found_proj.empty()) {
                        s.host->open_project(found_proj, /*prompt_trust=*/true);
                    }
                });
            });
        },
        show);
}

std::unique_ptr<DialogSession> open_submit_pkg_dialog_ui(IdeGitHost& host, bool show) {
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
        std::weak_ptr<IdeGitPanelState> panel_state;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>>(true);
        std::vector<std::string> hosts = {"GitHub", "Gitee（码云）"};
        std::vector<std::string> kinds = {
            "开源源码工程 (Easy · 拉取可编译)",
            "开源源码模块 (Easy/源码 · 可引用编译)",
            "成品模块 (.ec · SHA-256强校验)",
            "EDK 原生支持库 (源码/发布包)",
            "AI 技能包 (SKILL.md · 供 AI 助手加载)",
        };
        std::vector<std::string> kind_keys = {
            "source-project", "source-module", "compiled-module", "edk-lib", "ai-skill"
        };
        alg_widget cb_host = 0, cb_kind = 0, ed_id = 0, ed_display = 0, ed_ver = 0, ed_cat = 0, ed_lic = 0;
        alg_widget ed_desc = 0, ed_repo = 0, ed_commit = 0, ed_entry = 0, ed_art_url = 0;
        alg_widget ed_sha = 0, ed_skill_url = 0, ed_reg = 0;
        alg_widget lbl_msg = 0, btn_open_pr = 0;
        uint64_t   artifact_size = 0;
        std::string skill_sha256;
        std::string last_pr_url;
    };
    auto* st = new State{host.git_state()};

    return host.open_inline_dialog(
        "提交仓库 / 成品模块 / AI 技能至社区包管理审核", 700, 530, true, kJson,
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
                const std::string def_reg =
                    std::string(core::kDefaultRegistryOwner) + "/" + core::kDefaultRegistryRepo;
                alg_widget_set_text(st->ed_reg, def_reg.c_str());
            }

            if (auto gp = st->panel_state.lock(); gp && gp->host) {
                std::string proj_name = gp->host->project_program_name_utf8();
                const std::string proj_path = gp->host->project_path_utf8();
                if (proj_name.empty() && !proj_path.empty()) {
                    proj_name = core::fs_path_to_utf8(core::utf8_to_fs_path(proj_path).stem());
                }
                if (st->ed_display && !proj_name.empty()) {
                    alg_widget_set_text(st->ed_display, proj_name.c_str());
                }
                const std::string slug = core::sanitize_registry_pkg_id(proj_name);
                if (st->ed_id && !slug.empty()) alg_widget_set_text(st->ed_id, slug.c_str());
                if (st->ed_entry && !proj_path.empty()) {
                    const std::string fn =
                        core::fs_path_to_utf8(core::utf8_to_fs_path(proj_path).filename());
                    alg_widget_set_text(st->ed_entry, fn.c_str());
                }
                if (gp->status.is_repo) {
                    const auto& gs = gp->status;
                    if (st->ed_commit && !gs.head_commit.empty()) {
                        alg_widget_set_text(st->ed_commit, gs.head_commit.c_str());
                    }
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
                            if (core::compute_file_sha256_hex(
                                    core::fs_path_to_utf8(sk_path), sk_hex, sk_sz, sk_err)) {
                                st->skill_sha256 = sk_hex;
                            }
                        }
                    }
                    if (!gs.files.empty() || gs.ahead > 0) {
                        if (st->lbl_msg) {
                            alg_widget_set_text(
                                st->lbl_msg,
                                "提示：检测到本地有未提交或未推送的改动，建议先提交并推送后再提交审核。");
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
            auto gp = st->panel_state.lock();
            if (std::strcmp(cmd, "accounts") == 0 && gp && gp->host) {
                (void)open_accounts_dialog_ui(*gp->host, true);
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
                        if (gp && gp->status.is_repo) {
                            std::error_code ec;
                            const fs::path rel = fs::relative(
                                fs::path(buf), core::utf8_to_fs_path(gp->status.repo_root), ec);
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
                                        const std::string raw = "https://raw.githubusercontent.com/" +
                                                                rurl.substr(19) + "/" + csha + "/" + rel_s;
                                        alg_widget_set_text(st->ed_art_url, raw.c_str());
                                    } else if (rurl.starts_with("https://gitee.com/")) {
                                        const std::string raw = rurl + "/raw/" + csha + "/" + rel_s;
                                        alg_widget_set_text(st->ed_art_url, raw.c_str());
                                    }
                                }
                            }
                        }
                        if (st->lbl_msg) {
                            const std::string ok_m =
                                "已计算 SHA-256（大小 " + std::to_string(fsz) +
                                " B），确认已推送到仓库后即可提交 PR。";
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
                        if (gp && gp->status.is_repo) {
                            std::error_code ec;
                            const fs::path rel = fs::relative(
                                fs::path(buf), core::utf8_to_fs_path(gp->status.repo_root), ec);
                            if (!ec && !rel.empty() && !rel.string().starts_with("..")) {
                                std::string rel_s = core::fs_path_to_utf8(rel);
                                for (char& c : rel_s) if (c == '\\') c = '/';
                                const char* rc = st->ed_repo ? alg_widget_get_text(st->ed_repo) : "";
                                const char* cc = st->ed_commit ? alg_widget_get_text(st->ed_commit) : "";
                                const std::string raw = core::derive_immutable_raw_url(
                                    rc ? rc : "", cc ? cc : "", rel_s);
                                if (!raw.empty() && st->ed_skill_url) {
                                    alg_widget_set_text(st->ed_skill_url, raw.c_str());
                                }
                                if (st->cb_kind && algui_combo_box_selected(st->cb_kind) == 4 && st->ed_entry) {
                                    alg_widget_set_text(st->ed_entry, rel_s.c_str());
                                }
                            }
                        }
                        if (st->lbl_msg) {
                            const std::string ok_m =
                                "已选定 SKILL.md（SHA-256: " + hex.substr(0, 12) +
                                "…），用户安装后 AI 助手将自动加载。";
                            alg_widget_set_text(st->lbl_msg, ok_m.c_str());
                        }
                    } else if (st->lbl_msg) {
                        alg_widget_set_text(st->lbl_msg, ("读取 SKILL.md 失败：" + err).c_str());
                    }
                }
#endif
                return;
            }
            if (std::strcmp(cmd, "submit") != 0 || !gp || !gp->host) return;

            auto get_txt = [](alg_widget w) -> std::string {
                const char* s = w ? alg_widget_get_text(w) : nullptr;
                return s ? std::string(s) : std::string{};
            };
            const int host_idx = st->cb_host ? algui_combo_box_selected(st->cb_host) : 0;
            const int kind_idx = st->cb_kind ? algui_combo_box_selected(st->cb_kind) : 0;
            const auto accts = core::load_git_accounts();
            const core::GitHostAccount acct = (host_idx == 1) ? accts.gitee : accts.github;
            if (!acct.connected) {
                if (st->lbl_msg) {
                    alg_widget_set_text(st->lbl_msg, "请先点击「账号…」登录对应的 GitHub 或 Gitee 账号。");
                }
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
            if (sub.kind == "ai-skill" && sub.skill_url.empty() &&
                !sub.repo_url.empty() && !sub.commit_sha.empty()) {
                sub.skill_url = core::derive_immutable_raw_url(
                    sub.repo_url, sub.commit_sha, sub.entry_path.empty() ? "SKILL.md" : sub.entry_path);
            }
            sub.host          = acct.kind;
            sub.owner         = acct.username;
            const std::string reg_spec = get_txt(st->ed_reg);
            if (const size_t sl = reg_spec.find('/');
                sl != std::string::npos && sl > 0 && sl + 1 < reg_spec.size()) {
                sub.registry_owner = reg_spec.substr(0, sl);
                sub.registry_repo  = reg_spec.substr(sl + 1);
            }
            if (sub.display_name.empty()) sub.display_name = sub.id;

            if (sub.id.empty() || sub.version.empty() || sub.repo_url.empty()) {
                if (st->lbl_msg) {
                    alg_widget_set_text(st->lbl_msg, "请填写包标识 ID、版本号与公开源仓库地址。");
                }
                return;
            }
            if (sub.kind == "compiled-module" &&
                (sub.artifact_url.empty() || sub.artifact_sha256.size() != 64)) {
                if (st->lbl_msg) {
                    alg_widget_set_text(
                        st->lbl_msg,
                        "成品模块投稿必须提供下载直链和 64 位 SHA-256（可点「选本地.ec算Hash」）。");
                }
                return;
            }
            if (sub.kind == "ai-skill" && sub.skill_url.empty() && sub.commit_sha.size() < 7) {
                if (st->lbl_msg) {
                    alg_widget_set_text(
                        st->lbl_msg,
                        "AI 技能包投稿必须填写 SKILL.md 直链或锁定 Commit SHA（可点「选 SKILL.md」）。");
                }
                return;
            }
            if (sub.kind != "compiled-module" && sub.kind != "ai-skill" && sub.commit_sha.size() < 7) {
                if (st->lbl_msg) {
                    alg_widget_set_text(st->lbl_msg, "源码投稿必须锁定 Commit SHA，请先提交并推送后再投稿。");
                }
                return;
            }

            if (st->lbl_msg) {
                alg_widget_set_text(st->lbl_msg, "正在自动 Fork 注册表仓、写入清单并创建审核 PR…");
            }
            auto alive = st->alive;
            enqueue_git_bg(gp, [gp, st, alive, acct, sub]() {
                std::string pr_url, err;
                const bool ok = core::submit_registry_pr(acct, sub, pr_url, err);
                post_to_ui(gp, [st, alive, ok, pr_url, err](IdeGitPanelState& s) {
                    if (!alive->load(std::memory_order_acquire)) return;
                    if (ok) {
                        st->last_pr_url = pr_url;
                        if (st->btn_open_pr) alg_widget_set_visible(st->btn_open_pr, 1);
                        if (st->lbl_msg) {
                            alg_widget_set_text(st->lbl_msg, ("提交审核 PR 成功：" + pr_url).c_str());
                        }
                        if (s.host) {
                            s.host->log_output(GitLogLevel::Info, "[包管理投稿] 审核 PR 已创建：" + pr_url);
                            s.host->show_toast("已自动创建包管理审核 PR！", 1);
                        }
                    } else {
                        if (st->lbl_msg) {
                            alg_widget_set_text(st->lbl_msg, ("提交失败：" + err).c_str());
                        }
                        if (s.host) {
                            s.host->log_output(GitLogLevel::Error, "[包管理投稿] " + err);
                            s.host->show_toast("提交包管理审核失败", 3);
                        }
                    }
                });
            });
        },
        show);
}

} // namespace easycore_ide::git
