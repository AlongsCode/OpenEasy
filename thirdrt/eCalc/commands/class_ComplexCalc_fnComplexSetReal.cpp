#include "../library.hpp"

// 命令 11「置实数」
// 所属类 edk_lib::ecalc::Complex

namespace {
bool implement(edk::self<ecalc::Complex> self, double value) {
    auto* c = ecalc::self_ensure(self);
    if (!c) {
        return false;
    }
    c->real = value;
    return true;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 11, ecalc_fnComplexSetReal, implement,
    (edk::command_desc{"置实数", "SetRealComplex",
        "设置复数的实数部分", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("要设置的数据", "要设置的数据，实数部分或虚数部分"))
