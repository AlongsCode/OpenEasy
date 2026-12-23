#pragma once
#include "library.hpp"

namespace support_components {

struct Type0 {
    static abi::hunit_t EDK_WINAPI EVectorAFrame_VectorAnimationFrame_CreateUnit(
        abi::byte_t*, int, abi::dword_t, abi::handle_t, std::uint32_t, abi::handle_t,
        int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};
void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;

} // namespace support_components
