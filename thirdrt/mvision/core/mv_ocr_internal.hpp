#pragma once

#include "mvision.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace mv::ocr_detail {

bool parse_dict_line(std::string_view raw_line, DictGlyph& g, bool assume_utf8);
bool binarize_ocr(const ImageBGRA& img, std::string_view color_in, std::vector<std::uint8_t>& bin);

} // namespace mv::ocr_detail
