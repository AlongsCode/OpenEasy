#pragma once

#include "easyc/util/text.hpp"
#include <string_view>

namespace easyc::project {

struct EntryNames {
    std::string_view procedure;
    std::string_view window;
};

// 返回归档语言所用的默认入口名称，字符串编码统一为 UTF-8。
[[nodiscard]] EntryNames DefaultEntryNames(text::Charset charset);

} // namespace easyc::project
