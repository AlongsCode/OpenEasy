#include "../library.hpp"

// 命令 9「取实数」
// 所属类 edk_lib::ecalc::Complex

namespace {
double implement(edk::self<ecalc::Complex> self) {
    const auto* c = ecalc::self_get(self);
    return c ? c->real : 0.0;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 9, ecalc_fnComplexGetReal, implement,
    (edk::command_desc{"取实数", "GetRealComplex",
        "获取复数中的实数部分", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
