#include "command.hpp"

// 命令 4「取光标列号」

namespace {
using namespace egrid;

void implement(abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid || !result)
        return;
    result->m_int = grid->caret.col;
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取光标列号",
    .m_szEgName = "CaretCol",
    .m_szExplain = "返回当前光标所在单元格的列号，失败返回-1",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_int,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 4, egrid_fnCaretCol,
    egrid::run_command<&implement>, command)
