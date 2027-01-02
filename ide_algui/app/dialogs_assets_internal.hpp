#pragma once

#include "ide_app.hpp"
#include "dialogs_assets.h"
#include "ide_core/ide_resource_utils.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace easycore_ide {

void reload_open_constants_tab(IdeApp& app);
void reload_open_resources_tab(IdeApp& app);

namespace dialogs_assets_detail {

bool is_audio_format(const char* fmt) noexcept;
bool is_image_format(const char* fmt) noexcept;
const char* batch_resource_kind_label(core::BatchResourceKind k) noexcept;
std::string format_resource_size_human(uint64_t bytes);
bool is_empty_binary_payload(const std::vector<uint8_t>& b) noexcept;

} // namespace dialogs_assets_detail

} // namespace easycore_ide
