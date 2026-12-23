#include "../library.hpp"

// 命令 10「取虚数」
// 所属类 edk_lib::ecalc::Complex

namespace {
double implement(edk::self<ecalc::Complex> self) {
    const auto* c = ecalc::self_get(self);
    return c ? c->imag : 0.0;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 10, ecalc_fnComplexGetIma, implement,
    (edk::command_desc{"取虚数", "GetImaComplex",
        "获取复数中的虚数部分", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
