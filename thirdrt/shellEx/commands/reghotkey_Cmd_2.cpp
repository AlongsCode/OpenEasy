#include "../runtime.hpp"

// 命令 11「撤销热键」

namespace {
    bool implement(std::int32_t 窗口句柄, std::int32_t 热键标识) {
        return shell_ext::cancel(窗口句柄,热键标识);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 11, shellex_reghotkey_Cmd_2, implement,
    (edk::command_desc{"撤销热键", "UnRegHotKey",
        "撤销所注册的系统热键", 3}),
    edk::arg("窗口句柄", "窗口句柄"),
    edk::arg("热键标识", "注册热键时所返回的热键标识"))
