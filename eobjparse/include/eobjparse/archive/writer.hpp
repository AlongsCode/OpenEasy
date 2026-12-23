#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string_view>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::archive {

// 构造干净的 92 字节 SectionRecord（清零 align 与 reserved[40]，对 name[30] 正确异或加密；
// 其中 Closing 段的 name[30] 保持全 0，与原版 e.exe:0x4597F0 及 0x4595F4 行为一致）。
[[nodiscard]] SectionRecord MakeSectionRecord(
    u32 id, std::string_view gbkName, u32 sequence, u32 important,
    std::span<const u8> payload,
    u16 align = 0u,
    const std::array<u8, 40>& reserved = {});

[[nodiscard]] SectionRecord MakeSectionRecord(
    SectionKind kind, u32 sequence, u32 important, std::span<const u8> payload);

// 将单个“100 字节段头 + 段体数据”追加写入 `out`。
// 当 `protectedModule == true` 时，会在计算完 recordChecksum 之后再把磁盘上的 `dataSize` 与 1 异或
// （与原版 e.exe 受保护 .ec 模块格式一致）。
void AppendSectionFrame(bytes& out, const SectionRecord& record,
                        std::span<const u8> payload, bool protectedModule = false);

// 构造独立的“100 字节段头 + 段体数据”段帧。
[[nodiscard]] bytes BuildSectionFrame(
    u32 id, std::string_view gbkName, u32 sequence, u32 important,
    std::span<const u8> payload, bool protectedModule = false,
    u16 align = 0u, const std::array<u8, 40>& reserved = {});

// 序列化整个 Archive（文件头签名 + 按 1..N 重新编号的全部段帧 + 尾部追加数据 trailingData）。
[[nodiscard]] bytes WriteArchive(const Archive& archive, bool protectedModule = false);

} // namespace eobjparse::archive
