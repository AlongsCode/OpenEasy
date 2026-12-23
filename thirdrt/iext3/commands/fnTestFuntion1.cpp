#include "../library.hpp"

// 命令 0「命令命令一」

namespace {
std::string fnTestFuntion1() {
    // 原库保留的隐藏测试命令。
    return {};
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext3, 0, iext3_fnTestFuntion1, fnTestFuntion1,
                     (edk::command_desc{"命令命令一", "Command1", "", 0,
                                        abi::CommandState::Hidden |
                                            static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}))
