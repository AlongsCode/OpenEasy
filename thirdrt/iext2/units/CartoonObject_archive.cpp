#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
CartoonObject::CartoonObject()
    : Unit({std::string{},
            edk::bytes{},
            0,
            edk::bytes{},
            0,
            default_color,
            0,
            0,
            0,
            0xffffff,
            0,
            0,
            0,
            1000,
            0,
            0,
            0,
            0,
            0,
            edk::bytes{},
            edk::bytes{},
            0,
            edk::bytes{},
            0}) {
    version = 3;
}
void CartoonObject::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 3);
    fields(in, out,
           {TextColor, AutoGetTransColor, TransparentColor, Alpha, Zoom, PlayGIF, GIFDelay, GIFAutoDestroy,
            TrendColor, TrendDepth, Light, Layer, Angle, RotateFollow, ExistTime, CollideAllowed});
    if (version >= 2)
        fields(in, out, {Type});
    if (version >= 3)
        fields(in, out, {TurnType});
    fields(in, out, {Text, Font, Picture, CreateSound, DestroySound, CollidedSound});
}
void CartoonObject::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_string(str(Text), fn, arg);
    convert_font(blob(Font), fn, arg);
}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::CartoonObject::iext2_CartoonObject_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::CartoonObject>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_CartoonObject(abi::InterfaceId id) {
    if (id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(&iext2::choose_picture);
    return iext2::interface_for(id, &support_components::CartoonObject::iext2_CartoonObject_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::CartoonObject>));
}
