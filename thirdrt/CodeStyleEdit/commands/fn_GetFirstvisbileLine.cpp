#include "command.hpp"

// 命令 37「取首个可视行行号」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_GETFIRSTVISIBLELINE));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取首个可视行行号",
    .m_szEgName = "GetFirstVisibleLine",
    .m_szExplain = "取得代码风格编辑框可视区内的首个可视行行号，行号从0开始",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(37, codestyleedit_fn_GetFirstvisbileLine)
