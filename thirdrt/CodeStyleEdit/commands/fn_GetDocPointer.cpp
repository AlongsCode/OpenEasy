#include "command.hpp"

// 命令 125「取文档指针」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = document_id(editor.send(SCI_GETDOCPOINTER));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取文档指针",
    .m_szEgName = "GetDocPointer",
    .m_szExplain = "取当前文档的文档指针",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(125, codestyleedit_fn_GetDocPointer)
