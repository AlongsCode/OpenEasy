#pragma once
#include <cstdint>

// Win32 源码调试协议。运行时完成重定位后、执行第一条用户代码前向所属调试器报告地址。
namespace easyc::source_debug {
inline constexpr std::uint32_t MapSignature = 0x53443945; // E9DS，小端（旧动态载体）
inline constexpr std::uint32_t LlvmMapSignature = 0x4C443945; // E9DL，小端（LLVM 标准链接器调试映射）
inline constexpr std::uint32_t LegacyMapSignature = 0x4d393545; // E59M
inline constexpr std::uint32_t ImageReady = 0x40655944; // 应用自定义的可继续调试事件
enum ReadyField { CodeBase, ConstantBase, VariableBase, ThreadTable, FieldCount };
inline constexpr std::uint32_t DebugStorageMode = 2;
}
