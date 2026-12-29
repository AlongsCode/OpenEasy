#include "../components.hpp"
#include "grid.hpp"

abi::hunit_t EDK_WINAPI support_components::EGridControl::eGrid_EGrid_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, std::uint32_t id,
    abi::handle_t, int x, int y, int width, int height, abi::dword_t form,
    abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    const auto result = egrid::create(egrid::make<egrid::Grid>, data, size, style, static_cast<HWND>(parent),
                                      id, x, y, width, height, form, unit, design);
    if (result && result != abi::nr_err)
        egrid::install_keydown_tracker(egrid::window_of(result));
    return result;
}

namespace {
abi::bool_t EDK_WINAPI wants_key(abi::hunit_t unit, std::uint16_t key) {
    return unit && key == VK_TAB;
}
}

abi::pfn_interface_t EDK_WINAPI support_components::EGridControl::GetInterface(abi::InterfaceId interface_id) {
    if (interface_id == abi::InterfaceId::IsNeedThisKey)
        return reinterpret_cast<abi::pfn_interface_t>(&wants_key);
    if (interface_id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(&egrid::customize);
    if (interface_id == abi::InterfaceId::LangCnv || interface_id == abi::InterfaceId::PropertyUpdateUi)
        return nullptr;
    return egrid::interface_for(interface_id, &eGrid_EGrid_CreateUnit, nullptr);
}

extern "C" abi::pfn_interface_t EDK_WINAPI egrid_GetInterface_EGrid(abi::InterfaceId interface_id) {
    return support_components::EGridControl::GetInterface(interface_id);
}
