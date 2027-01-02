#pragma once

// 命令行解析：用 cxxopts（与原版同一套开源 CLI）解析，替代手写扫描。
//
// 语法：easyc [command] [source.e] [options]
//   命令: dump / check / info / ast / refs / scan / ir / reach / merge / version
//   选项: -v/--verbose、--tables、--preview N、--password=…、编译开关、--help
//
// 解析失败返回 Diagnostic（C 系列），成功返回填好的 CommandLine；
// 命令与源文件的组合由这里校验，main 只负责分发。

#include <cstddef>
#include <expected>
#include <limits>
#include <optional>
#include <string>
#include <vector>

#include "easyc/config/options.hpp"
#include "easyc/diagnostic.hpp"

namespace easyc::config {

enum class Command {
    None,     // 没给命令：main 打印用法
    Dump,     // 打印段链（可选解析声明表）
    Compile,  // 从模型生成 x86 Windows 程序
    Check,    // 校验归档
    Info,     // 打印工程配置/用户信息/入口/统计（-v 展开声明细节）
    Ast,      // 打印指定子程序的语句流
    Scan,     // 全量解码所有子程序的语句流，报告失败
    Refs,     // 统计某个子程序的静态调用点
    Ir,       // 打印三地址 IR（--handler 可限定一个子程序）
    Reach,    // 可达性分析（入口/事件/类模型 → 可达集合）
    Merge,    // 易模块签名声明 → 模块真实声明的合并分析
    Outline,  // AI/CLI 工程大纲（支持 --json / --merge-modules）
    Source,   // AI/CLI 可读易语言源码导出（支持 --assembly / --handler / --forms / --json）
    Search,   // AI/CLI 源码与符号全文搜索（--query，支持 --json）
    ExportEz, // 将 .e 工程导出为 Easy 文本目录工程 (.eproj/.ez)
    Doctor,   // 诊断安装目录、支持库与各平台工具链就绪状态
    Mcp,      // 以标准 stdio JSON-RPC 2.0 运行 OpenEasy MCP 服务端
    Version,  // 版本
    Help,     // --help / help [command]
};

struct CommandLine {
    Command command = Command::None;
    std::string commandText;
    std::string source;
    // .e bytes come from source. Resolve project-relative dependencies from sourceOrigin.
    std::string sourceOrigin;
    [[nodiscard]] const std::string& SourceOrigin() const {
        return sourceOrigin.empty() ? source : sourceOrigin;
    }
    std::string output;
    std::string icon;
    std::string manifest;
    bool staticLink = false;
    bool staticLib = false;
    bool debug = false;
    // Absent for normal builds. Linux receives its token at launch; Android
    // needs the token at link time for the per-session ADB socket.
    std::optional<std::string> sourceDebugToken;
    [[nodiscard]] bool DebugBuild() const noexcept { return debug || sourceDebugToken.has_value(); }
    bool checkX64 = false;
    bool targetX64 = false;
    bool targetLinuxX64 = false;
    bool targetAndroidArm64 = false;
    bool targetAndroidArmv7a = false;
    bool targetAndroidX64 = false;
    [[nodiscard]] bool Android() const noexcept { return targetAndroidArm64 || targetAndroidArmv7a || targetAndroidX64; }
    bool emitX64Ir = false;
    std::string toolchain;
    std::vector<std::string> pluginDirs;
    bool omitManifest = false;
    std::string password;
    std::vector<std::pair<std::string, std::string>> modulePasswords;
    std::string protectPassword;
    std::string protectHint;
    std::string handler;   // ast/refs/source：子程序名字或 id
    std::string assembly;  // source：按程序集/类/窗口程序集名字或 id 过滤
    std::string query;     // search：检索关键字
    bool forms = false;    // source：导出窗口/组件/事件信息
    bool json = false;     // outline/source/search：输出 UTF-8 结构化 JSON
    bool verbose = false;
    // Explicit limits override -v. Zero prints just the omitted count.
    std::optional<std::size_t> maxErrors;
    std::optional<std::size_t> maxWarnings;
    [[nodiscard]] std::size_t ErrorLimit() const {
        return maxErrors.value_or(verbose ? (std::numeric_limits<std::size_t>::max)() : 20);
    }
    [[nodiscard]] std::size_t WarningLimit() const {
        return maxWarnings.value_or(verbose ? (std::numeric_limits<std::size_t>::max)() : 20);
    }
    bool tables = false;
    bool hex = false;  // ast：每条语句附原始字节（格式取证用）
    // check/ir/reach：先合并易模块声明（宿主签名 → 模块真实声明）再分析；
    // 默认 false = 宿主未合并模型（默认行为不变）。
    bool mergeModules = false;
    std::size_t preview = 0;
    CompileOptions options;
};

// args 不含程序名（argv[0] 由调用方去掉）。
[[nodiscard]] std::expected<CommandLine, Diagnostic> ParseCommandLine(
    const std::vector<std::string>& args);

// 用法说明（传入子命令名可打印对应子命令的详细帮助，空串打印总览）。
[[nodiscard]] std::string UsageText(std::string_view topic = {});

}  // namespace easyc::config
