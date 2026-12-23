#include "command.hpp"

// 命令 136「置自动完成分隔符」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    const auto text = args.text(1);
    const auto separator = text.empty() ? 0 : static_cast<unsigned char>(text.front());
    editor.send(SCI_AUTOCSETSEPARATOR, separator);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "分隔字符",
        .m_szExplain = "指定分隔字符",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成分隔符",
    .m_szEgName = "AutocSetSeparator",
    .m_szExplain = "设置自动完成分隔符，用来分割“显示自动完成”命令中设置的字符列表",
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

CODESTYLEEDIT_COMMAND(136, codestyleedit_fn_AutocSetSeparator)
