#include "../components.hpp"
#include "controls.hpp"
namespace vclbase {
namespace {
template<Kind kind> std::shared_ptr<Unit> make_control() {
    return std::make_shared<Control>(kind);
}
template<Factory factory>
abi::handle_t EDK_WINAPI convert_control(abi::byte_t *data,int *size,abi::pfn_cnv_t callback,intptr_t argument) {
    return convert(factory,data,size,callback,argument);
}
} // namespace
} // namespace vclbase

abi::hunit_t EDK_WINAPI support_components::ColorDialog::vclbase_ColorDialog_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::ColorDialog>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_ColorDialog(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::ColorDialog::vclbase_ColorDialog_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::ColorDialog>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_ColorDialog(abi::InterfaceId id) {
    return vclbase_GetInterface_ColorDialog(id);
}
abi::hunit_t EDK_WINAPI support_components::FindDialog::vclbase_FindDialog_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::FindDialog>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_FindDialog(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::FindDialog::vclbase_FindDialog_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::FindDialog>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_FindDialog(abi::InterfaceId id) {
    return vclbase_GetInterface_FindDialog(id);
}
abi::hunit_t EDK_WINAPI support_components::GIFButton::vclbase_GIFButton_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::GifButton>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_GIFButton(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::GIFButton::vclbase_GIFButton_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::GifButton>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_GIFButton(abi::InterfaceId id) {
    return vclbase_GetInterface_GIFButton(id);
}
abi::hunit_t EDK_WINAPI support_components::HotKey::vclbase_HotKey_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::HotKey>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_HotKey(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::HotKey::vclbase_HotKey_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::HotKey>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_HotKey(abi::InterfaceId id) {
    return vclbase_GetInterface_HotKey(id);
}
abi::hunit_t EDK_WINAPI support_components::LabeledEdit::vclbase_LabeledEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::LabeledEdit>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_LabeledEdit(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::LabeledEdit::vclbase_LabeledEdit_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::LabeledEdit>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_LabeledEdit(abi::InterfaceId id) {
    return vclbase_GetInterface_LabeledEdit(id);
}
abi::hunit_t EDK_WINAPI support_components::MaskEdit::vclbase_MaskEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::MaskEdit>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_MaskEdit(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::MaskEdit::vclbase_MaskEdit_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::MaskEdit>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_MaskEdit(abi::InterfaceId id) {
    return vclbase_GetInterface_MaskEdit(id);
}
abi::hunit_t EDK_WINAPI support_components::OpenPictureDialog::vclbase_OpenPictureDialog_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::PictureDialog>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_OpenPictureDialog(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::OpenPictureDialog::vclbase_OpenPictureDialog_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::PictureDialog>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_OpenPictureDialog(abi::InterfaceId id) {
    return vclbase_GetInterface_OpenPictureDialog(id);
}
abi::hunit_t EDK_WINAPI support_components::SingleInstance::vclbase_SingleInstance_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::SingleInstance>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_SingleInstance(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::SingleInstance::vclbase_SingleInstance_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::SingleInstance>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_SingleInstance(abi::InterfaceId id) {
    return vclbase_GetInterface_SingleInstance(id);
}
abi::hunit_t EDK_WINAPI support_components::ValueListEditor::vclbase_ValueListEditor_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::ValueList>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_ValueListEditor(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::ValueListEditor::vclbase_ValueListEditor_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::ValueList>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_ValueListEditor(abi::InterfaceId id) {
    return vclbase_GetInterface_ValueListEditor(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLComboBoxEx::vclbase_VCLComboBoxEx_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::Combo>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLComboBoxEx(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLComboBoxEx::vclbase_VCLComboBoxEx_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::Combo>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLComboBoxEx(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLComboBoxEx(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLForm::vclbase_VCLForm_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::Form>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLForm(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLForm::vclbase_VCLForm_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::Form>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLForm(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLForm(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLGrid::vclbase_VCLGrid_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make<vclbase::Grid>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLGrid(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLGrid::vclbase_VCLGrid_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make<vclbase::Grid>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLGrid(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLGrid(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLPanel::vclbase_VCLPanel_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::Panel>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLPanel(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLPanel::vclbase_VCLPanel_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::Panel>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLPanel(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLPanel(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLRadioGroup::vclbase_VCLRadioGroup_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::RadioGroup>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLRadioGroup(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLRadioGroup::vclbase_VCLRadioGroup_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::RadioGroup>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLRadioGroup(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLRadioGroup(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLRbSplitter::vclbase_VCLRbSplitter_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::RbSplitter>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLRbSplitter(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLRbSplitter::vclbase_VCLRbSplitter_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::RbSplitter>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLRbSplitter(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLRbSplitter(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLScrollBox::vclbase_VCLScrollBox_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::ScrollBox>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLScrollBox(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLScrollBox::vclbase_VCLScrollBox_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::ScrollBox>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLScrollBox(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLScrollBox(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLSplitter::vclbase_VCLSplitter_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::Splitter>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLSplitter(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLSplitter::vclbase_VCLSplitter_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::Splitter>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLSplitter(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLSplitter(id);
}
abi::hunit_t EDK_WINAPI support_components::VCLTBitBtn::vclbase_VCLTBitBtn_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t,
    int x, int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return vclbase::create(vclbase::make_control<vclbase::Kind::BitButton>, data, size, style, static_cast<HWND>(parent), id,
        x, y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI vclbase_GetInterface_VCLTBitBtn(abi::InterfaceId id) {
    return vclbase::interface_for(id, &support_components::VCLTBitBtn::vclbase_VCLTBitBtn_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&vclbase::convert_control<vclbase::make_control<vclbase::Kind::BitButton>>));
}
extern "C" abi::pfn_interface_t EDK_WINAPI VCLBase_GetInterface_VCLTBitBtn(abi::InterfaceId id) {
    return vclbase_GetInterface_VCLTBitBtn(id);
}
