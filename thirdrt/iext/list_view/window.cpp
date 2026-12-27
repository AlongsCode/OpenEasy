#include "../components.hpp"
#include "window.hpp"

namespace iext::list_view {
namespace {

abi::bool_t EDK_WINAPI get_property(abi::hunit_t unit, int index, abi::unit_property_value* value) {
    auto state = window_state(window_of(unit));
    if (!state || !value) return FALSE;
    const auto prop = static_cast<Property>(index);
    if (prop == Property::EditingText) {
        value->m_szText = state->editingText.data();
        return TRUE;
    }
    if (!state->id.design) {
        switch (prop) {
        case Property::Current: value->m_int = ListView_GetNextItem(state->window, -1, LVNI_SELECTED); return TRUE;
        case Property::TextColor: value->m_clr = ListView_GetTextColor(state->window); return TRUE;
        case Property::TextBackColor: value->m_clr = ListView_GetTextBkColor(state->window); return TRUE;
        case Property::BackColor: value->m_clr = ListView_GetBkColor(state->window); return TRUE;
        default: break;
        }
    }
    try {
        return state->props.get(prop, *value);
    } catch (const std::exception&) {
        return FALSE;
    }
}

abi::bool_t EDK_WINAPI change_property(abi::hunit_t unit, int index, abi::unit_property_value* value, char** tip) {
    if (tip) *tip = nullptr;
    auto state = window_state(window_of(unit));
    const auto prop = static_cast<Property>(index);
    try {
        return state && value && state->props.set(prop, *value) && state->update(prop);
    } catch (const std::exception&) {
        return FALSE;
    }
}

abi::handle_t EDK_WINAPI save_properties(abi::hunit_t unit) {
    try {
        if (auto state = window_state(window_of(unit))) return state->props.save();
    } catch (const std::exception&) {}
    return nullptr;
}

abi::handle_t EDK_WINAPI convert_properties(abi::byte_t* data, int* size, abi::pfn_cnv_t convert, std::intptr_t param) {
    if (!size || !convert) return nullptr;
    const int input_size = std::exchange(*size, 0);
    try {
        auto props = Properties::load(data, input_size);
        props.convert(convert, param);
        return props.save(size);
    } catch (const std::exception&) {
        return nullptr;
    }
}
} // namespace
} // namespace iext::list_view

abi::hunit_t EDK_WINAPI support_components::ListView::iext_ListView_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent,
    unsigned id, abi::handle_t, int x, int y, int width, int height,
    abi::dword_t formId, abi::dword_t unitId, abi::handle_t, abi::bool_t design) {
    using namespace iext::list_view;
    try {
        auto state = std::make_shared<Window>();
        state->props = Properties::load(data, size);
        state->owner = static_cast<HWND>(parent);
        state->notify_owner = state->owner;
        state->id = {formId, unitId, TRUE}; // 载入初始表项时暂缓事件。
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_LISTVIEW_CLASSES};
        if (!InitCommonControlsEx(&controls)) return 0;
        std::unique_ptr<HWND__, decltype(&DestroyWindow)> window(CreateWindowExW(0, WC_LISTVIEWW, L"",
            style | list_style(state->props), x, y, width, height, state->owner,
            reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), GetModuleHandleW(nullptr), nullptr), DestroyWindow);
        if (!window) return 0;
        state->window = window.get();
        if (!watch_window(state)) return 0;
        state->initialize();
        state->id.design = design;
        const auto unit = edk::host::notify(abi::NotifySys::NasCreateCwndObjectFromHwnd,
                                            abi::NotifyPtr(window.get()), abi::NotifyPtr(&state->id));
        if (!unit || unit == abi::nr_err) return 0;
        window.release(); // 核心库接管窗口销毁，WM_NCDESTROY 释放组件状态。
        return unit;
    } catch (const std::exception&) {
        return 0;
    }
}

extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_ListView(abi::InterfaceId id) {
    using namespace iext::list_view;
    switch (id) {
    case abi::InterfaceId::DlgInitCustomizeData: return reinterpret_cast<abi::pfn_interface_t>(&customize_dialog);
    case abi::InterfaceId::CreateUnit: return reinterpret_cast<abi::pfn_interface_t>(&support_components::ListView::iext_ListView_CreateUnit);
    case abi::InterfaceId::NotifyPropertyChanged: return reinterpret_cast<abi::pfn_interface_t>(&change_property);
    case abi::InterfaceId::GetAllPropertyData: return reinterpret_cast<abi::pfn_interface_t>(&save_properties);
    case abi::InterfaceId::GetPropertyData: return reinterpret_cast<abi::pfn_interface_t>(&get_property);
    case abi::InterfaceId::LangCnv: return reinterpret_cast<abi::pfn_interface_t>(&convert_properties);
    default: return nullptr;
    }
}
