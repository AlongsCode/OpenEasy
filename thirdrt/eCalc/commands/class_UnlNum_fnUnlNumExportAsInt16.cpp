#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 76「导出短整数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int16_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_int16() : std::int16_t{0};
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 76, ecalc_fnUnlNumExportAsInt16, implement,
    (edk::command_desc{"导出短整数", "ExportShort",
        "导出本对象到短整型数据，注意：本对象当前所存储的数据必须是吻合短整型的数据", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
