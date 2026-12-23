#pragma once

#include "library.hpp"

namespace support_components {

struct CodeStyleEditControl {
    static abi::hunit_t EDK_WINAPI CodeStyleEdit_CodeStyleEdit_CreateUnit(
        abi::byte_t* data, std::int32_t size, abi::dword_t style, abi::handle_t parent,
        std::uint32_t id, abi::handle_t menu, std::int32_t x, std::int32_t y,
        std::int32_t width, std::int32_t height, abi::dword_t formId, abi::dword_t unitId,
        abi::handle_t designer, abi::bool_t designMode);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId id);
};

} // namespace support_components
