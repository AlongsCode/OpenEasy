#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 75「导出字节」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::uint8_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_int8() : std::uint8_t{0};
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 75, ecalc_fnUnlNumExportAsInt8, implement,
    (edk::command_desc{"导出字节", "ExportByte",
        "导出本对象到字节数据，注意：本对象当前所存储的数据必须是吻合字节型的数据", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
