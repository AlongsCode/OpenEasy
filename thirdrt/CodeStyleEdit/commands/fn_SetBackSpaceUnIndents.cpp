#include "command.hpp"

// 命令 98「置退格去缩进」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_SETBACKSPACEUNINDENTS, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "使用缩进",
        .m_szExplain = "使用缩进。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置退格去缩进",
    .m_szEgName = "SetBackSpaceUnIndents",
    .m_szExplain = "设置是否按退格键时去掉完整缩进，为真是设置，为假则按TAB键处理",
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

CODESTYLEEDIT_COMMAND(98, codestyleedit_fn_SetBackSpaceUnIndents)
