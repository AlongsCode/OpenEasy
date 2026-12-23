#include "command.hpp"

// 命令 120「置指示器风格」

namespace {
using namespace codestyleedit;
void implement(Editor &editor, const Arguments &args, abi::mdata_inf) {
    editor.send(SCI_INDICSETSTYLE, args.integer(1), args.integer(2));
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
    {
        .m_szName = "指示器风格",
        .m_szExplain = "指示器的风格",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置指示器风格",
    .m_szEgName = "IndicSetStyle",
    .m_szExplain = "风格数据中有3位用来表示指示器风格，即指示器有7个槽，指示器号范围0-6。本命令可以指定指示器号所对应的指示器风格类型。指示器风格类型为“指示器风格_*”",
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

CODESTYLEEDIT_COMMAND(120, codestyleedit_fn_IndicSetStyle)
