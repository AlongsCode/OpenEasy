#include "command.hpp"

// 命令 13「取字符」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    const int position = args.integer(1);
    if (position < 0) return;
    const char ch = static_cast<char>(editor.send(SCI_GETCHARAT, position));
    result.m_pText = edk::host::clone_text({&ch, 1});
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "位置",
        .m_szExplain = "指定获取字符的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取字符",
    .m_szEgName = "GetCharAt",
    .m_szExplain = "返回指定位置上的字符，出错返回空文本",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

CODESTYLEEDIT_COMMAND(13, codestyleedit_fn_GetCharAt)
