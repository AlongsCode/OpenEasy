#include "command.hpp"

// 命令 85「自动调整行列」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    const bool ignore_header = a.has(1) && a.data[1].m_bool;
    grid->autosize_row(-1);
    grid->autosize_col(-1, ignore_header);
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "忽略表头",
        .m_szExplain = "为真时忽略表头，只计算其他单元格",
        .m_dtType = abi::sdt_bool,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::HasDefaultValue,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "自动调整行列",
    .m_szEgName = "AutoSizeRowColumn",
    .m_szExplain = "根据内容长度、字体大小调整行高、列宽",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 85, egrid_fnAutoSizeRowColumn,
    egrid::run_command<&implement>, command)
