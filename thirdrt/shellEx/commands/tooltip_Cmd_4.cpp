#include "../runtime.hpp"

// 命令 3「置提示底色」

namespace {
    void implement(std::int32_t 背景底色) {
        shell_ext::style(3,背景底色);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 3, shellex_tooltip_Cmd_4, implement,
    (edk::command_desc{"置提示底色", "SetTooltipBColor",
        "设置所有控件的提示标签的背景颜色。", 1}),
    edk::arg("背景底色", "新的提示标签的背景颜色，-1表示系统背景颜色。"))
