#pragma once
#include "library.hpp"
namespace support_components {
struct SupperMenu {
    static abi::hunit_t EDK_WINAPI ExtMenu_SupperMenu_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                                 unsigned, abi::handle_t, int, int, int, int,
                                                                 abi::dword_t, abi::dword_t, abi::handle_t,
                                                                 abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI extmenu_GetInterface_SupperMenu(abi::InterfaceId);
