#include "../components.hpp"
#include "bar.hpp"
abi::hunit_t EDK_WINAPI support_components::SuperBar::iext6_SuperBar_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext6::create(iext6::make<iext6::Bar>, data, size, style, static_cast<HWND>(parent), id, x, y, width,
                         height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext6_GetInterface_SuperBar(abi::InterfaceId id) {

    return iext6::interface_for(id, &support_components::SuperBar::iext6_SuperBar_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext6::convert_for<iext6::Bar>));
}
