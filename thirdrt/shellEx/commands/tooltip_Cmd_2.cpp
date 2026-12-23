#include "../runtime.hpp"

// 命令 1「删除提示」

namespace {
    void implement(std::int32_t 控件句柄) {
        shell_ext::erase(控件句柄);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 1, shellex_tooltip_Cmd_2, implement,
    (edk::command_desc{"删除提示", "DelTooltip",
        "删除一个控件的提示标签。", 1}),
    edk::arg("控件句柄", "需要删除提示标签的控件的句柄。"))
