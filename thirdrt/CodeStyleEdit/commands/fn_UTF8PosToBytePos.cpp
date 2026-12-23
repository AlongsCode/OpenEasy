#include "command.hpp"

// 命令 180「UTF8位置到字节位置」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const auto length = static_cast<int>(editor.send(SCI_GETLENGTH));
    const int position = args.integer(1);
    if (position < 0 || position > length) return;
    int current = 0;
    for (int i = 0; i < position && current < length; ++i) {
        const auto lead = static_cast<unsigned char>(editor.send(SCI_GETCHARAT, current));
        const int size = lead < 0xc0 ? 1 : lead < 0xe0 ? 2 : lead < 0xf0 ? 3 : lead < 0xf5 ? 4 : 1;
        current = std::min(length, current + size);
    }
    result.m_int = current;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "UTF8位置",
        .m_szExplain = "以UTF8作为单位长度的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "UTF8位置到字节位置",
    .m_szEgName = "UTF8PosToBytePos",
    .m_szExplain = "Scintilla内部对数据的存储采用了UTF8编码格式英文字母数字占用1个字节，中文占用3个字节。并且它本身提供的涉及位置的API所使用的位置单位都是字节，所以这就对处理中文（以及其它亚洲国家的语言，比如日文，韩文等）造成了很多不便。本命令的功能就是处理UTF8位置转换到字节位置。当需要对多语言混合的数据进行定位时，可以把它们的位置单位看成UFT8，然后使用本命令转换为字节单位，接下来就可以使用其它命令进行处理了。位置从0开始，如果位置超出数据长度返回0",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(180, codestyleedit_fn_UTF8PosToBytePos)
