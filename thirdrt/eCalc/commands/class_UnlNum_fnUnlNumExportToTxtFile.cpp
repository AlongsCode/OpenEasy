#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 66「导出文本文件」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(
    edk::self<ecalc::UnlNum> self,
    std::string_view file_path,
    std::optional<bool> overwrite) {
    const auto* u = ecalc::self_get(self);
    return u ? u->export_txt_file(file_path, overwrite.value_or(true)) : false;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 66, ecalc_fnUnlNumExportToTxtFile, implement,
    (edk::command_desc{"导出文本文件", "ImportTxtFile",
        "导出本对象当前所存储的数字到文本文件，成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("文本文件名", "要将数据导出的目的文本文件名，例如：\"c:\\1.txt\""),
    edk::arg("覆盖现有", "本参数指明是否覆盖已存在的文件", abi::Raw(abi::ArgState::None), 1))
