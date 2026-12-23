#include "../components.hpp"
#include "chart.hpp"

abi::hunit_t EDK_WINAPI support_components::BarChart::EChartBar_BarChart_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return EChartBar::create(EChartBar::make<EChartBar::ChartUnit<EChartBar::Kind::Bar>>, data, size, style,
                             static_cast<HWND>(parent), id, x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_BarChart(abi::InterfaceId id) {
    return EChartBar::interface_for(id, &support_components::BarChart::EChartBar_BarChart_CreateUnit,
                                    reinterpret_cast<abi::pfn_interface_t>(
                                        &EChartBar::convert_for<EChartBar::ChartUnit<EChartBar::Kind::Bar>>));
}
abi::hunit_t EDK_WINAPI support_components::PieChart::EChartBar_PieChart_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return EChartBar::create(EChartBar::make<EChartBar::ChartUnit<EChartBar::Kind::Pie>>, data, size, style,
                             static_cast<HWND>(parent), id, x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_PieChart(abi::InterfaceId id) {
    return EChartBar::interface_for(id, &support_components::PieChart::EChartBar_PieChart_CreateUnit,
                                    reinterpret_cast<abi::pfn_interface_t>(
                                        &EChartBar::convert_for<EChartBar::ChartUnit<EChartBar::Kind::Pie>>));
}
abi::hunit_t EDK_WINAPI support_components::LineChart::EChartBar_LineChart_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return EChartBar::create(EChartBar::make<EChartBar::ChartUnit<EChartBar::Kind::Line>>, data, size, style,
                             static_cast<HWND>(parent), id, x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_LineChart(abi::InterfaceId id) {
    return EChartBar::interface_for(
        id, &support_components::LineChart::EChartBar_LineChart_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(
            &EChartBar::convert_for<EChartBar::ChartUnit<EChartBar::Kind::Line>>));
}
