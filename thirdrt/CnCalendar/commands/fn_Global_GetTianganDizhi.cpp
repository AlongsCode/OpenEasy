#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 7「取天干地支」

namespace {
    std::string fn_Global_GetTianganDizhi(std::int32_t stem, std::int32_t branch) {
        return calendar_dates::runtime_text(calendar_dates::gan_zhi(stem, branch));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 7, cncalendar_fn_Global_GetTianganDizhi, fn_Global_GetTianganDizhi,
    (edk::command_desc{"取天干地支", "GetTianganDizhi",
        "根据指定的天干和地支序号，返回相应的天干和地支文本。如果天干序号不合法，返回值中不包含天干文本；如果地支序号不合法，返回值中不包含地支文本。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("天干序号", "序号1-10依次代表：甲乙丙丁戊己庚辛壬癸。本参数也可为0，表示不取天干文本。可以使用枚举类型“天干”中的常量如“#天干.甲”。"),
    edk::arg("地支序号", "序号1-12依次代表：子丑寅卯辰巳午未申酉戌亥。本参数也可为0，表示不取地支文本。可以使用枚举类型“地支”中的常量如“#地支.子”。"))
