#pragma once
#include "library.hpp"

namespace support_components {
template<int Index>
struct Type {
    static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId);
};
using Type0 = Type<0>;
using Type1 = Type<1>;
using Type2 = Type<2>;
using Type3 = Type<3>;
using Type4 = Type<4>;
using Type5 = Type<5>;
using Type7 = Type<7>;
template<> abi::pfn_interface_t EDK_WINAPI Type<0>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<1>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<2>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<3>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<4>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<5>::GetInterface(abi::InterfaceId);
template<> abi::pfn_interface_t EDK_WINAPI Type<7>::GetInterface(abi::InterfaceId);
void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;
}
