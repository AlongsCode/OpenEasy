#pragma once

#include <algui/algui.h>

#include <memory>
#include <string>

namespace easycore_ide {

struct IdeApp;
struct DialogSession;
struct IdeGitPanelState;

// 绑定/读取左侧「版本控制 (Git)」停靠槽句柄（由 build_ide 创建停靠面板后登记，封装在 IdeGitPanelState 内）
void set_git_panel_slot(IdeApp& app, alg_widget slot);
alg_widget git_panel_slot(const IdeApp& app) noexcept;

// 将左侧「版本控制 (Git)」停靠面板挂载到已登记的停靠槽（由 build_ide 调用）
void mount_git_panel(IdeApp& app);

// 显示并聚焦「版本控制」停靠面板
void show_git_panel(IdeApp& app);

// 切换左侧「版本控制」停靠面板可见性（返回 false 表示停靠区或槽位未初始化）
bool toggle_git_panel(IdeApp& app);

// 刷新面板主题配色
void refresh_git_panel_theme(IdeApp& app);

// 工程切换 / 保存 / 外部变更后异步刷新 Git 状态与底部状态栏分支徽标
void refresh_git_panel_status(IdeApp& app, bool force_reload_commits = false);

// 返回状态栏 Git 简短摘要（如 "Git: main ↑1 ↓0" 或空串）
std::string git_panel_statusbar_summary(const IdeApp& app);

// 打开 GitHub / Gitee 账号与 Git 身份配置对话框（show=false 供无头自测）
std::unique_ptr<DialogSession> open_git_accounts_dialog(IdeApp& app, bool show = true);

// 打开「一键发布到 GitHub / Gitee（支持双远程）」对话框
std::unique_ptr<DialogSession> open_git_publish_dialog(IdeApp& app, bool show = true);

// 打开「从 GitHub / Gitee 克隆并打开工程」对话框
std::unique_ptr<DialogSession> open_git_clone_dialog(IdeApp& app, bool show = true);

// 打开「上传仓库/成品模块至社区包管理审核（自动提 PR）」对话框
std::unique_ptr<DialogSession> open_git_submit_pkg_dialog(IdeApp& app, bool show = true);

// 退出前安全停止 Git 后台工作线程
void shutdown_git_panel(IdeApp& app);

} // namespace easycore_ide
