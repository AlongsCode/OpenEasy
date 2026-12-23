#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
SuperAnimateBox::SuperAnimateBox() : Unit({0, std::string{}, 1.0, default_color, default_color, 0, 0, 1, 0}) {
    version = 1;
}
void SuperAnimateBox::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    fields(in, out, {PlayPositon, Speed, BackColor, TransColor, Play, PlayOnce, CurrentFrame, AVIFileName});
}
void SuperAnimateBox::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_string(str(AVIFileName), fn, arg);
}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::SuperAnimateBox::iext2_SuperAnimateBox_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::SuperAnimateBox>, data, size, style, static_cast<HWND>(parent), id, x,
                         y, width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SuperAnimateBox(abi::InterfaceId id) {
    if (id == abi::InterfaceId::PropertyUpdateUi)
        return nullptr;
    return iext2::interface_for(
        id, &support_components::SuperAnimateBox::iext2_SuperAnimateBox_CreateUnit,
        reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::SuperAnimateBox>));
}
