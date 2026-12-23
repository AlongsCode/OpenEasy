#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 0「农历转公历」

namespace {
    bool fn_Global_FromLunarDate(
        std::int32_t year, std::int32_t month, std::int32_t day, bool leap,
        edk::byref<edk::date_time> gregorian_date) {
        const auto date = calendar_dates::from_lunar({year, month, day, leap});
        if (!date)
            return false;
        gregorian_date.set({calendar_dates::ole_date(*date)});
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 0, cncalendar_fn_Global_FromLunarDate, fn_Global_FromLunarDate,
    (edk::command_desc{"农历转公历", "FromLunarDate",
        "将转换后的日期写入最后一个参数中。如果执行失败，返回“假”，此时转换结果无效。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"),
    edk::arg("农历月"),
    edk::arg("农历日"),
    edk::arg("是否闰月", "如果指定的月份并非闰月，此值将被忽略（一律视为假）。"),
    edk::arg("转换后公历日期"))
