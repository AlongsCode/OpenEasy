#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 64「销毁」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    auto* u = ecalc::self_ensure(self);
    if (!u) {
        return false;
    }
    *u = ecalc::UnlNum::zero();
    return true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 64, ecalc_fnUnlNumDestroy, implement,
    (edk::command_desc{"销毁", "Destroy",
        "删除本对象已存在的数据，使用本方法后，本对象的数据将被变成整数\"0\"", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
