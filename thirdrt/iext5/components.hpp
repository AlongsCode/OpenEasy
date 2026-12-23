#pragma once
#include "library.hpp"
namespace support_components {
struct Q_tip {
    static abi::hunit_t EDK_WINAPI iext5_Q_tip_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                          unsigned, abi::handle_t, int, int, int, int,
                                                          abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext5_GetInterface_Q_tip(abi::InterfaceId);
namespace support_components {
struct SimpleHtml {
    static abi::hunit_t EDK_WINAPI iext5_SimpleHtml_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                               unsigned, abi::handle_t, int, int, int, int,
                                                               abi::dword_t, abi::dword_t, abi::handle_t,
                                                               abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext5_GetInterface_SimpleHtml(abi::InterfaceId);
