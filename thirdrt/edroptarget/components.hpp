#pragma once

#include "library.hpp"

#include <type_traits>

namespace support_components {

constexpr auto window_handle_type = sizeof(void*) == sizeof(std::int32_t) ? abi::sdt_int : abi::sdt_int_ptr;

void register_drop_target(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;
void unregister_drop_target(abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;

// 组件 0「拖放对象」
struct Type0 {
    static abi::hunit_t EDK_WINAPI edroptarget_DropTarget_CreateUnit(
        abi::byte_t* propertyData, std::int32_t propertySize,
        abi::dword_t style, abi::handle_t parent, std::uint32_t id, abi::handle_t menu,
        std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height,
        abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t designMode);

    static_assert(std::is_same_v<decltype(&edroptarget_DropTarget_CreateUnit), abi::pfn_create_unit_t>);

    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId interfaceId);
};

} // namespace support_components
