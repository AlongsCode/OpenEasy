#include "command.hpp"

// 命令 68「刷新单元格」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->recalculate();
    grid->redraw();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "刷新单元格",
    .m_szEgName = "RefreshCell",
    .m_szExplain = "刷新表格单元格。主要用于计算公式结果单元格的刷新。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 68, egrid_fnRefreshCell,
    egrid::run_command<&implement>, command)
