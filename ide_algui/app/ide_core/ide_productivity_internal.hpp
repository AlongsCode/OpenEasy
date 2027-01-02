#pragma once

#include <string>
#include <string_view>

namespace easycore_ide::core::productivity_detail {

std::string trim_ws(std::string_view s);
std::string to_lower_ascii(std::string_view s);
std::string sanitize_resource_ident(std::string_view raw_stem, std::string_view prefix);

} // namespace easycore_ide::core::productivity_detail
