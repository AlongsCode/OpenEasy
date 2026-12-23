#include "units/calendar_control.hpp"
#include "arguments.hpp"

// 命令 50「置农历日期」
namespace {
void SetLunarDate(abi::mdata_inf* result, int count, abi::mdata_inf* data) {
    const cncalendar::Arguments args{data, count};
    auto unit = args.unit<cncalendar::CalendarControl>();
    result->m_bool = unit && unit->set_lunar({args.integer(1), args.integer(2), args.integer(3),
                                             args.integer(4) != 0});
}
} // namespace

EDK_DETAIL_CMD_ENTRY(cncalendar_CnMonthCalendar_SetLunarDate, cncalendar::run_command<&SetLunarDate>)

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "农历年",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "农历月",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "农历日",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否闰月",
        .m_szExplain = "如果本参数省略，默认为“假”。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置农历日期",
    .m_szEgName = "SetLunarDate",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
EDK_REG_CMD_RECORD(CnCalendar, 50, 10, (::edk::cmd_slot{command, &::cncalendar_CnMonthCalendar_SetLunarDate, "cncalendar_CnMonthCalendar_SetLunarDate"}))
#endif
