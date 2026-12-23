#include "command.hpp"

// 命令 153「显示用户列表」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_USERLISTSHOW, args.integer(1), pointer(string_arg(args, 2)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列表类型",
        .m_szExplain = "列表类型。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列表",
        .m_szExplain = "列表。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "显示用户列表",
    .m_szEgName = "UserListShow",
    .m_szExplain = "本命令用来显示用户自定义列表，“列表类型”参数会在“用户列表被选择”事件中通过“列表类型”参数传回给用户。用户可以根据此类型区分不同的列表，从而实现不同的列表。用户定义列表与自动完成列表的内部结构是一样的，所以你可以使用自动完成列表相关的命令来控制用户列表。不同在于：1 “置自动完成单选”命令无效。2 用户选择某项后将触发“用户列表被选择”消息。注意：如果设置了“填充字符”或“停止字符”，那么它们还是有效的",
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

CODESTYLEEDIT_COMMAND(153, codestyleedit_fn_UserListShow)
