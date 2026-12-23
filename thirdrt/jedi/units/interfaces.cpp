#include "../components.hpp"
#include "units.hpp"

namespace {
abi::notify_ret_t EDK_WINAPI edit_notify(abi::NotifyUnit message, abi::notify_param_t width,
                                         abi::notify_param_t height) {
    if (message == abi::NotifyUnit::GetCreateSizeInDesigner) {
        *reinterpret_cast<int *>(width) = 100;
        *reinterpret_cast<int *>(height) = 21;
    }
    return 1;
}
} // namespace

abi::hunit_t EDK_WINAPI support_components::CaptionButton::jedi_CaptionButton_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::CaptionButton>, data, size, style, static_cast<HWND>(parent), id, x,
                        y, w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_CaptionButton(abi::InterfaceId id) {
    return jedi::interface_for(
        id, &support_components::CaptionButton::jedi_CaptionButton_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::CaptionButton>));
}

abi::hunit_t EDK_WINAPI support_components::FilenameEdit::jedi_FilenameEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::FilenameEdit>, data, size, style, static_cast<HWND>(parent), id, x,
                        y, w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_FilenameEdit(abi::InterfaceId id) {
    if (id == abi::InterfaceId::GetNotifyReceiver)
        return reinterpret_cast<abi::pfn_interface_t>(&edit_notify);
    return jedi::interface_for(
        id, &support_components::FilenameEdit::jedi_FilenameEdit_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::FilenameEdit>));
}

abi::hunit_t EDK_WINAPI support_components::DirectoryEdit::jedi_DirectoryEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::DirectoryEdit>, data, size, style, static_cast<HWND>(parent), id, x,
                        y, w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_DirectoryEdit(abi::InterfaceId id) {
    if (id == abi::InterfaceId::GetNotifyReceiver)
        return reinterpret_cast<abi::pfn_interface_t>(&edit_notify);
    return jedi::interface_for(
        id, &support_components::DirectoryEdit::jedi_DirectoryEdit_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::DirectoryEdit>));
}

abi::hunit_t EDK_WINAPI support_components::TTipOfDay::jedi_TTipOfDay_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::TTipOfDay>, data, size, style, static_cast<HWND>(parent), id, x, y,
                        w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_TTipOfDay(abi::InterfaceId id) {
    return jedi::interface_for(id, &support_components::TTipOfDay::jedi_TTipOfDay_CreateUnit,
                               reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::TTipOfDay>));
}

abi::hunit_t EDK_WINAPI support_components::FontComboBox::jedi_FontComboBox_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::FontComboBox>, data, size, style, static_cast<HWND>(parent), id, x,
                        y, w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_FontComboBox(abi::InterfaceId id) {
    return jedi::interface_for(
        id, &support_components::FontComboBox::jedi_FontComboBox_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::FontComboBox>));
}

abi::hunit_t EDK_WINAPI support_components::ComboEdit::jedi_ComboEdit_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return jedi::create(jedi::make<jedi::ComboEdit>, data, size, style, static_cast<HWND>(parent), id, x, y,
                        w, h, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI jedi_GetInterface_ComboEdit(abi::InterfaceId id) {
    if (id == abi::InterfaceId::GetNotifyReceiver)
        return reinterpret_cast<abi::pfn_interface_t>(&edit_notify);
    return jedi::interface_for(id, &support_components::ComboEdit::jedi_ComboEdit_CreateUnit,
                               reinterpret_cast<abi::pfn_interface_t>(&jedi::convert_for<jedi::ComboEdit>));
}
