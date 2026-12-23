#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 2「取农历月总天数」

namespace {
    std::int32_t fn_Global_GetLunarDateMonthDays(std::int32_t year, std::int32_t month, bool leap) {
        return calendar_dates::lunar_month_days(year, month, leap);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 2, cncalendar_fn_Global_GetLunarDateMonthDays, fn_Global_GetLunarDateMonthDays,
    (edk::command_desc{"取农历月总天数", "GetLunarMonthDays",
        "失败返回0。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"),
    edk::arg("农历月"),
    edk::arg("是否闰月", "如果指定的月份并非闰月，此值将被忽略（一律视为假）。"))
