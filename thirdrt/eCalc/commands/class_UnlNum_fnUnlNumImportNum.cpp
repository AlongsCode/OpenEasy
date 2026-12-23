#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 69「导入数字」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
bool implement(edk::self<ecalc::UnlNum> self, edk::any_arg num) {
    auto* u = ecalc::self_ensure(self);
    if (!u) {
        return false;
    }
    return u->import_mdata(num.raw());
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 69, ecalc_fnUnlNumImportNum, implement,
    (edk::command_desc{"导入数字", "ImportNum",
        "导入当前易语言支持的所有格式的数字为当前数据类型的数据，以前的数据将被舍弃，成功返回真，失败返回假，注意：如果您导入的数据是小数有可能产生误差", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("数字", "该参数可以是易语言兼容的所有数字格式数据，例如:字节型，短整数型，整数型，长整数型，小数型，双精度小数型"))
