#include "command.hpp"

// 命令 127「创建文档」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = document_id(editor.send(SCI_CREATEDOCUMENT));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "创建文档",
    .m_szEgName = "CreateDocument",
    .m_szExplain = "创建一个新文档，返回文档指针，并且文档的引用记数加1",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::high,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(127, codestyleedit_fn_CreateDocument)
