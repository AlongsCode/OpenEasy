#include "command.hpp"

// 命令 143「置自动完成单选」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETCHOOSESINGLE, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "单一选定",
        .m_szExplain = "是否单一选定",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成单选",
    .m_szEgName = "AutocSetChooseSingle",
    .m_szExplain = "如果本命令设置为真时，自动完成列表框中只有一个选项，系统将自动把这个选项中的文本增加到文档中，同时列表框被隐藏。默认情况下即使只有一条选项也不隐藏自动完成列表框",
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

CODESTYLEEDIT_COMMAND(143, codestyleedit_fn_AutocSetChooseSingle)
