#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 70「取类型」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int32_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->get_num_format() : 0;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 70, ecalc_fnUnlNumGetNumFormat, implement,
    (edk::command_desc{"取类型", "GetNumType",
        "计算并获取当前本对象所对应易语言的基础数据类型，便于导出数据到易语言基础数字数据类型，返回值为以下常量值之一：0、#非任何类型；1、#字节型；2、#短整数型；3、#整数型；4、#长整数型；5、#小数型；6、#双精度小数型", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
