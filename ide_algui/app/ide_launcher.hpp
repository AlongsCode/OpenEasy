#pragma once

#include "ide_core/ide_project_store.hpp"
#include <algui/algui.h>
#include <string>

namespace easycore_ide {

struct IdeApp;

enum class LauncherPage : int32_t {
    Start     = 0, // VS 2026 风格「开始」页（最近工程 + 快速操作）
    Templates = 1, // VS 2026 风格「创建新工程」模板筛选与富卡片页
    Configure = 2, // 「配置新工程」名称 / 路径 / 移动端包名页
};

enum class LauncherAction : int32_t {
    Closed = 0,          // 关闭启动窗（启动阶段直接退出，IDE 内弹窗则取消）
    ContinueWithoutCode, // 继续但无代码 -> 进入空工作区
    OpenProjectFile,     // 打开指定 .e / .eproj 文件（project_path）
    OpenProjectDialog,   // 拉起打开已有工程文件选择器
    OpenFolderDialog,    // 拉起打开工程目录选择器（或已选定 project_dir）
    CloneGitRepo,        // 进入主窗并拉起 Git 克隆对话框
    CreateProject,       // 创建新工程（template_kind / project_name / project_dir / mobile_package）
};

struct LauncherResult {
    LauncherAction            action = LauncherAction::Closed;
    core::ProjectTemplateKind template_kind = core::ProjectTemplateKind::WinForm;
    std::string               project_name;
    std::string               project_dir;
    std::string               project_path;
    std::string               mobile_package;
};

// 模板持久化键与 ProjectTemplateKind 互转（存入 settings.json ui.recentTemplates）
const char* launcher_template_key(core::ProjectTemplateKind kind) noexcept;
bool launcher_template_from_key(std::string_view key, core::ProjectTemplateKind& out) noexcept;

// 阶段 0：品牌缓动闪屏（萌乐式分层斜切缓动 + VS 2026 现代折面；点击或 Esc 秒跳过）
void run_ide_splash(alg_engine engine, bool light_theme,
                    const char* status_utf8 = "正在初始化易镜运行环境...");

// 阶段 1–3：VS 2026 风格独立开始 / 创建新工程向导窗（带页面横向缓动滑入切换）
// owner_win == 0 为启动期独立顶层窗；非 0 为 IDE 内部新建工程向导模态窗
LauncherResult run_ide_launcher(IdeApp& app,
                                LauncherPage initial_page = LauncherPage::Start,
                                alg_window owner_win = 0);

// 离线渲染闪屏与向导各页暗/亮 PNG 预览图，供视觉验收与回归使用
bool render_ide_launcher_previews(IdeApp& app, const std::string& out_dir_utf8);

// 写入移动原生工程自定义包名到已保存的 .eproj 清单
void apply_launcher_mobile_package_override(const std::string& eproj_path_utf8,
                                            const std::string& mobile_package);

} // namespace easycore_ide
