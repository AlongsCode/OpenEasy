#include "command.hpp"

// 命令 141「取在开始时取消自动完成」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_AUTOCGETCANCELATSTART));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取在开始时取消自动完成",
    .m_szEgName = "AutocGetCancelAtStart",
    .m_szExplain = "取得是否在开始时取消自动完成",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(141, codestyleedit_fn_AutocGetCancelAtStart)
