#include "../components.hpp"
#include "menu.hpp"
abi::hunit_t EDK_WINAPI support_components::SupperMenu::ExtMenu_SupperMenu_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return ExtMenu::create(ExtMenu::make<ExtMenu::Menu>, data, size, style, static_cast<HWND>(parent), id, x, y,
                           width, height, form, unit, design);
}
namespace ExtMenu {
abi::bool_t EDK_WINAPI customize(abi::hunit_t, int, abi::bool_t *, void *);
}
extern "C" abi::pfn_interface_t EDK_WINAPI extmenu_GetInterface_SupperMenu(abi::InterfaceId id) {
    if (id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(&ExtMenu::customize);

    return ExtMenu::interface_for(id, &support_components::SupperMenu::ExtMenu_SupperMenu_CreateUnit,
                                  reinterpret_cast<abi::pfn_interface_t>(&ExtMenu::convert_for<ExtMenu::Menu>));
}
