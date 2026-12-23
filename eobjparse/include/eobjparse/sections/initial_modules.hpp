#pragma once

// 段 0x08（初始模块段 InitialModule）：
//   CStringArray 名称列表 + Blob 子程序 ID 列表（u32 * M）。
// 已对照原版 e.exe:0x458A54..0x458A69（保存）与 e.exe:0x45D7AF（读取）核对。

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

struct InitialModules {
    bool present = false;
    std::vector<std::string> names;
    std::vector<u32> handlerIds;
    bytes rawHandlerIds;   // 若字节长度非 4 的整数倍，则按原样保留以便无损写回
    bytes extraTrailing;   // 原版 e.exe:0x458A54..0x458A69 下恒为空

    [[nodiscard]] std::size_t Count() const noexcept { return names.size(); }
    [[nodiscard]] bool Empty() const noexcept {
        return names.empty() && handlerIds.empty() && rawHandlerIds.empty();
    }
    [[nodiscard]] std::expected<std::vector<u32>, Diagnostic> ValidatedHandlerIds() const {
        if (rawHandlerIds.size() % sizeof(u32) != 0)
            return std::unexpected(MakeError("I0001", "初始模块段：子程序 ID 列长度不合法"));
        std::vector<u32> ids = handlerIds;
        if (ids.empty() && !rawHandlerIds.empty()) {
            ids.reserve(rawHandlerIds.size() / sizeof(u32));
            for (std::size_t at = 0; at + sizeof(u32) <= rawHandlerIds.size(); at += sizeof(u32)) {
                ids.push_back(static_cast<u32>(rawHandlerIds[at]) |
                              (static_cast<u32>(rawHandlerIds[at + 1]) << 8u) |
                              (static_cast<u32>(rawHandlerIds[at + 2]) << 16u) |
                              (static_cast<u32>(rawHandlerIds[at + 3]) << 24u));
            }
        }
        for (const u32 id : ids) {
            if (id == 0)
                return std::unexpected(MakeError("I0001", "初始模块段：子程序 ID 无效"));
        }
        return ids;
    }
};

[[nodiscard]] std::expected<InitialModules, Diagnostic> ReadInitialModules(
    std::span<const u8> data, text::Charset charset);
[[nodiscard]] std::expected<InitialModules, Diagnostic> ReadInitialModules(
    const archive::Archive& archive, text::Charset charset);

[[nodiscard]] bytes WriteInitialModules(const InitialModules& modules, text::Charset charset);

} // namespace eobjparse::sections
