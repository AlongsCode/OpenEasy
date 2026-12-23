#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
IPEditBox::IPEditBox() : Unit({edk::bytes{}, std::string{}}) {
    version = 1;
}
void IPEditBox::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 1);
    fields(in, out, {Font, IPAddress});
}
void IPEditBox::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    convert_string(str(IPAddress), fn, arg);
}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::IPEditBox::iext2_IPEditBox_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::IPEditBox>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_IPEditBox(abi::InterfaceId id) {
    if (id == abi::InterfaceId::GetNotifyReceiver)
        return reinterpret_cast<abi::pfn_interface_t>(&iext2::ip_notify);
    if (id == abi::InterfaceId::PropertyUpdateUi)
        return nullptr;
    return iext2::interface_for(id, &support_components::IPEditBox::iext2_IPEditBox_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::IPEditBox>));
}
