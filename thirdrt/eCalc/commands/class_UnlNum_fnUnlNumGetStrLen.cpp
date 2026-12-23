#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 71「取长度」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::int32_t implement(edk::self<ecalc::UnlNum> self) {
    const auto* u = ecalc::self_get(self);
    return u ? u->str_len() : 0;
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 71, ecalc_fnUnlNumGetStrLen, implement,
    (edk::command_desc{"取长度", "GetStrLen",
        "计算并获取本对象如果转换为文本型数据时，字符的长度", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}))
