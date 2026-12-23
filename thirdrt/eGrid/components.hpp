#pragma once
#include "library.hpp"

namespace support_components {
struct EGridControl {
    static abi::hunit_t EDK_WINAPI eGrid_EGrid_CreateUnit(
        abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, std::uint32_t id,
        abi::handle_t menu, int x, int y, int width, int height, abi::dword_t form,
        abi::dword_t unit, abi::handle_t designer, abi::bool_t design);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interface_id);
};
}

extern "C" abi::pfn_interface_t EDK_WINAPI egrid_GetInterface_EGrid(abi::InterfaceId interface_id);
