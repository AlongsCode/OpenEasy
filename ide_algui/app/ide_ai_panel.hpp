#pragma once

#include <algui/algui.h>

#include <memory>
#include <string>

namespace easycore_ide {

struct IdeApp;
struct DialogSession;

// 绑定/读取右侧「AI 助手」停靠槽句柄（由 build_ide 创建停靠面板后登记，封装在 AiSubsystem 内）
void set_ai_panel_slot(IdeApp& app, alg_widget slot);
alg_widget ai_panel_slot(const IdeApp& app) noexcept;

// 将右侧「AI 助手」停靠面板挂载到已登记的停靠槽（由 build_ide 调用）
void mount_ai_panel(IdeApp& app);

// 显示并激活右侧「AI 助手」面板，可选聚焦底部输入框
void show_ai_panel(IdeApp& app, bool focus_input = true);

// 切换右侧「AI 助手」面板可见性（返回 false 表示停靠区或槽位未初始化）
bool toggle_ai_panel(IdeApp& app);

// 刷新面板主题配色与顶栏模型/撤销状态
void refresh_ai_panel_theme(IdeApp& app);
void refresh_ai_panel_header(IdeApp& app);

// 打开 AI 模型设置模态对话框（show=false 返回 DialogSession 供无头渲染/截图自测）
std::unique_ptr<DialogSession> open_ai_settings_dialog(IdeApp& app, bool show = true);

// 发起一轮 AI 对话
bool start_ai_panel_turn(IdeApp& app, const std::string& prompt_utf8);

// 立即取消正在运行的 AI 对话轮次
void stop_ai_panel_turn(IdeApp& app);

// 撤销 AI 上一轮对工程的全部修改并刷新 IDE 视图
bool undo_ai_panel_last_turn(IdeApp& app);

// 安全压缩较早对话历史（不拆分工具调用对），释放上下文预算
bool compact_ai_panel_history(IdeApp& app);

// 清空对话历史并开启新对话
void reset_ai_panel_conversation(IdeApp& app);

// 新建/打开/关闭工程前安全中止运行中的 AI 轮次、清空会话与跨工程撤销快照并刷新面板
void reset_ai_panel_for_project_change(IdeApp& app);

// 重新扫描内置/用户/支持库/工程 AI 技能（安装社区 AI Skill 或附带 SKILL.md 的模块后立即生效）
void reload_ai_panel_skills(IdeApp& app);

// 主线程事件泵：执行工作线程编组的 run_on_ui_thread 任务并刷新流式对话 UI
void pump_ai_panel_ui(IdeApp& app);

bool is_ai_panel_running(const IdeApp& app) noexcept;
bool can_undo_ai_panel_turn(const IdeApp& app) noexcept;

// 退出前安全停止工作线程与定时器，唤醒阻塞中的编组任务
void shutdown_ai_panel(IdeApp& app);

} // namespace easycore_ide
