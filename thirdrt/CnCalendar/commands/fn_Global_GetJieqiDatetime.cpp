#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 13「取交节气时刻」

namespace {
    edk::date_time fn_Global_GetJieqiDatetime(std::int32_t year, std::int32_t term_index) {
        return {calendar_dates::solar_term_time(year, term_index)};
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 13, cncalendar_fn_Global_GetJieqiDatetime, fn_Global_GetJieqiDatetime,
    (edk::command_desc{"取交节气时刻", "GetJieqiDatetime",
        "返回指定公历年份（1880-2079）中指定节气的交节日期和时间，精确到秒。由于推算的原因，难免有些误差，误差可能数秒或数分钟不等，极少数情况下误差数十分钟（应是推算算法的不同所致，很难说谁对谁错）。如果执行失败，返回100年1月1日0时0分0秒。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历年份"),
    edk::arg("节气序号", "序号1-24依次代表：立春,雨水,惊蛰,春分,清明,谷雨；立夏,小满,芒种,夏至,小暑,大暑；立秋,处暑,白露,秋分,寒露,霜降；立冬,小雪,大雪,冬至,小寒,大寒。可以使用枚举类型“节气”中的常量如“#节气.立春”。"))
