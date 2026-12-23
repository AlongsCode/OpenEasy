#include "command.hpp"

// 命令 12「复制选定文本」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->clipboard(1);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "复制选定文本",
    .m_szEgName = "CopySelectText",
    .m_szExplain = "将当前选中（单选或块选）单元格的文本内容复制到剪切板。",
    .m_shtCategory = -1,
    .m_wState = abi::CommandState::None,
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 12, egrid_fnCopySelectText,
    egrid::run_command<&implement>, command)
