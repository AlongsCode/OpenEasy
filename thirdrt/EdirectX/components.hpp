#pragma once

#include "library.hpp"

#include <type_traits>

namespace support_components {

// 组件 0「输入设备」
struct Type0 {
    static abi::hunit_t EDK_WINAPI EdirectX_CDXInput_CreateUnit(abi::byte_t *propertyData,
                                                                std::int32_t propertySize, abi::dword_t style,
                                                                abi::handle_t parent, std::uint32_t id,
                                                                abi::handle_t menu, std::int32_t x, std::int32_t y,
                                                                std::int32_t width, std::int32_t height,
                                                                abi::dword_t formId, abi::dword_t unitId,
                                                                abi::handle_t designer, abi::bool_t designMode);

    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};
} // namespace support_components
