#include "command.hpp"

// 命令 6「保存点」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf) {
    editor.send(SCI_SETSAVEPOINT);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "保存点",
    .m_szEgName = "SetSavePoint",
    .m_szExplain = "设置文档的保存点，“撤消”或“重做”时以二次保存点之间的操作为单位进行恢复",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(6, codestyleedit_fn_SetSavePoint)
