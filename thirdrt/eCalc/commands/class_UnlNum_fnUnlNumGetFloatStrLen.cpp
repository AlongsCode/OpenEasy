#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 73「取小数长度」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int32_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->float_str_len() : -1;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 73, ecalc_fnUnlNumGetFloatStrLen, implement,
    (edk::command_desc{"取小数长度", "GetFloatStrLen",
        "计算并获取本对象如果转换为文本型数据时，小数部分字符的长度，注意：尾端0将被忽略", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
