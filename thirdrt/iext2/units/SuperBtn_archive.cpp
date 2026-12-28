#include "designer.hpp"
#include "../components.hpp"

namespace iext2 {
SuperBtn::SuperBtn()
    : Unit({0,
            0,
            0,
            0,
            0,
            1,
            0,
            edk::bytes{},
            default_color,
            edk::bytes{},
            default_color,
            edk::bytes{},
            default_color,
            edk::bytes{},
            edk::os::from_wide(L"超级按钮"),
            1,
            int(GetSysColor(COLOR_BTNTEXT)),
            int(GetSysColor(COLOR_BTNFACE)),
            int(GetSysColor(COLOR_BTNTEXT)),
            int(GetSysColor(COLOR_BTNFACE)),
            int(GetSysColor(COLOR_BTNTEXT)),
            int(GetSysColor(COLOR_BTNFACE)),
            0,
            edk::bytes{},
            edk::bytes{},
            std::string{},
            0,
            0}) {
    version = 3;
}
void SuperBtn::archive(edk::archive_reader *in, edk::archive_writer *out) {
    archive_version(in, out, 3);
    fields(in, out,
           {BtnStyle,     CheckBox,      Checked,      AlignStyle,    PressStyle,   DrawBorder, DrawFocus,
            TransColorIn, TransColorOut, DefaultColor, StandardSound, DefaultStyle, FgColorOut, BkColorOut,
            FgColorIn,    BkColorIn,     FgColorFocus, BkColorFocus,  PicIn,        PicOut,     Font,
            OverSound,    ClickSound,    Caption,      ToolTip});
    if (version >= 2)
        fields(in, out, {TransColorDisabled, PicDisabled});
    if (version >= 3)
        fields(in, out, {CornerRadius});
}
void SuperBtn::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    convert_string(str(Caption), fn, arg);
    convert_string(str(ToolTip), fn, arg);
}
} // namespace iext2

abi::hunit_t EDK_WINAPI support_components::SuperBtn::iext2_SuperBtn_CreateUnit(
    abi::byte_t *data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x,
    int y, int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return iext2::create(iext2::make<iext2::SuperBtn>, data, size, style, static_cast<HWND>(parent), id, x, y,
                         width, height, form, unit, design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext2_GetInterface_SuperBtn(abi::InterfaceId id) {
    if (id == iext2::is_default_button)
        return reinterpret_cast<abi::pfn_interface_t>(&iext2::default_button);
    return iext2::interface_for(id, &support_components::SuperBtn::iext2_SuperBtn_CreateUnit,
                                reinterpret_cast<abi::pfn_interface_t>(&iext2::convert_for<iext2::SuperBtn>));
}
