#pragma once

// 段 0x0B（辅助信息段 2 AuxInfo2 —— 类模块公开属性）：
//   紧密排列的 8 字节二元组 { classId, flags }（bit0=公开，bit1=隐藏）。

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr u32 kClassFlagPublic = 1u << 0;
inline constexpr u32 kClassFlagHidden = 1u << 1;

struct ClassPublicityRecord {
    u32 classId = 0;
    u32 flags = 0;

    [[nodiscard]] bool IsPublic() const noexcept { return (flags & kClassFlagPublic) != 0; }
    [[nodiscard]] bool IsHidden() const noexcept { return (flags & kClassFlagHidden) != 0; }
};

struct AuxInfo2 {
    bool present = false;
    std::vector<ClassPublicityRecord> records;
    bytes extraTrailing; // 防御性保留字段（若段体大小不是 8 的整数倍）
};

[[nodiscard]] std::expected<AuxInfo2, Diagnostic> ReadAuxInfo2(std::span<const u8> data);
[[nodiscard]] std::expected<AuxInfo2, Diagnostic> ReadAuxInfo2(const archive::Archive& archive);
[[nodiscard]] bytes WriteAuxInfo2(const AuxInfo2& info);

} // namespace eobjparse::sections
