#include "command.hpp"

// 命令 145「置自动完成区分大小写」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETIGNORECASE, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "忽略大小写",
        .m_szExplain = "是否忽略大小写",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成区分大小写",
    .m_szEgName = "AutocSetIgnoreCase",
    .m_szExplain = "本命令用来设置是否区分大小写。默认情况下，输入文本与自动完成列表框中的文本成员匹配时是区分大小写的",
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

CODESTYLEEDIT_COMMAND(145, codestyleedit_fn_AutocSetIgnoreCase)
