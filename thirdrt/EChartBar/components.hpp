#pragma once
#include "library.hpp"
namespace support_components {
struct BarChart {
    static abi::hunit_t EDK_WINAPI EChartBar_BarChart_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned, abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct PieChart {
    static abi::hunit_t EDK_WINAPI EChartBar_PieChart_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned, abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct LineChart {
    static abi::hunit_t EDK_WINAPI EChartBar_LineChart_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned, abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
} // namespace support_components

extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_BarChart(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_PieChart(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI echartbar_GetInterface_LineChart(abi::InterfaceId);
