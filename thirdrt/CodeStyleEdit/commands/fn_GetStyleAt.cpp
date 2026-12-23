#include "command.hpp"

// 命令 14「取风格字符」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    if (args.integer(1) < 0) return;
    result.m_byte = static_cast<decltype(result.m_byte)>(editor.send(SCI_GETSTYLEAT, args.integer(1)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "位置",
        .m_szExplain = "指定获取风格字符的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取风格字符",
    .m_szEgName = "GetStyleAt",
    .m_szExplain = "返回指定位置上的风格字符，出错返回0",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_byte,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(14, codestyleedit_fn_GetStyleAt)
