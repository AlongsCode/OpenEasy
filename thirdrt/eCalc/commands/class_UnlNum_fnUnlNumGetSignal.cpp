#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 82「取符号」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->get_signal() : true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 82, ecalc_fnUnlNumGetSignal, implement,
    (edk::command_desc{"取符号", "GetSignal",
        "获取本对象所表示的符号，如果本对象表示正数或0，返回真，如果表示负数，则返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
