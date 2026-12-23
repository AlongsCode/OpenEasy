#pragma once
#include "library.hpp"

namespace support_components {
struct OutlookBar {
    static abi::hunit_t EDK_WINAPI iext3_OutlookBar_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                               unsigned, abi::handle_t, int, int, int, int,
                                                               abi::dword_t, abi::dword_t, abi::handle_t,
                                                               abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext3_GetInterface_OutlookBar(abi::InterfaceId);

namespace support_components {
struct PageControl {
    static abi::hunit_t EDK_WINAPI iext3_PageControl_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                                unsigned, abi::handle_t, int, int, int, int,
                                                                abi::dword_t, abi::dword_t, abi::handle_t,
                                                                abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext3_GetInterface_PageControl(abi::InterfaceId);
