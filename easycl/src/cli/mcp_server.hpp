#pragma once

#include <string>

namespace easyc::cli {

// 以标准 MCP stdio（JSON-RPC 2.0，兼容换行分隔与 Content-Length 帧）运行 OpenEasy MCP 服务端。
// 向外部 AI 工具（Cursor / Claude Code / Codex / Antigravity 等）暴露支持库离线元数据、
// AI 技能（ai/skills + libs/*/SKILL.md）以及工程大纲/源码/搜索/校验/编译/工具链诊断能力。
int RunMcpServer(const std::string& toolchainOverrideUtf8);

}  // namespace easyc::cli
