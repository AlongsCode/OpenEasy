#include "command.hpp"

// 命令 58「置旁注栏响应鼠标」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_SETMARGINSENSITIVEN, args.integer(1), args.integer(2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "旁注号",
        .m_szExplain = "旁注号从0到2",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "是否响应",
        .m_szExplain = "是否响应鼠标单击",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置旁注栏响应鼠标",
    .m_szEgName = "SetMarginSensitiven",
    .m_szExplain = "设置旁注栏可以响应鼠标单击，并出发“旁注栏被单击”事件",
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

CODESTYLEEDIT_COMMAND(58, codestyleedit_fn_SetMarginSensitiven)
