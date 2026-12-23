#include "command.hpp"

// 命令 26「拷贝指定范围」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    if (args.integer(1) >= 0 && args.integer(2) >= 0) editor.send(SCI_COPYRANGE, args.integer(1), args.integer(2));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "开始位置",
        .m_szExplain = "开始拷贝位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "结束位置",
        .m_szExplain = "结束拷贝位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "拷贝指定范围",
    .m_szEgName = "CopyRange",
    .m_szExplain = "拷贝指定范围内的数据到剪切板",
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

CODESTYLEEDIT_COMMAND(26, codestyleedit_fn_CopyRange)
