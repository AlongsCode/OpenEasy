#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace calendar_dates {

struct Date {
    int year, month, day;
    bool operator==(const Date&) const = default;
};

struct LunarDate {
    int year, month, day;
    bool leap;
};

inline constexpr Date first_date{1901, 2, 19};
inline constexpr Date last_date{2048, 12, 31};

std::optional<Date> civil_date(double value);
double ole_date(Date date, int hour = 0, int minute = 0, int second = 0);
Date today();
std::optional<Date> add_days(Date date, int count);
int month_days(int year, int month);
int weekday(Date date); // 星期一为 1，星期日为 7。

std::optional<LunarDate> to_lunar(Date date);
std::optional<Date> from_lunar(LunarDate date);
int leap_month(int year);
int lunar_month_days(int year, int month, bool leap);
int lunar_year_days(int year);

std::wstring lunar_day_text(int day);
std::wstring lunar_month_text(int month, bool leap);
int solar_term_index(Date date);
std::wstring_view solar_term_text(Date date);
double solar_term_time(int year, int index);
int zodiac_of_year(int year);
int zodiac_of_date(double value);
std::wstring_view zodiac_text(int branch);
std::wstring gan_zhi(int stem, int branch);
std::wstring gan_zhi(int cycle);
std::wstring_view nayin(std::wstring_view cycle);
std::optional<std::array<int, 4>> pillars(double value);
std::wstring format_date(double value, std::wstring_view format = {});
std::wstring wide_text(std::string_view text);
std::string runtime_text(std::wstring_view text);

} // namespace calendar_dates

