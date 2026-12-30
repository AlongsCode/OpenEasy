#pragma once

#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_build_service.hpp"
#include "ide_core/ide_code_compiler.hpp"
#include "ide_core/ide_project_store.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace easycore_ide::core {

// 分层知识规范与按需技能加载器（AGENTS.md + skills/*/SKILL.md + libs/*/SKILL.md）
//   优先级：工程目录 > 用户配置目录 > 内置目录（<install_root>/ai 或开发态 tools/ai）> 支持库随带技能（libs/<库名>/SKILL.md）

struct AiSkillEntry {
    std::string name;         // YAML frontmatter name（回退目录名或 lib-<库短名>）
    std::string description;  // YAML frontmatter description
    std::string source;       // "builtin" | "library" | "user" | "project"
    std::string path_utf8;    // SKILL.md 完整路径
    std::string library_stem; // 非空表示支持库随带技能（如 "esql" / "Exmlrpc"），仅工程启用该库时注入 System Prompt
};

struct AiWorkspaceKnowledge {
    std::string               merged_agents_md;
    std::vector<std::string>  agents_sources;
    std::vector<AiSkillEntry> skills;
};

AiWorkspaceKnowledge load_ai_workspace_knowledge(const std::string& install_root_utf8 = {},
                                                 const std::string& config_dir_utf8 = {},
                                                 const std::string& project_dir_utf8 = {});

bool read_ai_skill_content(const AiWorkspaceKnowledge& knowledge,
                           std::string_view skill_name,
                           std::string& out_content,
                           std::string& out_error);

// 宿主 UI / 编译器桥接回调（使 ide_core 保持零 UI 耦合）

struct AiLocalModuleInfo {
    std::string name;
    std::string file_name;
    std::string path;
    std::string version;
    bool        encrypted = false;
    bool        referenced = false;
    bool        is_legacy = false;
};

struct AiToolExecutionResult {
    bool        ok = false;
    bool        mutated_project = false;
    std::string result_json;
};

struct AiHostHooks {
    std::function<void(std::function<void()>)> run_on_ui_thread;
    std::function<bool(size_t form_idx,
                       const std::string& layout_json,
                       const std::string* style_css,
                       const char* desc,
                       std::string& out_err)> commit_universal_ui;
    std::function<bool(size_t form_idx,
                       std::string& out_png_path,
                       int& out_w,
                       int& out_h,
                       std::string& out_err)> capture_designer_preview;
    std::function<void(const IdeProjectDoc&,
                       std::vector<BuildDiagnostic>& out_diags,
                       std::string& out_summary)> run_external_check;
    std::function<void()> on_project_mutated;
    std::function<std::vector<std::string>()> list_available_libraries;
    std::function<bool(const std::string& stem, std::string& out_err)> enable_library;
    // 本地 .ec 易模块目录枚举与增/删/重载（未挂载时由 ide_core 回退默认目录直接执行）
    std::function<std::vector<AiLocalModuleInfo>()> list_local_modules;
    std::function<bool(const std::string& name_or_path,
                       const std::string& password,
                       std::string& out_name,
                       std::string& out_path,
                       std::string& out_err)> add_module;
    std::function<bool(const std::string& name_or_path,
                       std::string& out_name,
                       std::string& out_err)> remove_module;
    std::function<bool(const std::string& name_or_path,
                       const std::string& password,
                       std::string& out_name,
                       bool& out_changed,
                       std::string& out_err)> reload_module;
    // 按控件名写入 Win32 控件属性（如 标题/内容/背景颜色），并同步回工程文档
    std::function<bool(size_t form_idx,
                       const std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>>& unit_props,
                       std::string& out_err)> apply_win32_properties;
    // 读取 Win32 窗体各控件实时 FNE 属性（供 read_form_ui 回显标题/内容/边框等真实值）
    std::function<bool(size_t form_idx,
                       std::vector<std::vector<std::pair<std::string, std::string>>>& out_unit_props)> read_win32_properties;
    // 外部 MCP / CLI 工具扩展（工作线程调用，作为内置 20 项工具的补充，不取代内置 AI 主循环）
    std::function<std::vector<AiToolDefinition>(std::atomic<bool>* cancel)> list_external_tools;
    std::function<AiToolExecutionResult(const std::string& tool_name,
                                        const std::string& arguments_json,
                                        std::vector<AiImageAttachment>& out_images,
                                        std::atomic<bool>* cancel)> execute_external_tool;
};

// 工具注册表与单工具直接调用接口（20 项内置 IDE 工具）

std::vector<AiToolDefinition> builtin_ai_tool_definitions();

bool is_ai_write_tool(std::string_view tool_name) noexcept;

// UTF-8 码点安全的超大工具输出首尾截断（Tier-1 防撑爆上下文）
std::string truncate_ai_tool_output_utf8(std::string_view text,
                                         size_t max_codepoints = 12000,
                                         size_t head_codepoints = 7500,
                                         size_t tail_codepoints = 4000);

// 递归按键排序规范化 JSON 参数字符串（用于重复工具调用检测）
std::string canonicalize_ai_json_args(std::string_view raw_json);

// 检测服务端错误是否属于上下文长度超限（触发自动裁剪/压缩后重试）
bool is_ai_context_overflow_error(int32_t http_status, std::string_view error_text) noexcept;

