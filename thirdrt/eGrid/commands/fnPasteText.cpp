#include "command.hpp"

// 命令 13「粘贴」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->clipboard(2);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "粘贴",
    .m_szEgName = "PasteText",
    .m_szExplain = "将剪切板的内容粘贴到指定单元格。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 13, egrid_fnPasteText,
    egrid::run_command<&implement>, command)
