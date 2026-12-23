#pragma once

#include "ide_core/ide_settings.hpp"

#include <expected>
#include <span>

namespace easycore_ide::core {

// 方案 JSON 只交换颜色和显示参数。背景图及其路径是本机设置。
std::expected<IdeCodeProfile, std::string> import_code_theme(
    const std::string& path, std::span<const std::string> existing_names);
std::expected<void, std::string> export_code_theme(
    const std::string& path, const IdeCodeProfile& profile);

} // namespace easycore_ide::core
