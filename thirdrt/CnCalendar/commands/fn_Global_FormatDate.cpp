#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 12「格式化日期」

namespace {
    std::string fn_Global_FormatDate(edk::date_time date, std::optional<std::string_view> format) {
        const auto pattern = calendar_dates::wide_text(format.value_or(std::string_view{}));
        return calendar_dates::runtime_text(calendar_dates::format_date(date.value, pattern));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 12, cncalendar_fn_Global_FormatDate, fn_Global_FormatDate,
    (edk::command_desc{"格式化日期", "FormatDate",
        "返回格式化后的日期文本。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历日期", "用于描述要显示的农历日期格式。"),
    edk::arg("格式化文本", "其中可以包含以下格式化字符：%Y,%S,%M,%D,%y,%m,%d，其各自代表的意义如下：\r\n        %Y：以干支表示的农历年份，如“甲辰”；\r\n        %S：属相，如“龙”；\r\n        %M：农历月，如“正月”；\r\n        %D：农历日，如“初一”；\r\n        %y：阳历年份，如“2004”；\r\n        %m：阳历月份，如“10”；\r\n        %d：阳历日，如“1”；\r\n        如果本参数被省略或为空，则默认显示格式为“%Y年(%S)%M%D %y-%m-%d”。"))
