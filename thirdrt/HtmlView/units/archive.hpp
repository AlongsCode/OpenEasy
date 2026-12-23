#pragma once

#include <edk/archive.hpp>

#include <cstdint>
#include <string>

namespace htmlview {

struct SavedProperties {
    std::int32_t font_size{2};
    std::int32_t offline{};
    std::int32_t silent{};
    std::string url;
};

void load_properties(edk::archive_reader& archive, SavedProperties& properties);
void save_properties(edk::archive_writer& archive, const SavedProperties& properties);

} // namespace htmlview
