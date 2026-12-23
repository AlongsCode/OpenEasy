#pragma once

#include <array>
#include <expected>
#include <span>
#include <string>

#include "eobjparse/types.hpp"

namespace eobjparse::crypto {

using SourceDigest = std::array<u8, 32>;

[[nodiscard]] SourceDigest SourcePasswordDigest(std::span<const u8> password);
[[nodiscard]] bool IsProtectedSource(std::span<const u8> data) noexcept;
[[nodiscard]] bool IsProtectedModule(std::span<const u8> data) noexcept;

// 从 WTLE 加密模块壳头（0x00020001）读取原始 GBK/ANSI 密码提示字节。
[[nodiscard]] std::expected<std::string, std::string> ReadProtectedModuleHintRaw(
    std::span<const u8> data);

[[nodiscard]] std::expected<bytes, std::string> UnlockProtectedSource(
    std::span<const u8> data, std::span<const u8> password);
[[nodiscard]] bytes ProtectSource(std::span<const u8> plain, std::span<const u8> password);

[[nodiscard]] std::expected<bytes, std::string> UnlockProtectedModule(
    std::span<const u8> data, std::span<const u8> password);
[[nodiscard]] std::expected<bytes, std::string> ProtectModule(
    std::span<const u8> plain, std::span<const u8> password, std::span<const u8> hint = {});

} // namespace eobjparse::crypto
