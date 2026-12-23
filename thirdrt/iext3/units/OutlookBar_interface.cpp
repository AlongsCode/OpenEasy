#include "../components.hpp"
#include "controls.hpp"
abi::hunit_t EDK_WINAPI support_components::OutlookBar::iext3_OutlookBar_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext3::create(iext3::make<iext3::Outlook>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext3_GetInterface_OutlookBar(abi::InterfaceId id) {

    return iext3::interface_for(id, &support_components::OutlookBar::iext3_OutlookBar_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext3::convert_for<iext3::Outlook>));
}
