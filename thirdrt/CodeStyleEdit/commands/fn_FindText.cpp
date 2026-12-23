#include "command.hpp"

// 命令 17「查找文本」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    TextToFind search{{args.integer(2), args.integer(3)},
                      const_cast<char *>(string_arg(args, 4)), {}};
    if (editor.send(SCI_FINDTEXT, args.integer(1), pointer(&search)) < 0) return;
    args.output(5, search.chrgText.cpMin);
    args.output(6, search.chrgText.cpMax);
    result.m_bool = TRUE;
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
        .m_szName = "开始查找位置",
        .m_szExplain = "开始查找的字符位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "结束查找位置",
        .m_szExplain = "结束查找的字符位置",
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
    {
        .m_szName = "符合文本开始位置",
        .m_szExplain = "匹配到的符合要求的文本在文档中的开始位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
    {
        .m_szName = "符合文本结束位置",
        .m_szExplain = "匹配到的符合要求的文本在文档中的结束位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty | abi::ArgState::ReceiveVar,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "查找文本",
    .m_szEgName = "FindText",
    .m_szExplain = "在文档中根据指定的查找方式查找文本，查找结果保存在“符合文本开始位置”及“符合文本结束位置”中，查找失败返回假，上述2个变量无意义",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(17, codestyleedit_fn_FindText)
