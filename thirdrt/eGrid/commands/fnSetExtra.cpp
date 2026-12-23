#include "command.hpp"

// 命令 49「置边距」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    const int margin = a.integer(5);
    if (margin >= 0)
        update_cells(*grid,range(*grid,a), [margin](Position, Cell &cell) { cell.margin = margin; });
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
    {
        .m_szName = "边距",
        .m_szExplain = "如果本参数被省略，默认值为9。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 9,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置边距",
    .m_szEgName = "SetExtra",
    .m_szExplain = "设置指定单元格在表现其中数据时至其单元格边框之间的空白距离，单位为0.1毫米。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 49, egrid_fnSetExtra,
    egrid::run_command<&implement>, command)
