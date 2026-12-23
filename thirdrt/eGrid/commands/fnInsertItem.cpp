#include "command.hpp"

// 命令 45「插入下拉列表项」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    const int index = a.integer(1);
    if (index >= 0 && static_cast<std::size_t>(index) <= grid->choices.size()) {
        grid->choices.insert(grid->choices.begin() + index, wide(a, 2));
        result->m_bool = TRUE;
    }
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列号",
        .m_szExplain = "需要插入下拉列表项的列号。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "列表项",
        .m_szExplain = "",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "插入下拉列表项",
    .m_szEgName = "InsertItem",
    .m_szExplain = "插入指定列的下拉列表项；该列必须为列表型。成功返回真、失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 45, egrid_fnInsertItem,
    egrid::run_command<&implement>, command)
