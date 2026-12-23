#include "command.hpp"

// 命令 76「置风格字符集」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_STYLESETCHARACTERSET, args.integer(1), args.integer(2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "风格号",
        .m_szExplain = "指定风格号，风格号范围从0-127，其中32-39系统保留为“风格_*”常量使用",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "字节集编号",
        .m_szExplain = "字节的集编号",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置风格字符集",
    .m_szEgName = "StyleSetCharacterSet",
    .m_szExplain = "设置风格字符集",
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

CODESTYLEEDIT_COMMAND(76, codestyleedit_fn_StyleSetCharacterSet)
