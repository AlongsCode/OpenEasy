#include "command.hpp"

// 命令 2「置单元格文本」

namespace {
void fnSetCellString(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto grid = a.unit<Grid>();
    if (!grid)
        return;
    int row = a.integer(1), column = a.integer(2);
    if (!grid->contains(column, row))
        return;
    grid->cells[{column, row}] = a.text(3);
    grid->redraw();
    result->m_bool = TRUE;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行",
        .m_szExplain = "行索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列",
        .m_szExplain = "列索引",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "值",
        .m_szExplain = "文本值",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "置单元格文本",
    .m_szEgName = "SetCellString",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 2, vclbase_SetCellString, vclbase::run_command<&fnSetCellString>, command)
