#include "command.hpp"

// 命令 5「取选择起始行」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    result->m_int = grid->selected().first.row;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取选择起始行",
    .m_szEgName = "SelMinRow",
    .m_szExplain = "被选择的区域起始于光标所在行。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 5, egrid_fnSelMinRow,
    egrid::run_command<&implement>, command)
