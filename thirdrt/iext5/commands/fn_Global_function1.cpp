#include "../library.hpp"

// 命令 0「全局命令一」

namespace {
bool fn_Global_function1([[maybe_unused]] std::string_view 参数一) {
    // 原版隐藏测试命令始终返回真。
    return true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(iext5, 0, iext5_fn_Global_function1, fn_Global_function1,
                     (edk::command_desc{"全局命令一", "", "", 1,
                                        abi::CommandState::Hidden |
                                            static_cast<abi::CommandState>(abi::cmd_os(abi::os_win))}),
                     edk::arg("参数一"))
