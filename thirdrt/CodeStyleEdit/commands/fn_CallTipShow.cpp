#include "command.hpp"

// 命令 154「显示提示块」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_CALLTIPSHOW, args.integer(1), pointer(string_arg(args, 2)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "开始位置",
        .m_szExplain = "指定开始位置，即在第几个字符的下面显示提示块。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "提示文本",
        .m_szExplain = "指定提示文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "显示提示块",
    .m_szEgName = "CallTipShow",
    .m_szExplain = "显示提示块，如果已经有一个显示的提示块则本次调用无效果。开始位置指定了在文档中指定字符位置显示提示块。提示块是一个在用户输入函数名后用来提示函数参数的小窗口，它与自动完成列表是有冲突的，它们之间只有一个可视活动状态即只能有一个是可见的。如果提示块被显示出来自动完成列表将隐藏，如果显示一个自动完成列表框，显示的提示块同样将隐藏",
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

CODESTYLEEDIT_COMMAND(154, codestyleedit_fn_CallTipShow)
