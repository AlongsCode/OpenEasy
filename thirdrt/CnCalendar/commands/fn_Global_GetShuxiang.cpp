#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 6「取年属相」

namespace {
    std::string fn_Global_GetShuxiang(std::int32_t year, std::optional<edk::byref<std::int32_t>> zodiac_index) {
        const int branch = calendar_dates::zodiac_of_year(year);
        if (zodiac_index)
            zodiac_index->set(branch);
        return calendar_dates::runtime_text(calendar_dates::zodiac_text(branch));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 6, cncalendar_fn_Global_GetShuxiang, fn_Global_GetShuxiang,
    (edk::command_desc{"取年属相", "GetYearShuxiang",
        "返回指定农历年份的属相文本，失败返回空文本。本命令同时在最后一个参数中写入属相序号。注意：本命令只取普通意义上的年属相（即该年立春之后的属相），若要严格区分立春前后，请使用另一命令“取属相”。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("农历年"),
    edk::arg("属相序号", "如果提供本参数，其中将存放取得的属相序号。序号1-12依次代表：鼠牛虎兔龙蛇马羊猴鸡狗猪。"))
