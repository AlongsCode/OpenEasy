#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 4「取农历闰月」

namespace {
    std::int32_t fn_Global_GetLunarLeapMonth(std::int32_t year) {
        // 原版返回无符号的 16 位月份，查不到时为 65535。
        return static_cast<std::uint16_t>(calendar_dates::leap_month(year));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 4, cncalendar_fn_Global_GetLunarLeapMonth, fn_Global_GetLunarLeapMonth,
    (edk::command_desc{"取农历闰月", "GetLunarLeapMonth",
        "返回某年闰月月份，1到12，没有闰月则返回0。失败返回-1。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"))
