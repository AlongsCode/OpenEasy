#include "command.hpp"

// 命令 15「置风格位」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    if (args.integer(1) < 0) return;
    editor.send(SCI_SETSTYLEBITS, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "位长度",
        .m_szExplain = "指定风格位位长度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置风格位",
    .m_szEgName = "SetStyleBits",
    .m_szExplain = "设置风格位的位长度，最大可以使用7位作为风格位，剩下的作为指示器位。默认使用5位作为风格位",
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

CODESTYLEEDIT_COMMAND(15, codestyleedit_fn_SetStyleBits)
