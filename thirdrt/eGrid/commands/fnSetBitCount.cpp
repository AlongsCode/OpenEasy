#include "command.hpp"

// 命令 41「置单元格小数位数」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int col = a.integer(1), digits = a.integer(2);
    if (numeric_col(*grid, col) && digits >= 0 && digits <= 9) {
        grid->column(col).digits = digits;
        for (int row = grid->fixed_rows(); row < grid->rows(); ++row) {
            Position p{row, col};
            if (!grid->read_cell(p).text.empty())
                grid->write_text(p, grid->read_cell(p).text);
        }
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
        .m_szExplain = "需要置小数位数的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "小数位数",
        .m_szExplain = "指定数值或货币类型数据的小数位数。为0 - 9之间的数。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置单元格小数位数",
    .m_szEgName = "SetBitCount",
    .m_szExplain = "指定单元格数字的小数位数，只对数值型和货币型单元格有效。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 41, egrid_fnSetBitCount,
    egrid::run_command<&implement>, command)
