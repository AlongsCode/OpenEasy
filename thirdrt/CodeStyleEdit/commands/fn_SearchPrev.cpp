#include "command.hpp"

// 命令 20「搜索上一个」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_SEARCHPREV, args.integer(1), pointer(string_arg(args, 2))));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "查找方式",
        .m_szExplain = "查找文本的方式，可以为“#代码编辑框常量.全字匹配”或“#代码编辑框常量.区分大小写”或“#代码编辑框常量.正则表达式”",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "待查找文本",
        .m_szExplain = "待查找的文本",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "搜索上一个",
    .m_szEgName = "SearchPrev",
    .m_szExplain = "以指定查找方式查找已被找到文本的上一个指定文本，返回符合的文本的开始位置，失败返回-1",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(20, codestyleedit_fn_SearchPrev)
