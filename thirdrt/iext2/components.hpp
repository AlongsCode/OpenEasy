#pragma once
#include "library.hpp"

namespace support_components {
struct SuperBtn {
    static abi::hunit_t EDK_WINAPI iext2_SuperBtn_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                             unsigned, abi::handle_t, int, int, int, int,
                                                             abi::dword_t, abi::dword_t, abi::handle_t,
                                                             abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SuperBtn(abi::InterfaceId);

namespace support_components {
struct SuperAnimateBox {
    static abi::hunit_t EDK_WINAPI iext2_SuperAnimateBox_CreateUnit(abi::byte_t *, int, abi::dword_t,
                                                                    abi::handle_t, unsigned, abi::handle_t, int,
                                                                    int, int, int, abi::dword_t, abi::dword_t,
                                                                    abi::handle_t, abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SuperAnimateBox(abi::InterfaceId);

namespace support_components {
struct SplitterBar {
    static abi::hunit_t EDK_WINAPI iext2_SplitterBar_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                                unsigned, abi::handle_t, int, int, int, int,
                                                                abi::dword_t, abi::dword_t, abi::handle_t,
                                                                abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SplitterBar(abi::InterfaceId);

namespace support_components {
struct RichEdit {
    static abi::hunit_t EDK_WINAPI iext2_RichEdit_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                             unsigned, abi::handle_t, int, int, int, int,
                                                             abi::dword_t, abi::dword_t, abi::handle_t,
                                                             abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_RichEdit(abi::InterfaceId);

namespace support_components {
struct IPEditBox {
    static abi::hunit_t EDK_WINAPI iext2_IPEditBox_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                              unsigned, abi::handle_t, int, int, int, int,
                                                              abi::dword_t, abi::dword_t, abi::handle_t,
                                                              abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_IPEditBox(abi::InterfaceId);

namespace support_components {
struct CartoonBox {
    static abi::hunit_t EDK_WINAPI iext2_CartoonBox_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                               unsigned, abi::handle_t, int, int, int, int,
                                                               abi::dword_t, abi::dword_t, abi::handle_t,
                                                               abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_CartoonBox(abi::InterfaceId);

namespace support_components {
struct CartoonObject {
    static abi::hunit_t EDK_WINAPI iext2_CartoonObject_CreateUnit(abi::byte_t *, int, abi::dword_t, abi::handle_t,
                                                                  unsigned, abi::handle_t, int, int, int, int,
                                                                  abi::dword_t, abi::dword_t, abi::handle_t,
                                                                  abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_CartoonObject(abi::InterfaceId);
