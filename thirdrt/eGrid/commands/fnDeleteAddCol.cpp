#include "command.hpp"

// 命令 69「删除累加公式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const auto col = a.integer(1);
    result->m_bool = std::erase_if(grid->sums, [col](const Sum &sum) { return sum.col == col; }) != 0;
    grid->redraw();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "要删除累加公式的列号，列号从0开始。-1表示删除所有累加公式。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除累加公式",
    .m_szEgName = "DeleteAddCol",
    .m_szExplain = "删除指定列的单元格累加公式。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 69, egrid_fnDeleteAddCol,
    egrid::run_command<&implement>, command)
