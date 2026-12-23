#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 67「导入文本」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self, std::string_view text) {
    auto* u = ecalc::self_ensure(self);
    if (!u) {
        return false;
    }
    return u->import_string(text);
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 67, ecalc_fnUnlNumImportString, implement,
    (edk::command_desc{"导入文本", "ImportString",
        "导入存储数字的文本型的数据为本对象的当前数据，该文本型必须为存储合法数字格式的文本，该数字可以是任何长度和精度，本对象以前存储的数据将被舍弃，成功返回真，失败返回假", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("数字文本", "合法的文本格式的数字数据，可以是任意精度，该数字将被转换成本数据类型特有的数字储存格式，并参与计算"))
