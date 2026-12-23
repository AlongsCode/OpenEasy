#include "units/calendar_control.hpp"
#include "arguments.hpp"

// 命令 33「关闭选择窗口」
namespace {
void CloseDateWindow(abi::mdata_inf*, int count, abi::mdata_inf* data) {
    const cncalendar::Arguments args{data, count};
    if (auto unit = args.unit<cncalendar::CalendarControl>())
        unit->close_popup();
}
} // namespace

EDK_DETAIL_CMD_ENTRY(cncalendar_CnCalendar_CloseDateWindow, cncalendar::run_command<&CloseDateWindow>)

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "关闭选择窗口",
    .m_szEgName = "CloseWindow",
    .m_szExplain = "关闭日期选择窗口",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
EDK_REG_CMD_RECORD(CnCalendar, 33, 0, (::edk::cmd_slot{command, &::cncalendar_CnCalendar_CloseDateWindow, "cncalendar_CnCalendar_CloseDateWindow"}))
#endif
