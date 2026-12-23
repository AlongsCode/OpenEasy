#include "units/calendar_control.hpp"
#include "arguments.hpp"

// 命令 52「增减日期」
namespace {
void IncreaseDate(abi::mdata_inf* result, int count, abi::mdata_inf* data) {
    const cncalendar::Arguments args{data, count};
    auto unit = args.unit<cncalendar::CalendarControl>();
    result->m_bool = unit && unit->increase(args.integer(1, 1));
}
} // namespace

EDK_DETAIL_CMD_ENTRY(cncalendar_CnMonthCalendar_IncreaseDate, cncalendar::run_command<&IncreaseDate>)

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "要增减的天数",
        .m_szExplain = "大于零表示增加日期，小于零表示减小日期。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "增减日期",
    .m_szEgName = "IncreaseDate",
    .m_szExplain = "在当前日期的基础上增减指定天数。",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
EDK_REG_CMD_RECORD(CnCalendar, 52, 10, (::edk::cmd_slot{command, &::cncalendar_CnMonthCalendar_IncreaseDate, "cncalendar_CnMonthCalendar_IncreaseDate"}))
#endif
