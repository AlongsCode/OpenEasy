#include "command.hpp"

// 命令 14「显示斑马线」

namespace {
using namespace egrid;

void implement([[maybe_unused]] abi::mdata_inf* result, int argc, abi::mdata_inf* args) {
    const Arguments a{args, argc};
    const auto grid = a.unit<Grid>();
    if (!grid)
        return;
    grid->stripes = std::clamp(a.integer(1), 0, 2);
    grid->stripe_first = a.integer(2);
    grid->stripe_second = a.integer(3);
    grid->redraw();
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "行列",
        .m_szExplain = "指定斑马线的类型，为以下常量值之一： 1: #表格常量.行斑马线； 2: #表格常量.列斑马线； ",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "奇数行列颜色",
        .m_szExplain = "奇数行或列的背景颜色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "偶数行列颜色",
        .m_szExplain = "偶数行或列的背景颜色",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "显示斑马线",
    .m_szEgName = "ShowZebraLine",
    .m_szExplain = "用不同的颜色显示奇偶行或列。",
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

EDK_DEFINE_NAMED_RAW_CMD(eGrid, 14, egrid_fnShowZebraLine,
    egrid::run_command<&implement>, command)
