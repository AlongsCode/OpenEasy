#include "command.hpp"

// 命令 62「清空单元格数据」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    result->m_bool = update_cells(*grid,range(*grid,a), [](Position, Cell &cell) {
        cell.text.clear();
        cell.image.clear();
        cell.drawable.reset();
        cell.controls.clear();
        cell.checked = false;
    });
    grid->stop_flash();
    grid->set_hot_control({-1, -1}, -1);
    grid->set_pressed_control({-1, -1}, -1);
    grid->recalculate();
    grid->redraw();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "起始行",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始列",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "终止行",
        .m_szExplain = "如果本参数被省略，默认值为起始行。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "终止列",
        .m_szExplain = "如果本参数被省略，默认值为起始列。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "清空单元格数据",
    .m_szEgName = "ClearCellData",
    .m_szExplain = "清除指定区域的单元格的内容。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 62, egrid_fnClearCellData,
    egrid::run_command<&implement>, command)
