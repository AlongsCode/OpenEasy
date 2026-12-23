#include "command.hpp"

// 命令 12「清除文档风格」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf) {
    editor.send(SCI_CLEARDOCUMENTSTYLE);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清除文档风格",
    .m_szEgName = "ClearDocumentStyle",
    .m_szExplain = "清除编辑框中文档的风格",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(12, codestyleedit_fn_ClearDocumentStyle)
