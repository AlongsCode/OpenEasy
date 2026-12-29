#include "native.hpp"
#include <shlwapi.h>

namespace iext3 {

void set_border(HWND window, int value) {
    constexpr LONG edges[] = {
        0, WS_EX_CLIENTEDGE, WS_EX_DLGMODALFRAME, WS_EX_STATICEDGE, WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME, 0};
    const int border = std::clamp(value, 0, 5);
    auto ex = GetWindowLongW(window, GWL_EXSTYLE) & ~(WS_EX_CLIENTEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE);
    auto style = GetWindowLongW(window, GWL_STYLE) & ~WS_BORDER;
    SetWindowLongW(window, GWL_EXSTYLE, ex | edges[border]);
    SetWindowLongW(window, GWL_STYLE, style | (border == 5 ? WS_BORDER : 0));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

void update_font(HWND window, HFONT &font, const edk::bytes &data) {
    HFONT next{};
    if (data.size() == sizeof(LOGFONTA)) {
        LOGFONTA stored{};
        std::memcpy(&stored, data.data(), sizeof(stored));
        if (stored.lfHeight != 0 || stored.lfWidth != 0 || stored.lfWeight != 0 || stored.lfFaceName[0] != '\0') {
            LOGFONTW lf{};
            lf.lfHeight = stored.lfHeight;
            lf.lfWidth = stored.lfWidth;
            lf.lfEscapement = stored.lfEscapement;
            lf.lfOrientation = stored.lfOrientation;
            lf.lfWeight = stored.lfWeight;
            lf.lfItalic = stored.lfItalic;
            lf.lfUnderline = stored.lfUnderline;
            lf.lfStrikeOut = stored.lfStrikeOut;
            lf.lfCharSet = DEFAULT_CHARSET;
            lf.lfQuality = PROOF_QUALITY;
            auto name = edk::os::u8_to_os_string({stored.lfFaceName, strnlen(stored.lfFaceName, LF_FACESIZE)});
            wcsncpy_s(lf.lfFaceName, name.c_str(), _TRUNCATE);
            next = CreateFontIndirectW(&lf);
        }
    }
    SendMessageW(window, WM_SETFONT, reinterpret_cast<WPARAM>(next ? next : GetStockObject(DEFAULT_GUI_FONT)),
                 TRUE);
    if (auto old = std::exchange(font, next))
        DeleteObject(old);
}

} // namespace iext3
