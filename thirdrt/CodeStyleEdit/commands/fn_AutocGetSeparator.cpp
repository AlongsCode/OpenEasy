#include "command.hpp"

// 命令 137「取自动完成分隔符」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_byte = static_cast<decltype(result.m_byte)>(editor.send(SCI_AUTOCGETSEPARATOR));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取自动完成分隔符",
    .m_szEgName = "AutocGetSeparator",
    .m_szExplain = "取得自动完成分隔符",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_byte,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(137, codestyleedit_fn_AutocGetSeparator)
