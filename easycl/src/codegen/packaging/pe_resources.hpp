#pragma once
#include <span>

#include <expected>
#include <filesystem>

#include "easyc/diagnostic.hpp"
#include "eobjparse/sections/user_info.hpp"
#include <edk/bytes.hpp>

namespace easyc::codegen {

[[nodiscard]] std::expected<void, Diagnostic> WriteWindowsExecutable(
    const std::filesystem::path& output, const edk::bytes& image,
    const edk::bytes& projectIcon, const eobjparse::sections::UserInfo* user,
    const std::filesystem::path& icon, const std::filesystem::path& manifest, bool omitManifest);

std::expected<void, Diagnostic> PublishNativeImage(const std::filesystem::path& output,
    std::span<const std::uint8_t> image, const eobjparse::sections::UserInfo& user);

}  // namespace easyc::codegen
