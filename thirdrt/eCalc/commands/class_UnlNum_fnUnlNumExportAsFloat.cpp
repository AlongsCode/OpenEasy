#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 79「导出小数」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
float implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_float() : 0.0f;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 79, ecalc_fnUnlNumExportAsFloat, implement,
    (edk::command_desc{"导出小数", "ExportFloat",
        "导出本对象到小数型数据，注意：本对象当前所存储的数据必须是吻合小数型的数据", -1, abi::CommandState::Hidden | static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
