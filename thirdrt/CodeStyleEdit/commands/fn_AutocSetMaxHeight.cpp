#include "command.hpp"

// 命令 149「置自动完成最大行数」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETMAXHEIGHT, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "最大高度",
        .m_szExplain = "最大高度。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成最大行数",
    .m_szEgName = "AutocSetMaxHeight",
    .m_szExplain = "本命令用来设置自动完成列表框中最多显示的行数，如果多出最大行数则显示一个滚动条，默认为5",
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

CODESTYLEEDIT_COMMAND(149, codestyleedit_fn_AutocSetMaxHeight)