// Tier-2 免模型工具结果剪枝与历史图片卸载（仅作用于请求视图，不破坏 UI 展示历史）
struct AiContextPruneOptions {
    size_t keep_recent_blocks = 4;
    size_t tool_result_threshold_chars = 2000;
    size_t tool_result_head_chars = 600;
    size_t tool_result_tail_chars = 400;
    size_t max_recent_image_messages = 2;
    size_t max_total_images = 6;
    size_t max_total_image_base64_bytes = 8u * 1024u * 1024u;
    bool   aggressive = false;
};

struct AiContextPruneStats {
    size_t pruned_tool_results = 0;
    size_t saved_chars = 0;
    size_t offloaded_images = 0;
    size_t saved_image_bytes = 0;
};

std::vector<AiChatMessage> prune_ai_messages_for_request(
    const std::vector<AiChatMessage>& history,
    const AiContextPruneOptions& opts = {},
    AiContextPruneStats* out_stats = nullptr);

// 重复工具调用循环守卫（连续相同工具+规范化参数达到 3/5/8 次时逐级注入提醒，防止弱模型死循环）
class AiRepeatToolGuard {
public:
    void reset() noexcept {
        last_sig_.clear();
        consecutive_count_ = 0;
    }

    std::string record_and_maybe_remind(std::string_view tool_name, std::string_view arguments_json);
    int32_t consecutive_count() const noexcept { return consecutive_count_; }

private:
    std::string last_sig_;
    int32_t     consecutive_count_ = 0;
};

AiToolExecutionResult execute_ai_tool(std::string_view tool_name,
                                      std::string_view arguments_json,
                                      IdeProjectDoc& doc,
                                      const SdkMetadataIndex& sdk,
                                      const AiWorkspaceKnowledge& knowledge,
                                      const AiHostHooks& hooks = {});

// L3 ReAct Agent 会话（多轮历史 + 流式事件 + 每轮原子工程快照撤销 + 可替换传输）

using AiCompletionFn = std::function<AiCompletionResponse(const AiCompletionRequest&,
                                                          const AiStreamCallbacks&,
                                                          std::atomic<bool>*)>;

struct AiAgentCallbacks {
    std::function<void(std::string_view)>                                                      on_text_delta;
    std::function<void(std::string_view)>                                                      on_reasoning_delta;
    std::function<void(const std::string& call_id, const std::string& tool, const std::string& args_json)> on_tool_start;
    std::function<void(const std::string& call_id, const std::string& tool, bool ok, const std::string& result_json)> on_tool_finish;
    std::function<void(std::string_view)>                                                      on_status;
    std::function<void(const AiTokenUsage& step_usage,
                       const AiTokenUsage& cumulative_usage,
                       int64_t estimated_context_tokens)>                                      on_usage;
    std::function<void(const std::string& final_text)>                                         on_complete;
    std::function<void(const std::string& error)>                                              on_error;
};

struct AiAgentTurnResult {
    bool         ok = false;
    bool         cancelled = false;
    int32_t      steps_executed = 0;
    int32_t      tool_calls_executed = 0;
    bool         project_modified = false;
    std::string  final_text;
    std::string  error;
    AiTokenUsage usage;
    AiTokenUsage cumulative_usage;
    int64_t      estimated_context_tokens = 0;
};

class AiAgentSession {
public:
    AiAgentSession();

    void reset();
    void restore_history(std::vector<AiChatMessage> history) {
        history_ = std::move(history);
        last_turn_snapshot_.reset();
        last_turn_usage_ = {};
        cumulative_usage_ = {};
        last_provider_prompt_tokens_ = 0;
    }
    void set_completion_fn(AiCompletionFn fn);
    void set_workspace_knowledge(AiWorkspaceKnowledge knowledge);
    const AiWorkspaceKnowledge& workspace_knowledge() const noexcept { return knowledge_; }
    const std::vector<AiChatMessage>& history() const noexcept { return history_; }
    const AiTokenUsage& last_turn_usage() const noexcept { return last_turn_usage_; }
    const AiTokenUsage& cumulative_usage() const noexcept { return cumulative_usage_; }

    int64_t estimate_context_tokens(const IdeProjectDoc& doc, const IdeAiSettings& settings) const;

    bool compact_history(const IdeAiSettings& settings,
                         std::string* out_summary = nullptr,
                         std::atomic<bool>* cancel = nullptr);

    AiAgentTurnResult run_turn(const std::string& user_message,
                               const IdeAiSettings& settings,
                               IdeProjectDoc& doc,
                               const SdkMetadataIndex& sdk,
                               const AiHostHooks& hooks = {},
                               const AiAgentCallbacks& callbacks = {},
                               std::atomic<bool>* cancel = nullptr,
                               std::vector<AiImageAttachment> images = {});

    bool can_undo_last_turn() const noexcept { return last_turn_snapshot_.has_value(); }
    bool undo_last_turn(IdeProjectDoc& doc,
                        const AiHostHooks& hooks = {},
                        std::string* out_error = nullptr);

private:
    std::string build_system_prompt(const IdeProjectDoc& doc, const IdeAiSettings& settings) const;
    int64_t estimate_context_tokens_with_prompt(std::string_view sys_prompt) const;

    AiCompletionFn                     completion_fn_;
    bool                               has_custom_completion_fn_ = false;
    AiWorkspaceKnowledge               knowledge_;
    bool                               has_explicit_knowledge_ = false;
    std::vector<AiChatMessage>         history_;
    std::optional<eobjparse::Project>  last_turn_snapshot_;
    bool                               last_turn_prev_dirty_ = false;
    AiTokenUsage                       last_turn_usage_;
    AiTokenUsage                       cumulative_usage_;
    int64_t                            last_provider_prompt_tokens_ = 0;
};

} // namespace easycore_ide::core
