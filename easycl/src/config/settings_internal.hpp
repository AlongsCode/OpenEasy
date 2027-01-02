#pragma once

// 配置读写与路径发现内部共享辅助函数声明。
// 仅限 easycl/src/config/settings.cpp 与 settings_paths.cpp 包含，不对外暴露。

#include <filesystem>
#include <string>
#include <string_view>

namespace easyc::config::detail {

std::string TrimCopy(std::string_view view);
bool IsRegularFile(const std::filesystem::path& path);

}  // namespace easyc::config::detail
