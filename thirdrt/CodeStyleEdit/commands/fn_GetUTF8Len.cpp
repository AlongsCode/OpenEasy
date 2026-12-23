#include "command.hpp"

// 命令 182「取UTF8字符串字节长度」

namespace {
using namespace codestyleedit;
void implement(Editor, const Arguments &args, abi::mdata_inf &result) {
    result.m_int = utf8_length(string_arg(args, 1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "字符串",
        .m_szExplain = "SBCS及DBCS字符串",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取UTF8字符串字节长度",
    .m_szEgName = "GetUTF8Len",
    .m_szExplain = "把SBCS及DBCS转换到UTF8编码格式并返回它的字节长度，本命令一般用在“处理新字符”事件中确定输入字符的开始位置",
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

CODESTYLEEDIT_COMMAND(182, codestyleedit_fn_GetUTF8Len)
