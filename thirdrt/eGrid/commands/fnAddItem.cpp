#include "command.hpp"

// 命令 29「添加下拉列表内容」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->choices.push_back(wide(a, 1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "列表内容",
        .m_szExplain = "表格所包含的下拉列表框的列表内容。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "添加下拉列表内容",
    .m_szEgName = "AddItem",
    .m_szExplain = "设置列类型为列表型之前应先添加下拉列表内容。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 29, egrid_fnAddItem,
    egrid::run_command<&implement>, command)
