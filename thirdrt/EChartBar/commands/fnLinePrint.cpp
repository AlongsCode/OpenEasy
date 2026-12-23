#include "arguments.hpp"
#include "../units/chart.hpp"

// 命令 2「打印」

namespace {
void implement(abi::mdata_inf*, int argc, abi::mdata_inf* args) {
    EChartBar::Arguments a{args, argc};
    auto chart = a.unit<EChartBar::ChartUnit<EChartBar::Kind::Line>>();
    if (!chart || !a.has(1)) return;
    chart->print(args[1].m_unit, a.integer(2), a.integer(3), a.integer(4, -1), a.integer(5, -1));
}
} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "打印对象",
        .m_szExplain = "打印机的设备对象",
        .m_dtType = 0x00010021u,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "起始点横坐标",
        .m_szExplain = "图形在打印纸上的起始打印点的逻辑横坐标，默认为纸的左上顶点横坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "起始点纵坐标",
        .m_szExplain = "图形在打印纸上的起始打印点的逻辑纵坐标，默认为纸的左上顶点纵坐标",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图表宽度",
        .m_szExplain = "打印图表的宽度值，默认为图表窗口宽度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
    {
        .m_szName = "图表高度",
        .m_szExplain = "打印图表的高度值，默认为图表窗口高度",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "打印",
    .m_szEgName = "LinePrint",
    .m_szExplain = "打印线图",
    .m_shtCategory = -1,
    .m_wState = static_cast<abi::CommandState>(abi::cmd_os(abi::os_win)),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(EChartBar, 2, echartbar_fnLinePrint,
    EChartBar::run_command<&implement>, command)
