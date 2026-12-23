#include "command.hpp"

// 命令 176「置属性」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_SETPROPERTY, pointer(string_arg(args, 1)), pointer(string_arg(args, 2)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "键名",
        .m_szExplain = "散列的键名",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "键值",
        .m_szExplain = "散列的键值",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置属性",
    .m_szEgName = "SetProperty",
    .m_szExplain = "本命令可以用于和“词法分析器”通信，它本质上是一个散列，即一个键名对应一个键值。比如：使用“fold”键名来控制缩进，当键值为1时，开启缩进功能",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(176, codestyleedit_fn_SetProperty)
