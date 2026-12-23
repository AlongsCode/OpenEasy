#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 102「清除小数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    auto* u = ecalc::self_get(self);
    return u ? u->kill_float_inplace() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 102, ecalc_fnUnlNumKillFloatNum, implement,
    (edk::command_desc{"清除小数", "KillFloatNum",
        "清除本对象的小数部分，成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
