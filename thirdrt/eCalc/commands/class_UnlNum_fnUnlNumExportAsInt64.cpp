#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 78「导出长整数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int64_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_int64() : std::int64_t{0};
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 78, ecalc_fnUnlNumExportAsInt64, implement,
    (edk::command_desc{"导出长整数", "ExportInt64",
        "导出本对象到长整型数据，注意：本对象当前所存储的数据必须是吻合长整型的数据", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
