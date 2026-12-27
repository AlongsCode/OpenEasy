#include "bars.hpp"
#include "../components.hpp"

namespace iext::units {
namespace {
COLORREF resolve_background(int value) {
    return static_cast<DWORD>(value) == CLR_DEFAULT ? GetSysColor(COLOR_BTNFACE) : static_cast<COLORREF>(value);
}
} // namespace

Toolbar::Toolbar()
    : Unit({int(CLR_DEFAULT), 0, 1, 1, 0, 1, 0, edk::bytes{}, edk::bytes{}, edk::bytes{}, edk::bytes{},
            edk::bytes{}}) {}
Toolbar::~Toolbar() {
    for (auto list : images)
        if (list) ImageList_Destroy(list);
}
DWORD Toolbar::style() {
    return WS_CLIPSIBLINGS | TBSTYLE_TOOLTIPS | TBSTYLE_TRANSPARENT | TBSTYLE_CUSTOMERASE |
           (num(Flat) ? TBSTYLE_FLAT : 0) | (num(Divider) ? 0 : CCS_NODIVIDER) |
           (num(List) ? TBSTYLE_LIST : 0) | (num(Wrap) ? TBSTYLE_WRAPABLE : 0) |
           (num(Position) == 2   ? CCS_NOPARENTALIGN | CCS_NORESIZE
            : num(Position) == 1 ? CCS_BOTTOM
                                 : CCS_TOP);
}
void Toolbar::archive(edk::archive_reader* in, edk::archive_writer* out) {
    version_one(in, out);
    fields(in, out, {Background, Position, Flat, Divider, List, Wrap, Indent, Font, Images, Hot, Disabled, Buttons});
}
void Toolbar::sync() {
    for (int i = 0; valid(i); ++i) {
        auto state = SendMessageW(window, TB_GETSTATE, i + 1, 0);
        if (state >= 0) buttons[i].state = static_cast<BYTE>(state & ~TBSTATE_WRAP);
    }
}
void Toolbar::snapshot(int p) {
    if (p < 0 || p == Buttons) {
        sync();
        blob(Buttons) = write_entries(buttons);
    }
}
void Toolbar::convert(abi::pfn_cnv_t fn, intptr_t arg) {
    convert_font(blob(Font), fn, arg);
    buttons = read_entries<Button>(blob(Buttons));
    for (auto& b : buttons) {
        convert_string(b.text, fn, arg);
        convert_string(b.tip, fn, arg);
    }
    blob(Buttons) = write_entries(buttons);
}
void Toolbar::render() {
    for (auto count = SendMessageW(window, TB_BUTTONCOUNT, 0, 0); count > 0; --count)
        SendMessageW(window, TB_DELETEBUTTON, count - 1, 0);
    for (int i = 0; valid(i); ++i) {
        auto& b = buttons[i];
        const bool sep = (b.style & BTNS_SEP) != 0;
        auto text = sep ? std::wstring{} : edk::os::to_wide(b.text);
        TBBUTTON button{};
        button.iBitmap = sep ? (b.image > 0 ? b.image : 0) : b.image;
        button.idCommand = i + 1;
        button.fsState = static_cast<BYTE>(b.state & ~TBSTATE_WRAP);
        button.fsStyle = b.style;
        button.iString = text.empty() ? -1 : reinterpret_cast<INT_PTR>(text.c_str());
        SendMessageW(window, TB_INSERTBUTTONW, i, reinterpret_cast<LPARAM>(&button));
    }
    if (num(Position) != 2) SendMessageW(window, TB_AUTOSIZE, 0, 0);
    InvalidateRect(window, nullptr, TRUE);
}
void Toolbar::apply(int p) {
    if (p < 0) {
        SendMessageW(window, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
        SendMessageW(window, TB_SETUNICODEFORMAT, TRUE, 0);
        SendMessageW(window, TB_SETEXTENDEDSTYLE, TBSTYLE_EX_DRAWDDARROWS, TBSTYLE_EX_DRAWDDARROWS);
    }
    if (p < 0 || p == Font) set_font(Font);
    if (p < 0 || p == Indent) SendMessageW(window, TB_SETINDENT, num(Indent), 0);
    constexpr UINT set_images[] = {TB_SETIMAGELIST, TB_SETHOTIMAGELIST, TB_SETDISABLEDIMAGELIST};
    for (int i = 0; i < 3; ++i)
        if (p < 0 || p == Images + i) {
            auto list = load_images(blob(Images + i));
            SendMessageW(window, set_images[i], 0, reinterpret_cast<LPARAM>(list));
            if (auto old = std::exchange(images[i], list)) ImageList_Destroy(old);
        }
    if (p < 0 || p == Buttons) {
        buttons = read_entries<Button>(blob(Buttons));
        render();
    }
    if (p >= Position && p <= Wrap) {
        restyle(TBSTYLE_FLAT | CCS_NODIVIDER | TBSTYLE_LIST | TBSTYLE_WRAPABLE | CCS_BOTTOM | CCS_NOPARENTALIGN |
                CCS_NORESIZE);
        if (num(Position) != 2) SendMessageW(window, TB_AUTOSIZE, 0, 0);
    }
    InvalidateRect(window, nullptr, TRUE);
}
Reply Toolbar::message(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ERASEBKGND) {
        RECT r{};
        GetClientRect(window, &r);
        HDC dc = reinterpret_cast<HDC>(wp);
        SetDCBrushColor(dc, resolve_background(num(Background)));
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        return TRUE;
    }
    if (msg == WM_NOTIFY && lp) {
        auto& hdr = *reinterpret_cast<NMHDR*>(lp);
        if (hdr.code == TTN_GETDISPINFOW && valid(static_cast<int>(hdr.idFrom) - 1)) {
            tip = edk::os::to_wide(buttons[hdr.idFrom - 1].tip);
            reinterpret_cast<NMTTDISPINFOW*>(lp)->lpszText = tip.data();
            return 0;
        }
    }
    return {};
}
bool Toolbar::reparent(HWND parent) {
    SendMessageW(window, TB_SETPARENT, reinterpret_cast<WPARAM>(parent), 0);
    return true;
}
Reply Toolbar::parent(UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SIZE && num(Position) != 2) SendMessageW(window, TB_AUTOSIZE, 0, 0);
    if (msg == WM_COMMAND && valid(LOWORD(wp) - 1)) {
        fire(0, {LOWORD(wp) - 1});
        return 0;
    }
    if (msg == WM_NOTIFY) {
        auto& hdr = *reinterpret_cast<NMHDR*>(lp);
        if (hdr.code == NM_CUSTOMDRAW) {
            auto& cd = *reinterpret_cast<NMCUSTOMDRAW*>(lp);
            if (cd.dwDrawStage == CDDS_PREERASE) {
                SetDCBrushColor(cd.hdc, resolve_background(num(Background)));
                FillRect(cd.hdc, &cd.rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
                return CDRF_SKIPDEFAULT;
            }
        }
        if (hdr.code == TBN_DROPDOWN) {
            int i = reinterpret_cast<NMTOOLBARW*>(lp)->iItem - 1;
            if (valid(i)) {
                RECT r{};
                SendMessageW(window, TB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&r));
                POINT pt{r.left, r.bottom};
                ClientToScreen(window, &pt);
                fire(1, {i, pt.x, pt.y});
            }
            return TBDDRET_DEFAULT;
        }
        if (hdr.code == TBN_GETINFOTIPW) {
            auto& info = *reinterpret_cast<NMTBGETINFOTIPW*>(lp);
            if (valid(info.iItem - 1) && info.pszText && info.cchTextMax > 0)
                wcsncpy_s(info.pszText, info.cchTextMax, edk::os::to_wide(buttons[info.iItem - 1].tip).c_str(),
                          _TRUNCATE);
            return 0;
        }
    }
    return {};
}
} // namespace iext::units

abi::hunit_t EDK_WINAPI support_components::ToolBar::iext_ToolBar_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, unsigned id, abi::handle_t, int x, int y,
    int width, int height, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    using namespace iext::units;
    return create(make<Toolbar>, data, size, style, static_cast<HWND>(parent), id, x, y, width, height, form, unit,
                  design);
}
extern "C" abi::pfn_interface_t EDK_WINAPI iext_GetInterface_ToolBar(abi::InterfaceId id) {
    using namespace iext::units;
    return interface_for(id, &support_components::ToolBar::iext_ToolBar_CreateUnit,
                         reinterpret_cast<abi::pfn_interface_t>(&convert_for<Toolbar>));
}
