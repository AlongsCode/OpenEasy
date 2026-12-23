#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 10「取四柱序号」

namespace {
    bool fn_Global_GetDateTimeZhuX(
        edk::date_time date, std::optional<edk::byref<std::int32_t>> year,
        std::optional<edk::byref<std::int32_t>> month, std::optional<edk::byref<std::int32_t>> day,
        std::optional<edk::byref<std::int32_t>> hour) {
        const auto cycles = calendar_dates::pillars(date.value);
        if (!cycles)
            return false;
        const std::array outputs{year, month, day, hour};
        for (size_t i = 0; i < outputs.size(); ++i) {
            if (outputs[i])
                outputs[i]->set((*cycles)[i]);
        }
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 10, cncalendar_fn_Global_GetDateTimeZhuX, fn_Global_GetDateTimeZhuX,
    (edk::command_desc{"取四柱序号", "Get4ZhuIndex",
        "获取指定公历日期的年柱、月柱、日柱、时柱之六十花甲序号（各为1到60之间的数值，可用“取六十甲子()”命令取得其对应的天干地支文本），分别写入后面四个参数中。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历日期"),
    edk::arg("年柱序号"),
    edk::arg("月柱序号"),
    edk::arg("日柱序号"),
    edk::arg("时柱序号"))
