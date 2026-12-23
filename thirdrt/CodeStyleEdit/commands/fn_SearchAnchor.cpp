#include "command.hpp"

// 命令 18「搜索标记」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf) {
    editor.send(SCI_SEARCHANCHOR);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "搜索标记",
    .m_szEgName = "SearchAnchor",
    .m_szExplain = "以当前光标位置作为“搜索下一个”与“搜索上一个”命令开始搜索的位置标记",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(18, codestyleedit_fn_SearchAnchor)
