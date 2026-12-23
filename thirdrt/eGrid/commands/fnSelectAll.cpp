#include "command.hpp"

// 命令 2「全部选择」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->select({{grid->fixed_rows(), grid->fixed_cols()}, {grid->rows()-1, grid->cols()-1}});
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "全部选择",
    .m_szEgName = "SelectAll",
    .m_szExplain = "选择所有单元格。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 2, egrid_fnSelectAll,
    egrid::run_command<&implement>, command)
