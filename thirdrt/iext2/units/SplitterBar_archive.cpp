#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
SplitterBar::SplitterBar() : Unit({default_color, 0}) {
    version = 1;
}
void SplitterBar::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    fields(in, out, {BackColor, Orientation});
}
void SplitterBar::convert(abi::pfn_cnv_t fn, intptr_t arg) {}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::SplitterBar::iext2_SplitterBar_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::SplitterBar>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SplitterBar(abi::InterfaceId id) {
    if (id == abi::InterfaceId::PropertyUpdateUi)
        return nullptr;
    if (id == abi::InterfaceId::LangCnv)
        return nullptr;
    return iext2::interface_for(id, &support_components::SplitterBar::iext2_SplitterBar_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::SplitterBar>));
}
