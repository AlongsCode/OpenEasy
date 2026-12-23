#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 5「取农历节气」

namespace {
    std::string fn_Global_GetLunarJieqi(
        std::int32_t year, std::int32_t month, std::int32_t day, bool leap,
        std::optional<edk::byref<std::int32_t>> term_index) {
        const auto date = calendar_dates::from_lunar({year, month, day, leap});
        if (!date)
            return {};
        if (term_index)
            term_index->set(calendar_dates::solar_term_index(*date));
        return calendar_dates::runtime_text(calendar_dates::solar_term_text(*date));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 5, cncalendar_fn_Global_GetLunarJieqi, fn_Global_GetLunarJieqi,
    (edk::command_desc{"取农历节气", "GetLunarJieqi",
        "返回指定农历日期的节气文本，如果该日期不是节气或执行失败，返回值为空白文本。本命令同时在最后一个参数中写入节气序号。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"),
    edk::arg("农历月"),
    edk::arg("农历日"),
    edk::arg("是否闰月", "如果指定的月份并非闰月，此值将被忽略（一律视为假）。"),
    edk::arg("节气序号", "如果提供本参数，其中将存放取得的节气序号1-24，不是节气为0，失败为-1。序号1-24依次代表：立春,雨水,惊蛰,春分,清明,谷雨；立夏,小满,芒种,夏至,小暑,大暑；立秋,处暑,白露,秋分,寒露,霜降；立冬,小雪,大雪,冬至,小寒,大寒。"))
