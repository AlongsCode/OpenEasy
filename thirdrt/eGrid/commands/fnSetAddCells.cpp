#include "command.hpp"

// 命令 66「置累加公式」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int col = a.integer(1), first = a.integer(2), last = a.integer(3);
    const int target = a.integer(4, last < INT_MAX ? last + 1 : last);
    if (valid_col(*grid, col) && first >= 0 && first <= last && last < grid->rows() &&
        target >= 0 && target < grid->rows() && (target < first || target > last)) {
        grid->sums.push_back({col, first, last, target});
        grid->recalculate();
        grid->redraw();
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "要设置累加公式的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始行",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "终止行",
        .m_szExplain = "",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "结果行",
        .m_szExplain = "如果本参数被省略，默认值为终止行的下一行。只能在起始行之前或终止行之后。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置累加公式",
    .m_szEgName = "SetAddCells",
    .m_szExplain = "设置纵向单元格累加公式。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 66, egrid_fnSetAddCells,
    egrid::run_command<&implement>, command)
