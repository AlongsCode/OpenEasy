#include "../library.hpp"
#include "../ecalc_unlnum.hpp"

// 命令 74「取字符」
// 所属类 edk_lib::ecalc::UnlNum

namespace {
std::uint8_t implement(edk::self<ecalc::UnlNum> self, std::int32_t pos) {
    const auto* u = ecalc::self_get(self);
    return u ? u->get_any_char(pos) : static_cast<std::uint8_t>(' ');
}
} // namespace

EDK_DEFINE_NAMED_CMD(eCalc, 74, ecalc_fnUnlNumGetAnyChar, implement,
    (edk::command_desc{"取字符", "GetChar",
        "获取本对象所表示的数字文本在任意位置的数字字符，指定的序号参数必须大于等于1且小于等于字符串长度", -1, static_cast<abi::CommandState>(abi::cmd_os(abi::os_win | abi::os_linux))}),
    edk::arg("字符位置序号", "要获取的字符在整个数字文本中的位置，序号从\"1\"开始。如果本参数指定的序号在数字文本中不存在，那么本方法将出错"))
