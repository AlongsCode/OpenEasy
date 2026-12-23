#include "../library.hpp"

// 命令 12「置虚数」
// 所属类 edk_lib::ecalc::Complex

namespace {
bool implement(edk::self<ecalc::Complex> self, double value) {
    auto* c = ecalc::self_ensure(self);
    if (!c) {
        return false;
    }
    c->imag = value;
    return true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 12, ecalc_fnComplexSetIma, implement,
    (edk::command_desc{"置虚数", "SetImaComplex",
        "设置复数的虚数部分", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("要设置的数据", "要设置的数据，实数部分或虚数部分"))
