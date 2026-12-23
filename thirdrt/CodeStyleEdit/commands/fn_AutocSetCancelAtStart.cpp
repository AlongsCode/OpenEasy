#include "command.hpp"

// 命令 140「置在开始时取消自动完成」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETCANCELATSTART, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "是否删除",
        .m_szExplain = "是否删除。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置在开始时取消自动完成",
    .m_szEgName = "AutocSetCancelAtStart",
    .m_szExplain = "设置在文档光标等于自动完成列表显示时的位置相等时，是否取消自动完成列表，为真则取消，为假则不取消，默认为真",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(140, codestyleedit_fn_AutocSetCancelAtStart)
