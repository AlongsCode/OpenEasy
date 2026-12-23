#pragma once
#include "library.hpp"

namespace support_components {
struct Type0 { static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId); };
struct Type1 { static abi::pfn_interface_t EDK_WINAPI GetInterface(abi::InterfaceId); };
void execute(int command, abi::mdata_inf* result, int argc, abi::mdata_inf* args) noexcept;
}
