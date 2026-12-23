#pragma once
#include "library.hpp"

namespace support_components {
    struct TreeBox {
        static abi::hunit_t EDK_WINAPI iext_TreeBox_CreateUnit(
            abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
            unsigned id, abi::handle_t menu, int x, int y, int width, int height,
            abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t design);
        static_assert(std::is_same_v<decltype(&iext_TreeBox_CreateUnit), abi::pfn_create_unit_t>);
    };
    struct StatusBar {
        static abi::hunit_t EDK_WINAPI iext_StatusBar_CreateUnit(
            abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
            unsigned id, abi::handle_t menu, int x, int y, int width, int height,
            abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t design);
        static_assert(std::is_same_v<decltype(&iext_StatusBar_CreateUnit), abi::pfn_create_unit_t>);
    };
    struct ToolBar {
        static abi::hunit_t EDK_WINAPI iext_ToolBar_CreateUnit(
            abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
            unsigned id, abi::handle_t menu, int x, int y, int width, int height,
            abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t design);
        static_assert(std::is_same_v<decltype(&iext_ToolBar_CreateUnit), abi::pfn_create_unit_t>);
    };
    struct ListView {
        static abi::hunit_t EDK_WINAPI iext_ListView_CreateUnit(
            abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
            unsigned id, abi::handle_t menu, int x, int y, int width, int height,
            abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t design);
        static_assert(std::is_same_v<decltype(&iext_ListView_CreateUnit), abi::pfn_create_unit_t>);
    };
    struct TransLabel {
        static abi::hunit_t EDK_WINAPI iext_TransLabel_CreateUnit(
            abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
            unsigned id, abi::handle_t menu, int x, int y, int width, int height,
            abi::dword_t formId, abi::dword_t unitId, abi::handle_t designer, abi::bool_t design);
        static_assert(std::is_same_v<decltype(&iext_TransLabel_CreateUnit), abi::pfn_create_unit_t>);
    };
}

extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_TreeBox(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_StatusBar(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_ToolBar(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_ListView(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_TransLabel(abi::InterfaceId);
