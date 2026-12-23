#include "command.hpp"

// 命令 169「置折叠标志」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_SETFOLDFLAGS, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "标志",
        .m_szExplain = "标志。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置折叠标志",
    .m_szEgName = "SetFoldFlags",
    .m_szExplain = "置折叠标志。折叠标志控制了当设置折叠属性为1，并且当前词法分析器支持折叠时正文中折叠线的显示类型。1 当折叠展开时，画出折叠框架。2 当折叠展开时，在折叠处上方画折叠线。4 当折叠收缩时，在折叠处上方画折叠线。8 当折叠展开时，在折叠处下方画折叠线。16 当折叠收缩时，在折叠处下方画折叠线。64 在旁注栏显示16进制的折叠层号。",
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

CODESTYLEEDIT_COMMAND(169, codestyleedit_fn_SetFoldFlags)
