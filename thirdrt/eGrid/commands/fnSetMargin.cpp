#include "command.hpp"

// 命令 65「置打印页边距」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    constexpr std::array order{2, 3, 4, 5, 0, 1, 6};
    const int type = a.integer(1);
    if (type >= 1 && type <= static_cast<int>(order.size()))
        grid->margins[order[type - 1]] = a.integer(2);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "页边距类型",
        .m_szExplain = "需要设置的页边距类型。可以为以下常量值之一：1、#表格常量.左边距； 2、#表格常量.右边距； 3、#表格常量.上边距；4、#表格常量.下边距； 5、#表格常量.页眉； 6、#表格常量.页脚； 7、#表格常量.表头与表格间隔；。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "设置值",
        .m_szExplain = "要设置的页边距值，单位为0.1毫米。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置打印页边距",
    .m_szEgName = "SetMargin",
    .m_szExplain = "设置打印页边距。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 65, egrid_fnSetMargin,
    egrid::run_command<&implement>, command)
