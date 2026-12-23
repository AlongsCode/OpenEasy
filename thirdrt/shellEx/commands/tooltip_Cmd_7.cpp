#include "../runtime.hpp"

// 命令 6「置提示图标」

namespace {
    void implement(std::int32_t 图标类型, std::string_view 图标标题文本) {
        shell_ext::style(6,图标类型,图标标题文本);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 6, shellex_tooltip_Cmd_7, implement,
    (edk::command_desc{"置提示图标", "SetTooltipIcon",
        "设置所有控件的提示标签的显示图标。", 1}),
    edk::arg("图标类型", "提示标签的图标类型，0:无图标,1:信息,2:警告,3:错误"),
    edk::arg("图标标题文本", "提示标签的图标标题文本，如果为空文本，则表示无图标。"))
