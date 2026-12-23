#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 80「导出双精度数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
double implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_double() : 0.0;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 80, ecalc_fnUnlNumExportAsDouble, implement,
    (edk::command_desc{"导出双精度数", "ExportDouble",
        "导出本对象到双精度型数据，注意：本对象当前所存储的数据必须是吻合双精度型的数据", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
