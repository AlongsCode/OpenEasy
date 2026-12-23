#pragma once
#include "library.hpp"

namespace support_components {
struct ColorDialog {
    static abi::hunit_t EDK_WINAPI vclbase_ColorDialog_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct FindDialog {
    static abi::hunit_t EDK_WINAPI vclbase_FindDialog_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct GIFButton {
    static abi::hunit_t EDK_WINAPI vclbase_GIFButton_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct HotKey {
    static abi::hunit_t EDK_WINAPI vclbase_HotKey_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct LabeledEdit {
    static abi::hunit_t EDK_WINAPI vclbase_LabeledEdit_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct MaskEdit {
    static abi::hunit_t EDK_WINAPI vclbase_MaskEdit_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct OpenPictureDialog {
    static abi::hunit_t EDK_WINAPI vclbase_OpenPictureDialog_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct SingleInstance {
    static abi::hunit_t EDK_WINAPI vclbase_SingleInstance_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct ValueListEditor {
    static abi::hunit_t EDK_WINAPI vclbase_ValueListEditor_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLComboBoxEx {
    static abi::hunit_t EDK_WINAPI vclbase_VCLComboBoxEx_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLForm {
    static abi::hunit_t EDK_WINAPI vclbase_VCLForm_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLGrid {
    static abi::hunit_t EDK_WINAPI vclbase_VCLGrid_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLPanel {
    static abi::hunit_t EDK_WINAPI vclbase_VCLPanel_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLRadioGroup {
    static abi::hunit_t EDK_WINAPI vclbase_VCLRadioGroup_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLRbSplitter {
    static abi::hunit_t EDK_WINAPI vclbase_VCLRbSplitter_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLScrollBox {
    static abi::hunit_t EDK_WINAPI vclbase_VCLScrollBox_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLSplitter {
    static abi::hunit_t EDK_WINAPI vclbase_VCLSplitter_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
struct VCLTBitBtn {
    static abi::hunit_t EDK_WINAPI vclbase_VCLTBitBtn_CreateUnit(abi::byte_t*, int, abi::dword_t, abi::handle_t, unsigned,
        abi::handle_t, int, int, int, int, abi::dword_t, abi::dword_t, abi::handle_t, abi::bool_t);
};
} // namespace support_components
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_ColorDialog(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_FindDialog(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_GIFButton(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_HotKey(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_LabeledEdit(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_MaskEdit(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_OpenPictureDialog(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_SingleInstance(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_ValueListEditor(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLComboBoxEx(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLForm(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLGrid(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLPanel(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLRadioGroup(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLRbSplitter(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLScrollBox(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLSplitter(abi::InterfaceId);
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLTBitBtn(abi::InterfaceId);
