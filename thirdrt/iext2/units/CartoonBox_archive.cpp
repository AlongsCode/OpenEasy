#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
CartoonBox::CartoonBox()
    : Unit({0, default_color, edk::bytes{}, 0, 1, 12, 0, 0, 1, 0xffffff, 0, default_color, edk::bytes{}}) {
    version = 2;
}
void CartoonBox::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 2);
    fields(in, out, {Border, BackColor, PicDrawMode});
    if (version >= 2)
        fields(in, out,
               {PenStyle, DrawRop2, PenWidth, PenColor, BrushStyle, BrushColor, TextColor, TextBackColor, Font});
    fields(in, out, {Pic});
}
void CartoonBox::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::CartoonBox::iext2_CartoonBox_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::CartoonBox>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_CartoonBox(abi::InterfaceId id) {
    if (id == abi::InterfaceId::LangCnv)
        return nullptr;
    return iext2::interface_for(id, &support_components::CartoonBox::iext2_CartoonBox_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::CartoonBox>));
}
