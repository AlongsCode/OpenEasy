#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 68「导出文本」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::string implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_string() : std::string("0");
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 68, ecalc_fnUnlNumExportString, implement,
    (edk::command_desc{"导出文本", "ExportString",
        "以文本型的格式导出当前本对象所存储的数字数据", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
