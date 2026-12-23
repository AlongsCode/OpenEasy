#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 104「清除尾导零」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    auto* u = ecalc::self_get(self);
    return u ? u->kill_back_zero_inplace() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 104, ecalc_fnUnlNumKillBackZero, implement,
    (edk::command_desc{"清除尾导零", "KillBackZero",
        "清除本对象小数部分的尾段0，成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
