#include "command.hpp"

// 命令 46「取位置所在行」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    if (args.integer(1) < 0) return;
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_LINEFROMPOSITION, args.integer(1)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "位置",
        .m_szExplain = "指定待转换到行的位置",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取位置所在行",
    .m_szEgName = "LineFromPosition",
    .m_szExplain = "取指定位置所在的行，如果位置超出文档长，则返回文档最后所在行",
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

CODESTYLEEDIT_COMMAND(46, codestyleedit_fn_LineFromPosition)
