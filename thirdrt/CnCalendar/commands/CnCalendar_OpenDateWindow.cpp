#include "units/calendar_control.hpp"
#include "arguments.hpp"

// 命令 32「打开选择窗口」
namespace {
void OpenDateWindow(abi::mdata_inf*, int count, abi::mdata_inf* data) {
    const cncalendar::Arguments args{data, count};
    if (auto unit = args.unit<cncalendar::CalendarControl>())
        unit->open_popup();
}
} // namespace

EDK_DETAIL_CMD_ENTRY(cncalendar_CnCalendar_OpenDateWindow, cncalendar::run_command<&OpenDateWindow>)

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "打开选择窗口",
    .m_szEgName = "OpenWindow",
    .m_szExplain = "打开日期选择窗口",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
EDK_REG_CMD_RECORD(CnCalendar, 32, 0, (::edk::cmd_slot{command, &::cncalendar_CnCalendar_OpenDateWindow, "cncalendar_CnCalendar_OpenDateWindow"}))
#endif
