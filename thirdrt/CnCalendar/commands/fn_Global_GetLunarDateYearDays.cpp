#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 3「取农历年总天数」

namespace {
    std::int32_t fn_Global_GetLunarDateYearDays(std::int32_t year) {
        return calendar_dates::lunar_year_days(year);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 3, cncalendar_fn_Global_GetLunarDateYearDays, fn_Global_GetLunarDateYearDays,
    (edk::command_desc{"取农历年总天数", "GetLunarYearDays",
        "失败返回0。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"))
