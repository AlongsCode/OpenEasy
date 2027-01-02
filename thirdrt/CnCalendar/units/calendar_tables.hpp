#pragma once

#include <array>
#include <cstdint>

namespace calendar_dates {

struct SolarTerm {
    std::uint8_t month, day, hour, minute, second;
};

inline constexpr int term_start_year = 1880;
inline constexpr int term_count = 24;
inline constexpr int solar_term_year_count = 200;
inline constexpr int lunar_table_first_year = 1901;
inline constexpr int lunar_table_last_year = 2049;

extern const SolarTerm solar_terms[solar_term_year_count][term_count];
extern const std::uint16_t lunar_lengths[150];
extern const std::uint8_t leap_months[75];
extern const int month_stems[5][13];
extern const int hour_stems[5][13];
extern const std::array<int, lunar_table_last_year - lunar_table_first_year + 2> year_offsets;

} // namespace calendar_dates
