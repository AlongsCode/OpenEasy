#pragma once

#include <edk/archive.hpp>

#include <cstdint>
#include <string>

namespace cncalendar {

enum class ControlKind { Date, Month };

struct SavedProperties {
    double date{};
    std::int32_t main_view{};
    std::string format;
    std::int32_t show_header{1};
};

void load_properties(edk::archive_reader& archive, ControlKind kind, SavedProperties& properties);
void save_properties(edk::archive_writer& archive, ControlKind kind, const SavedProperties& properties);

} // namespace cncalendar
