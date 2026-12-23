#pragma once

// 段 0x0E（文件夹分组段 EditFilter —— 工程树中的自定义目录夹）。
// 已对照原版 e.exe:0x461190（保存）、0x461C80（读取）、0x46121E/0x461232（FolderGroup::Serialize）、
// 0x48CC80..0x48CE1F（工程树 TVIS_EXPANDED 读写）、0x4AAEE9..0x4AAF0B（新增子目录置位）核对。

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

// FolderGroup::flags0 位掩码（原版 e.exe 仅使用 bit0 与 bit1，其余高 30 位未用且恒为 0）：
inline constexpr u32 kFolderGroupFlagExpanded = 0x01u; // bit0：工程树目录节点已展开（映射 Win32 TVIS_EXPANDED = 0x20）
inline constexpr u32 kFolderGroupFlagPendingForceExpand = 0x02u; // bit1：运行期瞬态标志（新增子目录后待强制展开父节点；落盘与读取均按 & ~2u 清除）

struct FolderGroup {
    u32 flags0 = 0;        // bit0 = 已展开；bit1 = 瞬态待展开（Serialize 读写按 & ~2u 屏蔽；此处原样保留便于无损往返）
    u32 index = 0;         // 目录夹编号（从 1 开始）
    u32 parentIndex = 0;   // 父目录夹编号（0 表示顶层根，见 e.exe:0x461D0E）
    std::string name;      // UTF-8 目录夹显示名称
    std::vector<u32> memberIds; // 归属此目录夹的程序集/资源 ID 列表

    [[nodiscard]] u32 EffectiveFlags0() const noexcept {
        return flags0 & ~kFolderGroupFlagPendingForceExpand;
    }
    [[nodiscard]] bool IsExpanded() const noexcept {
        return (flags0 & kFolderGroupFlagExpanded) != 0u;
    }
    void SetExpanded(bool expanded) noexcept {
        if (expanded)
            flags0 |= kFolderGroupFlagExpanded;
        else
            flags0 &= ~kFolderGroupFlagExpanded;
    }
};

struct EditFilter {
    bool present = false;
    std::vector<FolderGroup> groups;
    bytes extraTrailing;
};

[[nodiscard]] std::expected<EditFilter, Diagnostic> ReadEditFilter(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<EditFilter, Diagnostic> ReadEditFilter(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteEditFilter(const EditFilter& filter, text::Charset charset);

} // namespace eobjparse::sections
