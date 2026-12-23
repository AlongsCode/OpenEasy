#pragma once

// 段 0x0A（辅助信息段 1 AuxInfo1 —— 事件绑定表）：
//   紧密排列的 16 字节四元组 { formId, unitId, eventIndex, handlerId }。
// 已对照原版 e.exe:0x455AC0 / 0x455B50 / 0x45DE6F 核对。

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

struct EventBindingRecord {
    u32 formId = 0;
    u32 unitId = 0;
    i32 eventIndex = 0; // <0 表示内置窗口事件（-1..-12），>=0 表示支持库组件事件索引
    u32 handlerId = 0;
};

struct AuxInfo1 {
    bool present = false;
    std::vector<EventBindingRecord> bindings;
    bytes extraTrailing; // 防御性保留字段（若段体大小不是 16 的整数倍）
};

[[nodiscard]] std::expected<AuxInfo1, Diagnostic> ReadAuxInfo1(std::span<const u8> data);
[[nodiscard]] std::expected<AuxInfo1, Diagnostic> ReadAuxInfo1(const archive::Archive& archive);
[[nodiscard]] bytes WriteAuxInfo1(const AuxInfo1& info);

} // namespace eobjparse::sections
