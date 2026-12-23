#pragma once

// 段 0x0D（程序包信息段 PackageInfo1）：
//   与 Program::handlers 一一对应的包名文本列表（条数由 0x03 段子程序数量决定）。
// 已对照原版 e.exe:0x4E8560（保存）与 e.exe:0x45E054 -> 0x4EA3B0（读取）核对。

#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

struct PackageInfo {
    bool present = false;
    std::vector<std::string> packageNames;
    bytes extraTrailing; // 原版 e.exe:0x4E8560 写出时恒为空

    [[nodiscard]] std::size_t NonEmptyCount() const noexcept;
    [[nodiscard]] bool Empty() const noexcept { return NonEmptyCount() == 0; }
};

[[nodiscard]] std::expected<PackageInfo, Diagnostic> ReadPackageInfo(
    std::span<const u8> data, std::size_t handlerCount, text::Charset charset);
[[nodiscard]] std::expected<PackageInfo, Diagnostic> ReadPackageInfo(
    const archive::Archive& archive, std::size_t handlerCount, text::Charset charset);

[[nodiscard]] bytes WritePackageInfo(const PackageInfo& info, text::Charset charset);

} // namespace eobjparse::sections
