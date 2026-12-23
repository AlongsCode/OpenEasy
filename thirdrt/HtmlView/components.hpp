#pragma once

#include "library.hpp"

namespace support_components {

struct HtmlViewerControl {
    static abi::hunit_t EDK_WINAPI HtmlView_HtmlViewer_CreateUnit(
        abi::byte_t*, std::int32_t, abi::dword_t, abi::handle_t, std::uint32_t, abi::handle_t,
        std::int32_t, std::int32_t, std::int32_t, std::int32_t, abi::dword_t, abi::dword_t,
        abi::handle_t, abi::bool_t);
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};

} // namespace support_components
