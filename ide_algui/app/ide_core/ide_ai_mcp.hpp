#pragma once

#include "ide_core/ide_ai_agent.hpp"
#include "ide_core/ide_ai_client.hpp"
#include "ide_core/ide_settings.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace easycore_ide::core {

struct AiMcpServerStatus {
    std::string              id;
    std::string              command;
    bool                     enabled = true;
    bool                     connected = false;
    std::vector<std::string> tool_names; // 原始 MCP 工具名列表
    std::string              error;
};

// 生成满足 OpenAI/Anthropic 协议约束（^[a-zA-Z0-9_-]{1,64}$）的 MCP 命名空间工具名：mcp__<server>__<tool>
std::string make_mcp_namespaced_tool_name(std::string_view server_id, std::string_view raw_tool_name);

// 跨平台外部 MCP (stdio JSON-RPC 2.0) 客户端管理器：
//   - 按配置指纹惰性启动并复用子进程（Windows 绑定 KILL_ON_JOB_CLOSE 防孤儿进程）
//   - 自动将已启用 MCP 服务的工具映射为 mcp__<server>__<tool> 挂载到内置 AI 工具表
//   - 支持取消、单次调用超时、断线自动重连一次与 MCP 图像结果回传
class AiMcpManager {
public:
    AiMcpManager();
    ~AiMcpManager();

    AiMcpManager(const AiMcpManager&) = delete;
    AiMcpManager& operator=(const AiMcpManager&) = delete;

    // 同步服务列表并拉取所有已启用 MCP 服务的工具定义（单个服务失败不影响内置 AI 与其他服务）
    std::vector<AiToolDefinition> sync_and_list_tools(const std::vector<IdeAiMcpServerConfig>& servers,
                                                      std::string_view default_cwd_utf8 = {},
                                                      std::atomic<bool>* cancel = nullptr,
                                                      std::vector<AiMcpServerStatus>* out_statuses = nullptr);

    // 临时探测一组 MCP 服务的连通性与工具清单（供设置弹窗「探测工具」按钮使用，完成后立即清理子进程）
    static std::vector<AiMcpServerStatus> probe_servers(const std::vector<IdeAiMcpServerConfig>& servers,
                                                        std::string_view default_cwd_utf8 = {},
                                                        std::atomic<bool>* cancel = nullptr);

    // 调用外部 MCP 工具（namespaced_name 格式为 mcp__<server>__<tool>）
    AiToolExecutionResult execute_tool(std::string_view namespaced_name,
                                       std::string_view arguments_json,
                                       std::vector<AiImageAttachment>& out_images,
                                       std::atomic<bool>* cancel = nullptr);

    // 立即终止全部 MCP 子进程并释放资源
    void shutdown();

private:
    struct ServerRuntime;

    struct RouteEntry {
        std::string server_id;
        std::string raw_tool_name;
    };

    std::mutex                                                      mtx_;
    std::unordered_map<std::string, std::shared_ptr<ServerRuntime>> servers_;
    std::unordered_map<std::string, RouteEntry>                     tool_routes_;
};

} // namespace easycore_ide::core
