#include "../runtime.hpp"

// 命令 2「置提示文本」

namespace {
    void implement(std::int32_t 控件句柄, std::string_view 提示文本) {
        shell_ext::update(控件句柄,提示文本);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 2, shellex_tooltip_Cmd_3, implement,
    (edk::command_desc{"置提示文本", "SetTooltipText",
        "设置指定控件的提示文本。", 1}),
    edk::arg("控件句柄", "需要修改提示标签的控件的句柄。"),
    edk::arg("提示文本", "新的提示标签的文本。"))
