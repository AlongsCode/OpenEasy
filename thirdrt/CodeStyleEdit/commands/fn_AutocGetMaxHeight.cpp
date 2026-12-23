#include "command.hpp"

// 命令 150「取自动完成最大行数」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_AUTOCGETMAXHEIGHT));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取自动完成最大行数",
    .m_szEgName = "AutocGetMaxHeight",
    .m_szExplain = "取得自动完成最大行数",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(150, codestyleedit_fn_AutocGetMaxHeight)
