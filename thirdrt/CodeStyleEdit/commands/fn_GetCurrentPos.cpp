#include "command.hpp"

// 命令 43「取当前位置」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_GETCURRENTPOS));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取当前位置",
    .m_szEgName = "GetCurrentPos",
    .m_szExplain = "取当前位置",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(43, codestyleedit_fn_GetCurrentPos)
