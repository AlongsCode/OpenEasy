#include "command.hpp"

// 命令 86「自动调整表头」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->adjust_header_widths();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "自动调整表头",
    .m_szEgName = "AutoAdjustHeader",
    .m_szExplain = "根据表头设置的宽度为-1的列，平均分配列宽，铺满表格。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 86, egrid_fnAutoAdjustHeader,
    egrid::run_command<&implement>, command)
