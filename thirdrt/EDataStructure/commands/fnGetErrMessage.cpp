#include "../library.hpp"

// 命令 87「取失败原因」

namespace {
    std::string fnGetErrMessage() {
        return eds::last_error_message();
    }
} // namespace

EDK_DEFINE_NAMED_CMD(EDataStructure, 87, edatastructure_fnGetErrMessage, fnGetErrMessage,
    (edk::command_desc{"取失败原因", "DSGetErrMsg",
        "得到上次方法执行失败的原因信息。该方法必须在方法执行失败后马上执行，才能正确取出失败原因", 1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
