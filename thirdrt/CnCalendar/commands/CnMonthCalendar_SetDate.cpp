#include "units/calendar_control.hpp"
#include "arguments.hpp"

// 命令 51「置公历日期」
namespace {
void SetDate(abi::mdata_inf* result, int count, abi::mdata_inf* data) {
    const cncalendar::Arguments args{data, count};
    auto unit = args.unit<cncalendar::CalendarControl>();
    result->m_bool = unit && unit->set_date({args.integer(1), args.integer(2), args.integer(3)});
}
} // namespace

EDK_DETAIL_CMD_ENTRY(cncalendar_CnMonthCalendar_SetDate, cncalendar::run_command<&SetDate>)

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "公历年",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "公历月",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "公历日",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置公历日期",
    .m_szEgName = "SetDate",
    .m_szExplain = "根据年月日参数，设置公历日期。提示：如果有“日期时间型”数据，可直接赋值给农历日期框的“公历日期”属性。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
EDK_REG_CMD_RECORD(CnCalendar, 51, 10, (::edk::cmd_slot{command, &::cncalendar_CnMonthCalendar_SetDate, "cncalendar_CnMonthCalendar_SetDate"}))
#endif
