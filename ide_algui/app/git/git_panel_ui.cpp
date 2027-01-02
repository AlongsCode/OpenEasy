#include "git/git_panel_ui_internal.hpp"

#include <algui/algui_dock.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace easycore_ide::git {

namespace {

void build_panel_widgets(IdeGitPanelState& st, alg_widget slot) {
    alg_widget root = algui::column(algui::Ui(slot))
        .fill_parent(true)
        .gap(6.0f)
        .padding(6.0f, 6.0f, 6.0f, 6.0f)
        .handle();
    st.root = root;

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
    st.banner_nogit = algui::column(algui::Ui(root)).gap(6.0f).padding(8.0f, 8.0f, 8.0f, 8.0f).handle();
    algui::layout_item(st.banner_nogit).height(132.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st.banner_nogit, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st.banner_nogit, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    st.lbl_nogit = alg_label_create(st.banner_nogit, &kZeroRect,
        "未检测到 Git 环境。\n可通过「环境配置」一键安装便携版 MinGit\n（不污染系统 PATH）。");
    alg_widget_set_font_size(st.lbl_nogit, 11.5f);
    algui::layout_item(st.lbl_nogit).height(50.0f).flex_shrink(0.0f);
    st.btn_install_git = make_vbtn(st.banner_nogit, "打开环境配置安装 Git (MinGit)", 26.0f);
    alg_widget ng_row = algui::row(algui::Ui(st.banner_nogit)).gap(6.0f).handle();
    algui::layout_item(ng_row).height(24.0f).flex_shrink(0.0f);
    st.btn_dl_git = make_btn(ng_row, "Git 官网", 0.0f);
    st.btn_retry_git = make_btn(ng_row, "重新检测", 0.0f);

    // 2) 旧版二进制 .e 工程提示条
    st.banner_legacy_e = algui::row(algui::Ui(root))
        .gap(6.0f).padding(6.0f, 5.0f, 6.0f, 5.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st.banner_legacy_e).height(34.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st.banner_legacy_e, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st.banner_legacy_e, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    st.lbl_legacy_e = alg_label_create(st.banner_legacy_e, &kZeroRect, "二进制 .e 工程建议转 Easy 以支持行级 Diff");
    alg_widget_set_font_size(st.lbl_legacy_e, 11.0f);
    algui::layout_item(st.lbl_legacy_e).flex_grow(1.0f).height(22.0f);
    st.btn_convert_easy = make_btn(st.banner_legacy_e, "转 Easy", 58.0f, 22.0f);

    // 3) 非 Git 仓库引导卡
    st.card_norepo = algui::column(algui::Ui(root)).gap(8.0f).padding(10.0f, 10.0f, 10.0f, 10.0f).handle();
    algui::layout_item(st.card_norepo).height(216.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st.card_norepo, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st.card_norepo, ALG_STYLE_BORDER_RADIUS, 6.0f, ALG_STYLE_ANY_STATE);
    st.lbl_norepo = alg_label_create(st.card_norepo, &kZeroRect,
        "当前工程尚未启用 Git 版本控制。\n启用后支持行级 Diff、随时回滚\n与 GitHub / Gitee 云端同步。");
    alg_widget_set_font_size(st.lbl_norepo, 11.5f);
    algui::layout_item(st.lbl_norepo).height(52.0f).flex_shrink(0.0f);
    st.btn_init_repo = make_vbtn(st.card_norepo, "初始化本地 Git 仓库", 28.0f);
    st.btn_norepo_publish = make_vbtn(st.card_norepo, "一键发布到 GitHub / Gitee…", 26.0f);
    st.btn_norepo_clone = make_vbtn(st.card_norepo, "从 GitHub / Gitee 克隆工程…", 26.0f);
    st.btn_norepo_accounts = make_vbtn(st.card_norepo, "GitHub / Gitee 账号与身份…", 24.0f);

    // 4) 活跃仓库主区域
    st.repo_area = algui::column(algui::Ui(root)).gap(6.0f).handle();
    algui::layout_item(st.repo_area).flex_grow(1.0f);

    // 分支行
    st.row_branch = algui::row(algui::Ui(st.repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st.row_branch).height(26.0f).flex_shrink(0.0f);
    st.cb_branch = alg_widget_create_ex(st.row_branch, ALGUI_CLASS_COMBO_BOX, &kZeroRect);
    alg_widget_set_font_size(st.cb_branch, 11.5f);
    algui::layout_item(st.cb_branch).flex_grow(1.0f).height(24.0f);
    st.btn_new_branch = make_btn(st.row_branch, "+分支", 44.0f);
    st.btn_refresh = make_btn(st.row_branch, "刷新", 40.0f);
    st.btn_accounts = make_btn(st.row_branch, "账号", 40.0f);

    // 云端同步行
    st.row_sync = algui::row(algui::Ui(st.repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st.row_sync).height(24.0f).flex_shrink(0.0f);
    st.btn_pull = make_btn(st.row_sync, "拉取", 0.0f);
    st.btn_push = make_btn(st.row_sync, "推送", 0.0f);
    st.btn_sync = make_btn(st.row_sync, "同步", 0.0f);
    st.btn_dual_push = make_btn(st.row_sync, "双推", 42.0f);

    // 发布与包市场投稿行
    st.row_publish = algui::row(algui::Ui(st.repo_area)).gap(4.0f).align_items(ALGUI_ALIGN_CENTER).handle();
    algui::layout_item(st.row_publish).height(24.0f).flex_shrink(0.0f);
    st.btn_publish = make_btn(st.row_publish, "发布仓库…", 0.0f);
    st.btn_submit_pkg = make_btn(st.row_publish, "提交包审核…", 0.0f);

    // 合并冲突提示与一键解决卡（仅存在冲突/合并/变基时显示）
    st.banner_conflict = algui::column(algui::Ui(st.repo_area))
        .gap(5.0f).padding(7.0f, 6.0f, 7.0f, 6.0f).handle();
    algui::layout_item(st.banner_conflict).height(64.0f).flex_shrink(0.0f);
    alg_widget_set_style_number(st.banner_conflict, ALG_STYLE_BORDER_WIDTH, 1.0f, ALG_STYLE_ANY_STATE);
    alg_widget_set_style_number(st.banner_conflict, ALG_STYLE_BORDER_RADIUS, 5.0f, ALG_STYLE_ANY_STATE);
    st.lbl_conflict = alg_label_create(st.banner_conflict, &kZeroRect, "存在合并冲突");
    alg_widget_set_font_size(st.lbl_conflict, 11.0f);
    algui::layout_item(st.lbl_conflict).height(20.0f).flex_shrink(0.0f);
    alg_widget conf_row = algui::row(algui::Ui(st.banner_conflict)).gap(4.0f).handle();
    algui::layout_item(conf_row).height(22.0f).flex_shrink(0.0f);
    st.btn_conf_ours_all = make_btn(conf_row, "全用本地", 0.0f, 22.0f);
    st.btn_conf_theirs_all = make_btn(conf_row, "全用远程", 0.0f, 22.0f);
    st.btn_conf_abort = make_btn(conf_row, "中止合并", 0.0f, 22.0f);
    alg_widget_set_visible(st.banner_conflict, 0);

    // 子页切换行
    st.row_tabs = algui::row(algui::Ui(st.repo_area)).gap(4.0f).handle();
    algui::layout_item(st.row_tabs).height(24.0f).flex_shrink(0.0f);
    st.btn_tab_changes = make_btn(st.row_tabs, "更改 (0)", 0.0f);
    st.btn_tab_history = make_btn(st.row_tabs, "历史", 0.0f);
    st.btn_tab_remotes = make_btn(st.row_tabs, "远程", 0.0f);

    // ---- 子页 0：更改 ----
    st.view_changes = algui::column(algui::Ui(st.repo_area)).gap(5.0f).handle();
    algui::layout_item(st.view_changes).flex_grow(1.0f);

    st.ed_commit_msg = alg_widget_create_ex(st.view_changes, ALGUI_CLASS_EDIT_BOX, &kZeroRect);
    alg_widget_set_font_size(st.ed_commit_msg, 11.5f);
    algui_edit_box_set_multiline(st.ed_commit_msg, 1);
    algui_edit_box_set_placeholder(st.ed_commit_msg, "输入提交说明（Ctrl+Enter 快速提交）...");
    algui::layout_item(st.ed_commit_msg).height(52.0f).flex_shrink(0.0f);

    alg_widget cm_row = algui::row(algui::Ui(st.view_changes)).gap(4.0f).handle();
    algui::layout_item(cm_row).height(26.0f).flex_shrink(0.0f);
    st.btn_commit = make_btn(cm_row, "提交 (Commit)", 0.0f, 26.0f);
    st.btn_ai_msg = make_btn(cm_row, "AI 写说明", 70.0f, 26.0f);

    alg_widget act_row = algui::row(algui::Ui(st.view_changes)).gap(4.0f).handle();
    algui::layout_item(act_row).height(22.0f).flex_shrink(0.0f);
    st.btn_stage_all = make_btn(act_row, "+全暂", 0.0f, 22.0f);
    st.btn_unstage_all = make_btn(act_row, "-取消", 0.0f, 22.0f);
    st.btn_diff_sel = make_btn(act_row, "对比", 0.0f, 22.0f);
    st.btn_discard_sel = make_btn(act_row, "回滚", 0.0f, 22.0f);

    st.lv_changes = alg_widget_create_ex(st.view_changes, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st.lv_changes).flex_grow(1.0f);
    {
        const float widths[3] = {30.0f, 52.0f, 0.0f};
        const char* titles[3] = {"态", "区", "文件（双击查看 Diff）"};
        algui_list_view_set_columns(st.lv_changes, widths, titles, 3);
        algui_list_view_set_view_mode(st.lv_changes, ALG_LIST_VIEW_REPORT);
    }

    // ---- 子页 1：历史 ----
    st.view_history = algui::column(algui::Ui(st.repo_area)).gap(5.0f).handle();
    algui::layout_item(st.view_history).flex_grow(1.0f);

    st.lv_commits = alg_widget_create_ex(st.view_history, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st.lv_commits).flex_grow(1.0f);
    {
        const float widths[3] = {58.0f, 0.0f, 100.0f};
        const char* titles[3] = {"提交", "说明", "时间"};
        algui_list_view_set_columns(st.lv_commits, widths, titles, 3);
        algui_list_view_set_view_mode(st.lv_commits, ALG_LIST_VIEW_REPORT);
    }

    alg_widget hist_act = algui::row(algui::Ui(st.view_history)).gap(4.0f).handle();
    algui::layout_item(hist_act).height(22.0f).flex_shrink(0.0f);
    st.btn_hist_diff = make_btn(hist_act, "查看文件 Diff", 0.0f, 22.0f);
    st.btn_hist_restore = make_btn(hist_act, "还原到此版本", 0.0f, 22.0f);

    st.lv_commit_files = alg_widget_create_ex(st.view_history, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st.lv_commit_files).height(140.0f).flex_shrink(0.0f);
    {
        const float widths[2] = {28.0f, 0.0f};
        const char* titles[2] = {"态", "本次提交涉及的文件"};
        algui_list_view_set_columns(st.lv_commit_files, widths, titles, 2);
        algui_list_view_set_view_mode(st.lv_commit_files, ALG_LIST_VIEW_REPORT);
    }

    // ---- 子页 2：远程 ----
    st.view_remotes = algui::column(algui::Ui(st.repo_area)).gap(5.0f).handle();
    algui::layout_item(st.view_remotes).flex_grow(1.0f);

    st.lv_remotes = alg_widget_create_ex(st.view_remotes, ALGUI_CLASS_LIST_VIEW, &kZeroRect);
    algui::layout_item(st.lv_remotes).flex_grow(1.0f);
    {
        const float widths[3] = {56.0f, 54.0f, 0.0f};
        const char* titles[3] = {"名称", "平台", "仓库地址"};
        algui_list_view_set_columns(st.lv_remotes, widths, titles, 3);
        algui_list_view_set_view_mode(st.lv_remotes, ALG_LIST_VIEW_REPORT);
    }

    alg_widget rem_row1 = algui::row(algui::Ui(st.view_remotes)).gap(4.0f).handle();
    algui::layout_item(rem_row1).height(24.0f).flex_shrink(0.0f);
    st.btn_rem_publish = make_btn(rem_row1, "发布到 GitHub/Gitee…", 0.0f);
    st.btn_rem_add = make_btn(rem_row1, "+添加远程", 74.0f);

    alg_widget rem_row2 = algui::row(algui::Ui(st.view_remotes)).gap(4.0f).handle();
    algui::layout_item(rem_row2).height(24.0f).flex_shrink(0.0f);
    st.btn_rem_push = make_btn(rem_row2, "推送选中", 0.0f);
    st.btn_rem_dual = make_btn(rem_row2, "一键双推", 0.0f);
    st.btn_rem_del = make_btn(rem_row2, "移除", 46.0f);

    // 底部状态行
    st.lbl_footer = alg_label_create(root, &kZeroRect, "就绪");
    alg_widget_set_font_size(st.lbl_footer, 11.0f);
    algui::layout_item(st.lbl_footer).height(18.0f).flex_shrink(0.0f);
}

} // namespace

void set_git_busy(IdeGitPanelState& st, bool on, const std::string& msg) {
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

void sync_panel_ui(IdeGitPanelState& st) {
    if (!st.root || !st.host) return;
    const bool lt = st.host->is_light_theme();
    const bool has_git = st.status.git_available;
    const bool is_repo = has_git && st.status.is_repo;
    const bool is_legacy_e = st.host->is_legacy_binary_project();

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
        const bool in_conflict =
            (st.status.conflict_count > 0 || st.status.merge_in_progress || st.status.rebase_in_progress);
        if (st.banner_conflict) alg_widget_set_visible(st.banner_conflict, in_conflict ? 1 : 0);
        if (st.lbl_conflict && in_conflict) {
            std::string ct;
            if (st.status.conflict_count > 0) {
                ct = "存在 " + std::to_string(st.status.conflict_count) +
                     " 个合并冲突：双击对比或右键选保留方";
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

        detail::style_git_btn(st.btn_tab_changes, lt, false, st.active_subtab == 0);
        detail::style_git_btn(st.btn_tab_history, lt, false, st.active_subtab == 1);
        detail::style_git_btn(st.btn_tab_remotes, lt, false, st.active_subtab == 2);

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
                const char* cells[3] = {
                    r.name.c_str(),
                    core::git_host_display_name(r.host),
                    r.push_url.c_str(),
                };
                algui_list_view_add_row(st.lv_remotes, cells, 3);
            }
        }
    }

    set_git_busy(st, st.busy, st.busy_text);
    if (st.host->main_window()) {
        st.host->sync_status_and_title();
        alg_widget_invalidate(st.root);
    }
}

void mount_panel_ui(IdeGitHost& host) {
    alg_widget slot = host.git_slot();
    auto st = host.git_state();
    if (!slot || !st) return;

    build_panel_widgets(*st, slot);
    detail::bind_panel_events(host, *st);
    refresh_panel_theme(host);
    sync_panel_ui(*st);
}

void show_panel_ui(IdeGitHost& host) {
    alg_widget dock = host.dock();
    alg_widget slot = host.git_slot();
    if (!dock || !slot) return;
    algui::DockPane(dock).set_pane_visible(slot, true).select(slot);
    trigger_git_refresh(host, true);
}

void refresh_panel_theme(IdeGitHost& host) {
    auto st_ptr = host.git_state();
    if (!st_ptr || !st_ptr->root) return;
    auto& st = *st_ptr;
    const bool lt = host.is_light_theme();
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

    detail::style_git_btn(st.btn_install_git, lt, true);
    detail::style_git_btn(st.btn_dl_git, lt);
    detail::style_git_btn(st.btn_retry_git, lt);
    detail::style_git_btn(st.btn_convert_easy, lt, true);
    detail::style_git_btn(st.btn_init_repo, lt, true);
    detail::style_git_btn(st.btn_norepo_publish, lt);
    detail::style_git_btn(st.btn_norepo_clone, lt);
    detail::style_git_btn(st.btn_norepo_accounts, lt);
    detail::style_git_btn(st.btn_new_branch, lt);
    detail::style_git_btn(st.btn_refresh, lt);
    detail::style_git_btn(st.btn_accounts, lt);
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
    detail::style_git_btn(st.btn_pull, lt);
    detail::style_git_btn(st.btn_push, lt);
    detail::style_git_btn(st.btn_sync, lt);
    detail::style_git_btn(st.btn_dual_push, lt, true);
    detail::style_git_btn(st.btn_publish, lt);
    detail::style_git_btn(st.btn_submit_pkg, lt, false, true);
    detail::style_git_btn(st.btn_conf_ours_all, lt);
    detail::style_git_btn(st.btn_conf_theirs_all, lt);
    detail::style_git_btn(st.btn_conf_abort, lt, false, false, true);
    detail::style_git_btn(st.btn_tab_changes, lt, false, st.active_subtab == 0);
    detail::style_git_btn(st.btn_tab_history, lt, false, st.active_subtab == 1);
    detail::style_git_btn(st.btn_tab_remotes, lt, false, st.active_subtab == 2);
    detail::style_git_btn(st.btn_commit, lt, true);
    detail::style_git_btn(st.btn_ai_msg, lt);
    detail::style_git_btn(st.btn_stage_all, lt);
    detail::style_git_btn(st.btn_unstage_all, lt);
    detail::style_git_btn(st.btn_diff_sel, lt);
    detail::style_git_btn(st.btn_discard_sel, lt, false, false, true);
    detail::style_git_btn(st.btn_hist_diff, lt);
    detail::style_git_btn(st.btn_hist_restore, lt, false, false, true);
    detail::style_git_btn(st.btn_rem_publish, lt, true);
    detail::style_git_btn(st.btn_rem_add, lt);
    detail::style_git_btn(st.btn_rem_push, lt);
    detail::style_git_btn(st.btn_rem_dual, lt, true);
    detail::style_git_btn(st.btn_rem_del, lt, false, false, true);

    detail::style_git_edit(st.ed_commit_msg, lt);
    detail::style_git_listview(st.lv_changes, lt);
    detail::style_git_listview(st.lv_commits, lt);
    detail::style_git_listview(st.lv_commit_files, lt);
    detail::style_git_listview(st.lv_remotes, lt);
    alg_widget_invalidate(st.root);
}

std::string format_statusbar_summary(const IdeGitPanelState& st) {
    if (!st.status.is_repo) return {};
    const auto& gs = st.status;
    std::string out = "Git: " + (gs.branch.empty() ? "HEAD" : gs.branch);
    if (gs.ahead > 0 || gs.behind > 0) {
        out += " ↑" + std::to_string(gs.ahead) + " ↓" + std::to_string(gs.behind);
    }
    if (!gs.files.empty()) {
        out += " (" + std::to_string(gs.files.size()) + "改)";
    }
    return out;
}

} // namespace easycore_ide::git
