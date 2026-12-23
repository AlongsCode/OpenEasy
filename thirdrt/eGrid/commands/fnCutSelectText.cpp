#include "command.hpp"

// 命令 11「剪切选定文本」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->clipboard(0);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "剪切选定文本",
    .m_szEgName = "CutSelectText",
    .m_szExplain = "将当前选中（单选或块选）单元格的文本内容剪切到剪切板。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 11, egrid_fnCutSelectText,
    egrid::run_command<&implement>, command)
