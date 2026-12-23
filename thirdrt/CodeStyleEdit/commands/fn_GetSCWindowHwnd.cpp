#include "command.hpp"

// 命令 179「取SC窗口句柄」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(editor.handle()));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取SC窗口句柄",
    .m_szEgName = "GetSCWindowHwnd",
    .m_szExplain = "因为Scintilla窗口有一个与它大小完全一样的父窗口，使用“取窗口句柄”命令取出来的是SC窗口的父窗口的句柄，而本命令可以取出SC窗口的句柄",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(179, codestyleedit_fn_GetSCWindowHwnd)
