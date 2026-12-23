#include "../runtime.hpp"

// 命令 8「设置文件拖放」

namespace {
    bool implement(std::int32_t 标签句柄, edk::variadic<std::int32_t> 控件句柄) {
        return shell_ext::drops(标签句柄,控件句柄);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 8, shellex_dragfile_Cmd_1, implement,
    (edk::command_desc{"设置文件拖放", "DragFiles",
        "将组件设置成拖放状态", 2, abi::CommandState::AllowAppendNewArg}),
    edk::arg("标签句柄", "使用标签的反馈事件来操作拖放后的功能，标签反馈事件传递过来的参数中参数一为拖放的控件句柄，参数二第一次为拖放的文件个数，而后为拖放的文件名"),
    edk::arg("控件句柄", "需要设置成拖放状态的组件的句柄"))
