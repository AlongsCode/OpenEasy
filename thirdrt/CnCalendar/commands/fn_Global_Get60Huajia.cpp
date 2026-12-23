#include "../library.hpp"
#include "../units/calendar_dates.hpp"

// 命令 8「取六十甲子」

namespace {
    std::string fn_Global_Get60Huajia(std::int32_t cycle) {
        return calendar_dates::runtime_text(calendar_dates::gan_zhi(cycle));
    }
} // namespace

EDK_DEFINE_NAMED_CMD(CnCalendar, 8, cncalendar_fn_Global_Get60Huajia, fn_Global_Get60Huajia,
    (edk::command_desc{"取六十甲子", "Get60Jiazi",
        "取六十甲子之一。如，参数为1返回“甲子”，参数为2返回“乙丑”，……，参数为60返回“癸亥”。参数小于1或大于60，将返回空文本。", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("六十花甲序号", "序号1-60依次代表：\r\n    甲子,乙丑,丙寅,丁卯,戊辰,己巳,庚戌,辛未,壬申,癸酉；\r\n    甲戌,乙亥,丙子,丁丑,戊寅,己卯,庚辰,辛巳,壬午,癸未；\r\n    甲申,乙酉,丙戌,丁亥,戊子,己丑,庚寅,辛卯,壬辰,癸巳；\r\n    甲午,乙未,丙申,丁酉,戊戌,己亥,庚子,辛丑,壬寅,癸卯；\r\n    甲辰,乙巳,丙午,丁未,戊申,己酉,庚戌,辛亥,壬子,癸丑；\r\n    甲寅,乙卯,丙辰,丁巳,戊午,己未,庚申,辛酉,壬戌,癸亥。"))
