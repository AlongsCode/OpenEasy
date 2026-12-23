#pragma once

#include "library.hpp"

#include <type_traits>

namespace twain_components {
void call(int,abi::mdata_inf*,int,abi::mdata_inf*) noexcept;

// 组件 0「数码设备」
struct Type0 {
    static abi::hunit_t EDK_WINAPI twain_TwainControl_CreateUnit(
        abi::byte_t* propertyData, std::int32_t propertySize,
        abi::dword_t style, abi::handle_t parent, std::uint32_t id, abi::handle_t menu,
        std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
        abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t designMode);

    static_assert(std::is_same_v<decltype(&twain_TwainControl_CreateUnit), abi::pfn_create_unit_t>);

    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interfaceId);
};

// 组件 2「视频设备」
struct Type2 {
    static abi::hunit_t EDK_WINAPI twain_capControl_CreateUnit(
        abi::byte_t* propertyData, std::int32_t propertySize,
        abi::dword_t style, abi::handle_t parent, std::uint32_t id, abi::handle_t menu,
        std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
        abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t designMode);

    static_assert(std::is_same_v<decltype(&twain_capControl_CreateUnit), abi::pfn_create_unit_t>);

    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interfaceId);
};

} // namespace twain_components
