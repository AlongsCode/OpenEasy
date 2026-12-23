#include "command.hpp"

// 命令 64「取单元格列宽」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    result->m_int = grid->extent(position(a, grid->caret), true);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行号",
        .m_szExplain = "行号从0开始。如省略，则为当前焦点所在单元格行号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "列号",
        .m_szExplain = "列号从0开始。如省略，则为当前焦点所在单元格列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取单元格列宽",
    .m_szEgName = "GetCellWidth",
    .m_szExplain = "取得指定单元格的宽度。成功返回单元格宽度，失败返回 -1。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 64, egrid_fnGetCellWidth,
    egrid::run_command<&implement>, command)
