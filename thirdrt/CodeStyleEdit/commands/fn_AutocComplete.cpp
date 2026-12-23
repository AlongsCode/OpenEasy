#include "command.hpp"

// 命令 134「自动完成」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf) {
    editor.send(SCI_AUTOCCOMPLETE);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "自动完成",
    .m_szEgName = "AutocComplete",
    .m_szExplain = "将文本自动添入文档中，与按下TAB键的效果相同",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(134, codestyleedit_fn_AutocComplete)
