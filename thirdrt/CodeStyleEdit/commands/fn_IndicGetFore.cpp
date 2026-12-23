#include "command.hpp"

// 命令 123「取指示器前景色」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf &result) {
    result.m_int = static_cast<decltype(result.m_int)>(editor.send(SCI_INDICGETFORE, args.integer(1)));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "指示器号",
        .m_szExplain = "指示器号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取指示器前景色",
    .m_szEgName = "IndicGetFore",
    .m_szExplain = "取得指定指示器的前景色",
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

CODESTYLEEDIT_COMMAND(123, codestyleedit_fn_IndicGetFore)
