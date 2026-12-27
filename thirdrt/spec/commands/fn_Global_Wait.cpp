#include "../library.hpp"
#include "../spec_call.hpp"

// 命令 7「延迟」

namespace {
    void fn_Global_Wait(std::int32_t 等待时间) {
        edk_lib::spec::execute_wait(等待时间);
    }
} // namespace

EDK_DEFINE_NAMED_CMD(spec, 7, spec_fn_Global_Wait, fn_Global_Wait,
    (edk::command_desc{"延迟", "Delay",
        "延迟一段时间，然后继续执行后面的程序代码。与易语言核心支持库中的“延时()”命令不同的是，本命令在等待期间允许用户进行其它操作（如点击按钮等）。", 1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux | abi::os_android))}),
    edk::arg("等待时间", "单位为毫秒。提示：1000毫秒等于1秒。"))
