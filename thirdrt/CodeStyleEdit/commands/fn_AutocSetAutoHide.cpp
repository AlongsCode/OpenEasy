#include "command.hpp"

// 命令 147「置自动完成隐藏」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_AUTOCSETAUTOHIDE, args.integer(1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "自动隐藏",
        .m_szExplain = "是否自动隐藏",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动完成隐藏",
    .m_szEgName = "AutocSetAutoHide",
    .m_szExplain = "设置是否隐藏，默认情况下，如果用户输入的文本不能与列表中的文本匹配，列表会被隐藏。如果不想隐藏而是继续显示，可以通过使用本命令并把参数设为假来实现",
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

CODESTYLEEDIT_COMMAND(147, codestyleedit_fn_AutocSetAutoHide)
