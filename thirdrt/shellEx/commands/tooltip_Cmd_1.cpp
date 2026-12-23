#include "../runtime.hpp"

// 命令 0「添加提示」

namespace {
    bool implement(
        std::int32_t 控件句柄,
        std::string_view 提示文本,
        bool 是否为气泡型,
        bool 提示工具位置) {
        return shell_ext::add(控件句柄,提示文本,是否为气泡型,提示工具位置);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 0, shellex_tooltip_Cmd_1, implement,
    (edk::command_desc{"添加提示", "AddTooltip",
        "创建一个提示标签。", 1}),
    edk::arg("控件句柄", "需要添加提示标签的控件的句柄。"),
    edk::arg("提示文本", "提示标签上显示的文字，如果要显示多行，请加上#换行符。"),
    edk::arg("是否为气泡型", "comctl32.dll版本必须≥v5.8，以第一次调用为准，因为所有提示都相同，不能分开定义。", abi::Raw(abi::ArgState::None), 0),
    edk::arg("提示工具位置", "为真表示总显示在控件的中下方，为假表示跟随鼠标。"))
