#include "command.hpp"

// 命令 42「置自动换行」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const bool wrap = a.integer(5) != 0;
    result->m_bool = update_cells(*grid,range(*grid,a), [wrap](Position, Cell &cell) {
        cell.format = DT_NOPREFIX | (cell.format & (DT_CENTER | DT_RIGHT)) |
                      (wrap ? DT_WORDBREAK : (DT_SINGLELINE | DT_VCENTER));
    });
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
        .m_szName = "是否自动换行",
        .m_szExplain = "单元格内容自动换行标记。真为自动换行、假为单行显示。",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 1,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置自动换行",
    .m_szEgName = "SetWordBreak",
    .m_szExplain = "指定单元格数据的换行方式。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 42, egrid_fnSetWordBreak,
    egrid::run_command<&implement>, command)
