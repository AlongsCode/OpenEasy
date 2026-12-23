#include "../runtime.hpp"

// 命令 9「设置树型框拖放」

namespace {
    bool implement(
        std::int32_t 窗口句柄,
        std::int32_t 树型框句柄,
        std::int32_t 标签句柄) {
        return shell_ext::tree(窗口句柄,树型框句柄,标签句柄);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 9, shellex_dragfile_Cmd_2, implement,
    (edk::command_desc{"设置树型框拖放", "DragTree",
        "将组件设置拖放", 2, abi::CommandState::Hidden}),
    edk::arg("窗口句柄", "树型框父窗口句柄"),
    edk::arg("树型框句柄", "需要设置成拖放状态的树型框的句柄"),
    edk::arg("标签句柄", "使用标签的反馈事件来操作拖放后的功能，标签反馈事件传递过来的参数中参数一为拖放的控件句柄，参数二第一次为拖放的文件个数，而后为拖放的文件名"))
