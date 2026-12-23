#include "../components.hpp"
#include "html.hpp"
abi::hunit_t EDK_WINAPI support_components::SimpleHtml::iext5_SimpleHtml_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext5::create(iext5::make<iext5::Html>, data, size, style, static_cast<HWND>(parent), id, x, y, width,
                         height, form, unit, design);
}
namespace iext5 {
abi::bool_t EDK_WINAPI customize(abi::hunit_t, int, abi::bool_t *, void *);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext5_GetInterface_SimpleHtml(abi::InterfaceId id) {
    if (id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(&iext5::customize);

    return iext5::interface_for(id, &support_components::SimpleHtml::iext5_SimpleHtml_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext5::convert_for<iext5::Html>));
}
