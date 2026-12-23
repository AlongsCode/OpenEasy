#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 9「取四柱」

namespace {
    bool fn_Global_GetDateTimeZhu(
        edk::date_time date, std::optional<edk::byref<std::string>> year,
        std::optional<edk::byref<std::string>> month, std::optional<edk::byref<std::string>> day,
        std::optional<edk::byref<std::string>> hour) {
        const auto cycles = calendar_dates::pillars(date.value);
        if (!cycles)
            return false;
        const std::array outputs{year, month, day, hour};
        for (size_t i = 0; i < outputs.size(); ++i) {
            if (outputs[i])
                outputs[i]->set(calendar_dates::runtime_text(calendar_dates::gan_zhi((*cycles)[i])));
        }
        return true;
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 9, cncalendar_fn_Global_GetDateTimeZhu, fn_Global_GetDateTimeZhu,
    (edk::command_desc{"取四柱", "Get4Zhu",
        "获取指定公历日期的年柱、月柱、日柱、时柱（各为用天干地支表示的文本），分别写入后面四个参数中。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历日期"),
    edk::arg("年柱"),
    edk::arg("月柱"),
    edk::arg("日柱"),
    edk::arg("时柱"))
