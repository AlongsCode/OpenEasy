#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 83「是否有小数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->has_float() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 83, ecalc_fnUnlNumHasFloat, implement,
    (edk::command_desc{"是否有小数", "HasFloat",
        "判断本对象是否有存储小数，有则返回真，否则返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
