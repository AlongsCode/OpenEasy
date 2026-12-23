#pragma once
#include "library.hpp"

namespace support_components {

#define FIGURES_COMPONENT(Type, name)                                                        \
    struct Type {                                                                            \
        static abi::hunit_t EDK_WINAPI Figures_##name##_CreateUnit(                             \
            abi::byte_t*, int, abi::dword_t, abi::handle_t, std::uint32_t, abi::handle_t,       \
            int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);         \
        static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);                \
    };
FIGURES_COMPONENT(Type0, FigureWindow)
FIGURES_COMPONENT(Type1, Figure)
#undef FIGURES_COMPONENT

void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;

} // namespace support_components
