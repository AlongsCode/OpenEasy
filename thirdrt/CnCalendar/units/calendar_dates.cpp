#include "calendar_dates.hpp"

#include "../library.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#ifdef _WIN32
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>

#pragma comment(lib, "oleaut32")
#else
#include <ctime>
#endif

namespace calendar_dates {
namespace {

using namespace std::chrono;

constexpr int days_in_week = 7;
constexpr int lunar_table_last_year = 2049;
constexpr int term_start_year = 1880;
constexpr int term_count = 24;
constexpr int first_lunar_year = first_date.year;
constexpr int months_in_year = 12;

struct SolarTerm {
    std::uint8_t month, day, hour, minute, second;
};

#include "calendar_tables.inc"

constexpr std::wstring_view term_names[] = {
    L"小寒", L"大寒", L"立春", L"雨水", L"惊蛰", L"春分", L"清明", L"谷雨",
    L"立夏", L"小满", L"芒种", L"夏至", L"小暑", L"大暑", L"立秋", L"处暑",
    L"白露", L"秋分", L"寒露", L"霜降", L"立冬", L"小雪", L"大雪", L"冬至",
};

constexpr std::wstring_view stems = L"甲乙丙丁戊己庚辛壬癸";
constexpr std::wstring_view branches = L"子丑寅卯辰巳午未申酉戌亥";
constexpr std::wstring_view animals = L"鼠牛虎兔龙蛇马羊猴鸡狗猪";
constexpr std::wstring_view lunar_month_names[] = {
    L"正月", L"二月", L"三月", L"四月", L"五月", L"六月",
    L"七月", L"八月", L"九月", L"十月", L"冬月", L"腊月",
};
// 原版农历二十写作廿十。
constexpr std::wstring_view lunar_day_names[] = {
    L"初一", L"初二", L"初三", L"初四", L"初五", L"初六", L"初七", L"初八", L"初九", L"初十",
    L"十一", L"十二", L"十三", L"十四", L"十五", L"十六", L"十七", L"十八", L"十九", L"廿十",
    L"廿一", L"廿二", L"廿三", L"廿四", L"廿五", L"廿六", L"廿七", L"廿八", L"廿九", L"三十",
};
constexpr std::wstring_view nayin_names[] = {
    L"海中金", L"炉中火", L"大林木", L"路边土", L"剑锋金", L"山头火",
    L"涧下水", L"城墙土", L"白蜡金", L"杨柳木", L"泉中水", L"屋上土",
    L"霹雳火", L"松柏木", L"长流水", L"沙中金", L"山下火", L"平地木",
    L"壁上土", L"金泊金", L"佛灯火", L"天河水", L"大驿土", L"钗钏金",
    L"桑松木", L"大溪水", L"沙中土", L"天上火", L"石榴木", L"大海水",
};

constexpr year_month_day gregorian(Date date) {
    return year{date.year}/date.month/date.day;
}

constexpr sys_days day_of(Date date) {
    return sys_days{gregorian(date)};
}

constexpr Date date_of(sys_days day) {
    const year_month_day date{day};
    return {int(date.year()), int(unsigned(date.month())), int(unsigned(date.day()))};
}

bool valid(Date date) {
    return date.year >= 100 && date.year <= 9999 && date.month >= 1 && date.month <= months_in_year &&
           date.day >= 1 && date.day <= 31 && gregorian(date).ok();
}

constexpr auto epoch = day_of(first_date);
constexpr auto last_supported = day_of(last_date);

constexpr int leap_month_of(int year) {
    if (year < first_lunar_year || year > lunar_table_last_year)
        return -1;
    const int index = year - first_lunar_year;
    const int pair = leap_months[index / 2];
    return index % 2 ? pair & 15 : pair >> 4;
}

constexpr int month_length(int year, int month, bool leap) {
    const int leap_at = leap_month_of(year);
    if (leap_at < 0 || month < 1 || month > months_in_year || (leap && month != leap_at))
        return 0;
    const int bit = 16 - month - (leap_at != 0 && month > leap_at) - leap;
    return 29 + ((lunar_lengths[year - first_lunar_year] >> bit) & 1);
}

constexpr auto year_offsets = [] {
    std::array<int, lunar_table_last_year - first_lunar_year + 2> offsets{};
    for (int year = first_lunar_year; year <= lunar_table_last_year; ++year) {
        int days = 0;
        for (int month = 1; month <= months_in_year; ++month)
            days += month_length(year, month, false) + month_length(year, month, true);
        const int index = year - first_lunar_year;
        offsets[index + 1] = offsets[index] + days;
    }
    return offsets;
}();

struct CivilTime {
    Date date;
    int hour, minute, second;
};

#ifdef _WIN32
std::optional<CivilTime> system_time(double value) {
    if (!std::isfinite(value))
        return {};
    SYSTEMTIME t{};
    if (!VariantTimeToSystemTime(value, &t))
        return {};
    return CivilTime{{t.wYear, t.wMonth, t.wDay}, t.wHour, t.wMinute, t.wSecond};
}

#else
// OLE dates are civil dates relative to 1899-12-30. A negative DATE
// keeps the absolute fractional part as the time of day.
constexpr auto ole_epoch = day_of({1899, 12, 30});

std::optional<CivilTime> system_time(double value) {
    if (!std::isfinite(value) || value <= -657435 || value >= 2958466)
        return {};
    double integral;
    const auto fraction = std::abs(std::modf(value, &integral));
    const auto seconds = static_cast<int>(std::round(fraction * 86400));
    const auto date = date_of(ole_epoch + days{static_cast<int>(integral) + seconds / 86400});
    if (!valid(date))
        return {};
    return CivilTime{date, seconds / 3600 % 24, seconds / 60 % 60, seconds % 60};
}

#endif

const SolarTerm* terms_for(int year) {
    if (year < term_start_year || year >= term_start_year + static_cast<int>(std::size(solar_terms)))
        return nullptr;
    return solar_terms[year - term_start_year];
}

int term_for(Date date) {
    const auto* terms = terms_for(date.year);
    if (!terms)
        return 0;
    for (int i = 0; i < term_count; ++i) {
        const auto& term = terms[i];
        if (term.month == date.month && term.day == date.day)
            return i + 1;
    }
    return 0;
}

double term_time(int year, const SolarTerm& term) {
    return ole_date({year, term.month, term.day}, term.hour, term.minute, term.second);
}

int to_stem(int cycle) {
    return (cycle - 1) % 10 + 1;
}

int to_branch(int cycle) {
    return (cycle - 1) % 12 + 1;
}

int to_cycle(int stem, int branch) {
    for (int cycle = branch; cycle <= 60; cycle += 12) {
        if (to_stem(cycle) == stem)
            return cycle;
    }
    return 0;
}

std::wstring_view glyph(std::wstring_view table, int index) {
    if (index < 1 || index > static_cast<int>(table.size()))
        return {};
    return table.substr(index - 1, 1);
}

} // namespace

std::optional<Date> civil_date(double value) {
    if (const auto t = system_time(value))
        return t->date;
    return {};
}

double ole_date(Date date, int hour, int minute, int second) {
    if (!valid(date) || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59)
        return 0;
#ifdef _WIN32
    SYSTEMTIME t{};
    t.wYear = static_cast<WORD>(date.year);
    t.wMonth = static_cast<WORD>(date.month);
    t.wDay = static_cast<WORD>(date.day);
    t.wHour = static_cast<WORD>(hour);
    t.wMinute = static_cast<WORD>(minute);
    t.wSecond = static_cast<WORD>(second);
    double value = 0;
    SystemTimeToVariantTime(&t, &value);
    return value;
#else
    const auto whole = (day_of(date) - ole_epoch).count();
    const double fraction = (hour * 3600 + minute * 60 + second) / 86400.0;
    return whole < 0 ? whole - fraction : whole + fraction;
#endif
}

Date today() {
#ifdef _WIN32
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return {t.wYear, t.wMonth, t.wDay};
#else
    const auto now = std::time(nullptr);
    std::tm t{};
    if (!localtime_r(&now, &t))
        return {};
    return {t.tm_year + 1900, t.tm_mon + 1, t.tm_mday};
#endif
}

std::optional<Date> add_days(Date date, int count) {
    if (!valid(date))
        return {};
    const auto result = day_of(date) + days{count};
    if (result < day_of({100, 1, 1}) || result > day_of({9999, 12, 31}))
        return {};
    return date_of(result);
}

int month_days(int year, int month) {
    if (year < 100 || year > 9999 || month < 1 || month > months_in_year)
        return 0;
    return unsigned((std::chrono::year{year}/month/last).day());
}

int weekday(Date date) {
    if (!valid(date))
        return 0;
    const int sunday_first = std::chrono::weekday{day_of(date)}.c_encoding();
    return sunday_first == 0 ? days_in_week : sunday_first;
}

std::optional<LunarDate> to_lunar(Date date) {
    if (!valid(date))
        return {};
    const auto day = day_of(date);
    if (day < epoch || day > last_supported)
        return {};

    const int offset = static_cast<int>((day - epoch).count());
    const int year_index = static_cast<int>(
        std::upper_bound(year_offsets.begin(), year_offsets.end(), offset) - year_offsets.begin()) - 1;
    const int year = first_lunar_year + year_index;
    int remaining = offset - year_offsets[year_index];
    const int leap_at = leap_month_of(year);
    for (int month = 1; month <= months_in_year; ++month) {
        const int normal = month_length(year, month, false);
        if (remaining < normal)
            return LunarDate{year, month, remaining + 1, false};
        remaining -= normal;
        if (month == leap_at) {
            const int extra = month_length(year, month, true);
            if (remaining < extra)
                return LunarDate{year, month, remaining + 1, true};
            remaining -= extra;
        }
    }
    return {};
}

std::optional<Date> from_lunar(LunarDate date) {
    if (date.year < first_lunar_year || date.year > lunar_table_last_year)
        return {};
    const bool leap = date.leap && leap_month_of(date.year) == date.month;
    if (date.day < 1 || date.day > month_length(date.year, date.month, leap))
        return {};

    int offset = year_offsets[date.year - first_lunar_year] + date.day - 1;
    for (int month = 1; month < date.month; ++month)
        offset += month_length(date.year, month, false) + month_length(date.year, month, true);
    if (leap)
        offset += month_length(date.year, date.month, false);
    const auto day = epoch + days{offset};
    if (day > last_supported)
        return {};
    return date_of(day);
}

int leap_month(int year) {
    return leap_month_of(year);
}

int lunar_month_days(int year, int month, bool leap) {
    return month_length(year, month, leap);
}

int lunar_year_days(int year) {
    if (year < first_lunar_year || year > lunar_table_last_year)
        return 0;
    const auto index = year - first_lunar_year;
    return year_offsets[index + 1] - year_offsets[index];
}

std::wstring lunar_day_text(int day) {
    if (day < 1 || day > static_cast<int>(std::size(lunar_day_names)))
        return {};
    return std::wstring{lunar_day_names[day - 1]};
}

std::wstring lunar_month_text(int month, bool leap) {
    if (month < 1 || month > months_in_year)
        return {};
    std::wstring text = leap ? L"闰" : L"";
    text.append(lunar_month_names[month - 1]);
    return text;
}

int solar_term_index(Date date) {
    const int ordinal = term_for(date);
    // 原版常量以立春为序号 1，表中以小寒开头。
    return ordinal ? (ordinal + 21) % term_count + 1 : 0;
}

std::wstring_view solar_term_text(Date date) {
    const int ordinal = term_for(date);
    return ordinal ? term_names[ordinal - 1] : std::wstring_view{};
}

double solar_term_time(int year, int index) {
    const auto* terms = terms_for(year);
    if (!terms || index < 1 || index > term_count)
        return ole_date({100, 1, 1});
    return term_time(year, terms[(index + 1) % term_count]);
}

int zodiac_of_year(int year) {
    if (year < 0 || year > 65535)
        return 0;
    return (year + 8) % 12 + 1;
}

int zodiac_of_date(double value) {
    const auto values = pillars(value);
    return values ? to_branch((*values)[0]) : 0;
}

std::wstring_view zodiac_text(int branch) {
    return glyph(animals, branch);
}

std::wstring gan_zhi(int stem, int branch) {
    std::wstring text{glyph(stems, stem)};
    text.append(glyph(branches, branch));
    return text;
}

std::wstring gan_zhi(int cycle) {
    if (cycle < 1 || cycle > 60)
        return {};
    return gan_zhi(to_stem(cycle), to_branch(cycle));
}

std::wstring_view nayin(std::wstring_view cycle) {
    if (cycle.size() != 2)
        return {};
    const auto stem = stems.find(cycle[0]);
    const auto branch = branches.find(cycle[1]);
    if (stem == std::wstring_view::npos || branch == std::wstring_view::npos)
        return {};
    const int index = to_cycle(static_cast<int>(stem) + 1, static_cast<int>(branch) + 1);
    return index ? nayin_names[(index - 1) / 2] : std::wstring_view{};
}

std::optional<std::array<int, 4>> pillars(double value) {
    const auto t = system_time(value);
    if (!t || t->date.year <= 1900)
        return {};

    const Date date = t->date;
    const auto day = day_of(date);
    if (day < epoch || day > last_supported)
        return std::array<int, 4>{};

    const auto whole_second = ole_date(date, t->hour, t->minute, t->second);
    const auto* terms = terms_for(date.year);
    int term = term_count;
    while (term > 0 && whole_second < term_time(date.year, terms[term - 1]))
        --term;

    const int year_cycle = (date.year - first_lunar_year + 37 + 60 - (term < 3)) % 60 + 1;
    const int month_branch = ((term ? term - 1 : 23) / 2 + 1) % 12 + 1;
    const int month_stem = month_stems[(to_stem(year_cycle) - 1) % 5][month_branch];
    const int day_cycle =
        (static_cast<int>((day - day_of({1901, 1, 1})).count()) + 15 + (t->hour >= 23)) % 60 + 1;
    const int hour_branch = ((t->hour + 1) / 2) % 12 + 1;
    const int hour_stem = hour_stems[(to_stem(day_cycle) - 1) % 5][hour_branch];
    return std::array{year_cycle, to_cycle(month_stem, month_branch), day_cycle, to_cycle(hour_stem, hour_branch)};
}

std::wstring format_date(double value, std::wstring_view format) {
    const auto date = civil_date(value);
    if (!date)
        return {};
    if (format.empty())
        format = L"%Y年(%S)%M%D %y-%m-%d";
    const auto lunar = to_lunar(*date);
    const auto cycles = pillars(value);
    const int year_cycle = cycles ? (*cycles)[0] : 0;
    const std::wstring_view tokens = L"YSMDymd";
    const std::array<std::wstring, 7> replacements{
        gan_zhi(year_cycle), std::wstring{zodiac_text(to_branch(year_cycle))},
        lunar ? lunar_month_text(lunar->month, lunar->leap) : std::wstring{},
        lunar ? lunar_day_text(lunar->day) : std::wstring{},
        std::to_wstring(date->year), std::to_wstring(date->month), std::to_wstring(date->day),
    };

    std::wstring result;
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] == L'%' && i + 1 < format.size()) {
            const auto token = tokens.find(format[i + 1]);
            if (token != std::wstring_view::npos) {
                result.append(replacements[token]);
                ++i;
                continue;
            }
        }
        result += format[i];
    }
    return result;
}

std::wstring wide_text(std::string_view text) {
#ifdef _WIN32
    return edk::os::decode_to_ostring(text);
#else
    std::wstring result;
    for (std::size_t i = 0; i < text.size();)
        result.push_back(static_cast<wchar_t>(edk::text::next_code_point(text, i)));
    return result;
#endif
}

std::string runtime_text(std::wstring_view text) {
#ifdef _WIN32
    return edk::os::from_wide(text);
#else
    std::string result;
    for (auto cp : text)
        edk::text::encode_utf8(static_cast<char32_t>(cp), result);
    return result;
#endif
}

} // namespace calendar_dates

