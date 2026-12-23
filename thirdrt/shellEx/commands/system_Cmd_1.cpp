#include "../runtime.hpp"

// 命令 12「取指针地址」

namespace {
    std::intptr_t implement(edk::variadic<edk::any_arg> 参数) {
        return shell_ext::address(参数);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(shellEx, 12, shellex_system_Cmd_1, implement,
    (edk::command_desc{"取指针地址", "GetAddr",
        "返回一个结构的指针地址。", 4, abi::CommandState::AllowAppendNewArg}),
    edk::arg("参数", "要取得地址的一个参数"))
