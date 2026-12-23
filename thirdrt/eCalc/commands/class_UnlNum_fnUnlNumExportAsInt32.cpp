#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 77「导出整数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int32_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_int32() : std::int32_t{0};
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 77, ecalc_fnUnlNumExportAsInt32, implement,
    (edk::command_desc{"导出整数", "ExportInt",
        "导出本对象到整数型数据，注意：本对象当前所存储的数据必须是吻合整数型的数据", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
