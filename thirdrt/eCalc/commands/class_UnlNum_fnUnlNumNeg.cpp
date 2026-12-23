#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 100「负」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self) {
    auto* u = ecalc::self_get(self);
    return u ? u->negate_inplace() : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 100, ecalc_fnUnlNumNeg, implement,
    (edk::command_desc{"负", "Neg",
        "反转一个本对象的正负符号并返回反转后的值", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
