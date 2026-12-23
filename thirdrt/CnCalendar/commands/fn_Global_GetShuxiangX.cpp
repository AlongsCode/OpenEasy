#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 14「取属相」

namespace {
    std::string fn_Global_GetShuxiangX(
        edk::date_time date, std::optional<edk::byref<std::int32_t>> zodiac_index) {
        const int branch = calendar_dates::zodiac_of_date(date.value);
        if (zodiac_index)
            zodiac_index->set(branch);
        return calendar_dates::runtime_text(calendar_dates::zodiac_text(branch));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 14, cncalendar_fn_Global_GetShuxiangX, fn_Global_GetShuxiangX,
    (edk::command_desc{"取属相", "GetShuxiang",
        "返回指定日期时间的属相文本，失败返回空文本。本命令同时在最后一个参数中写入属相序号。注意：在立春时刻（精确到秒）前后，返回值是不同的。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("公历日期"),
    edk::arg("属相序号", "如果提供本参数，其中将存放取得的属相序号。序号1-12依次代表：鼠牛虎兔龙蛇马羊猴鸡狗猪。"))
