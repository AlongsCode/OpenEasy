#pragma once

// 段 0x10（辅助信息段 3 AuxInfo3）：
//   CStringArray 外部关联文件（[CProgram+0x1C8]）+ Text 模块保护密码 + Text 密码提示。
// 已对照原版 e.exe:0x458EF0（保存）与 e.exe:0x45DE98（读取）核对。

#include <expected>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

struct AuxInfo3 {
    bool present = false;
    std::vector<std::string> relatedExternalFiles; // [CProgram+0x1C8] 关联外部文件列表
    std::string password;                          // 模块保护密码
    std::string hint;                              // 模块保护密码提示
    bytes extraTrailing;

    [[nodiscard]] bool HasPassword() const noexcept { return !password.empty(); }
};

[[nodiscard]] std::expected<AuxInfo3, Diagnostic> ReadAuxInfo3(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<AuxInfo3, Diagnostic> ReadAuxInfo3(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteAuxInfo3(const AuxInfo3& info, text::Charset charset);

} // namespace eobjparse::sections
