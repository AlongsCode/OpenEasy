#include "../runtime.hpp"

// 命令 5「置提示时间」

namespace {
    void implement(std::int32_t 显示时间) {
        shell_ext::style(5,显示时间);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 5, shellex_tooltip_Cmd_6, implement,
    (edk::command_desc{"置提示时间", "SetTooltipTime",
        "设置所有控件的提示标签的显示时间。", 1}),
    edk::arg("显示时间", "提示标签的显示时间，-1表示一直显示。"))
