#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 11「取六十甲子纳音」

namespace {
    std::string fn_Global_Get60JiaziNayin(std::string_view cycle) {
        return calendar_dates::runtime_text(calendar_dates::nayin(calendar_dates::wide_text(cycle)));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 11, cncalendar_fn_Global_Get60JiaziNayin, fn_Global_Get60JiaziNayin,
    (edk::command_desc{"取六十甲子纳音", "Get60JiaziNayin",
        "返回空文本（执行失败时）或以下文本之一：海中金，山头火，泉中水，沙中金，佛灯火，大溪水，炉中火，涧下水，屋上土，山下火，天河水，沙中土，大林木，城墙土，霹雳火，平地木，大驿土，天上火，路边土，白蜡金，松柏木，壁上土，钗钏金，石榴木，剑锋金，杨柳木，长流水，金泊金，桑松木，大海水。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("六十甲子文本", "以天干地支表示的六十甲子文本，如“甲子”“乙丑”等。可为“取六十甲子()”的返回值。"))
