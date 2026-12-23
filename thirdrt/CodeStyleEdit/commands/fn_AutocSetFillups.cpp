#include "command.hpp"

// 命令 142「置自动完成填充字符」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETFILLUPS, 0, pointer(string_arg(args, 1)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列表",
        .m_szExplain = "指定列表",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成填充字符",
    .m_szEgName = "AutocSetFillups",
    .m_szExplain = "如果在自动完成列表显示时输入了填充字符，当前被选择的文本将被增加到文档中，并且填充字符也被增加进文档中。一些通用的填充字符是“(”，“[”，“.”。根据语言的不同还有一些其它的字符可以作为填充字符。默认情况下不设置填充字符",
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

CODESTYLEEDIT_COMMAND(142, codestyleedit_fn_AutocSetFillups)
