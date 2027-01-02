#pragma once

// 编译期 宏(...) 插件客户端内部共享协议定义与 IPC 声明。
// 仅限 easycl/src/semantics/macro_plugin*.cpp 与 easycl/tools/macrohost32/ 包含。

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "easyc/diagnostic.hpp"
#include "easyc/projection/input.hpp"
#include "easyc/types.hpp"

namespace easyc::semantics::macro_detail {

inline constexpr u32 kMdtInt = 1u;
inline constexpr u32 kMdtInt64 = 2u;
inline constexpr u32 kMdtFloat = 3u;
inline constexpr u32 kMdtDouble = 4u;
inline constexpr u32 kMdtBool = 5u;
inline constexpr u32 kMdtDateTime = 6u;
inline constexpr u32 kMdtText = 7u;
inline constexpr u32 kMdtBin = 8u;
inline constexpr u32 kMdtCode = 9u;

inline constexpr u32 kMacroWireMagic = 0x4D414331u;  // "MAC1"
inline constexpr u32 kMacroOpEval = 1u;
inline constexpr u32 kMacroOpShutdown = 2u;
inline constexpr u32 kMacroStatusOk = 0u;
inline constexpr u32 kMacroStatusError = 1u;

inline constexpr std::size_t kMaxMacroPayloadBytes = 64u * 1024u * 1024u;
inline constexpr std::size_t kMaxMacroArrayElements = 1u * 1024u * 1024u;
inline constexpr std::size_t kMaxMacroTextBytes = 16u * 1024u * 1024u;

struct WireArg {
    u32 mdt = 0u;
    bool isArray = false;
    u32 low = 0u;
    u32 high = 0u;
    // isArray==false 且 mdt 为 Text/Bin 时存原始字节；
    // isArray==true 时存 [u32 count][打包元素字节流]（与 32 位宏插件 ABI 布局一致）。
    std::vector<u8> bytes;
};

struct WireScalarElement {
    u32 low = 0u;
    u32 high = 0u;
    std::string bytes;
};

struct WireResponse {
    u32 mdt = 0u;
    bool isArray = false;
    u32 low = 0u;
    u32 high = 0u;
    std::string bytes;
    std::vector<WireScalarElement> arrayElements;
};

[[nodiscard]] Diagnostic MakeMacroError(std::string code, std::string message);
[[nodiscard]] std::string DecodeMacroTextToUtf8(std::string_view raw);
[[nodiscard]] bool IsValidMacroPluginName(std::string_view name);

// 通过外部 32 位辅助进程 macrohost32.exe 执行宏插件调用（按需懒启动并复用会话）。
[[nodiscard]] std::expected<WireResponse, Diagnostic> InvokeMacroHost32(
    std::string_view pluginName,
    bool allowCode,
    const std::vector<WireArg>& args,
    const projection::Input* input);

// 关闭当前复用的 macrohost32.exe 辅助进程（若未启动则零开销返回）。
void ShutdownMacroHost32() noexcept;

}  // namespace easyc::semantics::macro_detail
