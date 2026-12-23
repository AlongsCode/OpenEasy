#include "../runtime.hpp"

// 命令 4「置提示文本色」

namespace {
    void implement(std::int32_t 文本颜色) {
        shell_ext::style(4,文本颜色);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 4, shellex_tooltip_Cmd_5, implement,
    (edk::command_desc{"置提示文本色", "SetTooltipTColor",
        "设置所有控件的提示标签的文本颜色。", 1}),
    edk::arg("文本颜色", "新的提示标签的文本颜色，-1表示系统文本颜色。"))
