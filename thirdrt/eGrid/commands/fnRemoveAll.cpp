#include "command.hpp"

// 命令 28「清空下拉列表」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->choices.clear();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "清空下拉列表",
    .m_szEgName = "RemoveAll",
    .m_szExplain = "删除所有的下拉列表项。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 28, egrid_fnRemoveAll,
    egrid::run_command<&implement>, command)
