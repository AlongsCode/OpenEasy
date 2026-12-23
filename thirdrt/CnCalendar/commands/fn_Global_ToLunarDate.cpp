#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 1「公历转农历」

namespace {
    bool fn_Global_ToLunarDate(
        edk::date_time gregorian_date, edk::byref<std::int32_t> year,
        edk::byref<std::int32_t> month, edk::byref<std::int32_t> day, edk::byref<bool> leap) {
        const auto date = calendar_dates::civil_date(gregorian_date.value);
        const auto lunar = date ? calendar_dates::to_lunar(*date) : std::nullopt;
        if (!lunar)
            return false;
        year = lunar->year;
        month = lunar->month;
        day = lunar->day;
        leap = lunar->leap;
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 1, cncalendar_fn_Global_ToLunarDate, fn_Global_ToLunarDate,
    (edk::command_desc{"公历转农历", "ToLunarDate",
        "将转换后的日期写入最后四个参数中。如果执行失败，返回“假”，此时转换结果无效。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历日期"),
    edk::arg("转换后农历年"),
    edk::arg("转换后农历月"),
    edk::arg("转换后农历日"),
    edk::arg("转换后是否闰月"))
