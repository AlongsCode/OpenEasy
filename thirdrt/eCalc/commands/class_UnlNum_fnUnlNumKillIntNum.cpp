#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 103「清除整数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    auto* u = ecalc::self_get(self);
    return u ? u->kill_int_inplace() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 103, ecalc_fnUnlNumKillIntNum, implement,
    (edk::command_desc{"清除整数", "KillIntNum",
        "清除本对象的整数部分，整数部分将被重置为0，成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
