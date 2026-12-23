#include "command.hpp"

// 命令 155「取消提示块」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf) {
    editor.send(SCI_CALLTIPCANCEL);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取消提示块",
    .m_szEgName = "CallTipCancel",
    .m_szExplain = "隐藏显示的提示块",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(155, codestyleedit_fn_CallTipCancel)
