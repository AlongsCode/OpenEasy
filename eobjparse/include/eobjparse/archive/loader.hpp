#pragma once

#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::archive {

struct LoadedArchive {
    Archive archive;
    bool wasEncrypted = false;
    std::string modulePasswordHint; // 从 WTLE 加密模块解包后提取的 UTF-8 密码提示文本
};

[[nodiscard]] std::expected<LoadedArchive, Diagnostic> LoadArchiveBytes(
    std::span<const u8> raw, std::string_view passwordUtf8 = {});

[[nodiscard]] std::expected<LoadedArchive, Diagnostic> LoadArchiveFile(
    const std::filesystem::path& path, std::string_view passwordUtf8 = {});

} // namespace eobjparse::archive
