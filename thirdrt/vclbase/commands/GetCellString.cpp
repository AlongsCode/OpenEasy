#include "command.hpp"

// 命令 1「取单元格文本」

namespace {
void fnGetCellString(abi::mdata_inf *result, int argc, abi::mdata_inf *args) {
    using namespace vclbase;
    Arguments a{args, argc};
    auto grid = a.unit<Grid>();
    if (!grid)
        return;
    auto cell = grid->cells.find({a.integer(2), a.integer(1)});
    if (cell != grid->cells.end())
        result->m_pText = edk::host::clone_text(cell->second);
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
};

constexpr abi::cmd_info command{
    .m_szName = "取单元格文本",
    .m_szEgName = "GetCellString",
    .m_szExplain = "",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_text,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(vclbase, 1, vclbase_GetCellString, vclbase::run_command<&fnGetCellString>, command)
