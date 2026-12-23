#pragma once
#include "library.hpp"

namespace support_components {

struct CnCalendarDateBox {
    static abi::hunit_t EDK_WINAPI CnCalendar_CnCalendar_CreateUnit(
        abi::byte_t*, int, abi::dword_t, abi::handle_t, std::uint32_t, abi::handle_t,
        int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};

struct CnCalendarMonthView {
    static abi::hunit_t EDK_WINAPI CnCalendar_CnMonthCalendar_CreateUnit(
        abi::byte_t*, int, abi::dword_t, abi::handle_t, std::uint32_t, abi::handle_t,
        int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};

} // namespace support_components
