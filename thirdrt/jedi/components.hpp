#pragma once
#include "library.hpp"

namespace support_components {
struct CaptionButton {
    static abi::hunit_t EDK_WINAPI jedi_CaptionButton_CreateUnit(
        abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
        int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_CaptionButton(abi::InterfaceId);

namespace support_components {
struct FilenameEdit {
    static abi::hunit_t EDK_WINAPI jedi_FilenameEdit_CreateUnit(
        abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
        int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_FilenameEdit(abi::InterfaceId);

namespace support_components {
struct DirectoryEdit {
    static abi::hunit_t EDK_WINAPI jedi_DirectoryEdit_CreateUnit(
        abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
        int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_DirectoryEdit(abi::InterfaceId);

namespace support_components {
struct TTipOfDay {
    static abi::hunit_t EDK_WINAPI jedi_TTipOfDay_CreateUnit(abi::byte_t *data, int size, abi::dword_t style,
                                                             abi::handle_t parent, unsigned id, abi::handle_t,
                                                             int x, int y, int w, int h, abi::dword_t form,
                                                             abi::dword_t unit, abi::handle_t,
                                                             abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_TTipOfDay(abi::InterfaceId);

namespace support_components {
struct FontComboBox {
    static abi::hunit_t EDK_WINAPI jedi_FontComboBox_CreateUnit(
        abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
        int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_FontComboBox(abi::InterfaceId);

namespace support_components {
struct ComboEdit {
    static abi::hunit_t EDK_WINAPI jedi_ComboEdit_CreateUnit(abi::byte_t *data, int size, abi::dword_t style,
                                                             abi::handle_t parent, unsigned id, abi::handle_t,
                                                             int x, int y, int w, int h, abi::dword_t form,
                                                             abi::dword_t unit, abi::handle_t,
                                                             abi::bool_t design);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_ComboEdit(abi::InterfaceId);
