#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 84「是否为零」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->is_zero() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 84, ecalc_fnUnlNumIsZero, implement,
    (edk::command_desc{"是否为零", "IsZero",
        "判断本对象当前所存储的数据是否为\"0\"，如果为\"0\"，则返回真；否则，返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
