#include "controls.hpp"
#include <olectl.h>
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "msimg32")
namespace iext3 {
namespace {
COLORREF fallback(int value, COLORREF base) {
    return value == -16777216 ? base : value;
}
void fill(HDC dc, RECT rc, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rc, (HBRUSH)GetStockObject(DC_BRUSH));
}
void gradient(HDC dc, RECT rc, COLORREF from, COLORREF to) {
    auto vertex = [](LONG x, LONG y, COLORREF c) {
        return TRIVERTEX{x, y, COLOR16(GetRValue(c) << 8), COLOR16(GetGValue(c) << 8), COLOR16(GetBValue(c) << 8),
                         0};
    };
    TRIVERTEX vertices[] = {vertex(rc.left, rc.top, from), vertex(rc.right, rc.bottom, to)};
    GRADIENT_RECT region{0, 1};
    GradientFill(dc, vertices, 2, &region, 1, GRADIENT_FILL_RECT_V);
}
} // namespace
struct PagePicture {
    IPicture *image{};
    ~PagePicture() {
        if (image)
            image->Release();
    }
    explicit PagePicture(edk::bytes_view bytes) {
        if (!bytes.empty())
            if (auto s = SHCreateMemStream(bytes.data(), UINT(bytes.size()))) {
                OleLoadPicture(s, LONG(bytes.size()), FALSE, __uuidof(IPicture), (void **)&image);
                s->Release();
            }
    }
    void draw(HDC dc, RECT r) {
        if (!image)
            return;
        OLE_XSIZE_HIMETRIC w{};
        OLE_YSIZE_HIMETRIC h{};
        image->get_Width(&w);
        image->get_Height(&h);
        image->Render(dc, r.left, r.top, r.right - r.left, r.bottom - r.top, 0, h, w, -h, nullptr);
    }
};
void Tabs::load_picture() {
    picture = std::make_shared<PagePicture>(blob(PageBackImage));
}
void Tabs::paint_page(HDC dc) {
    auto r = page_rect();
    if (IsRectEmpty(&r))
        return;
    fill(dc, r, fallback(num(num(HideMe) ? BackColor : PageBackColor), GetSysColor(COLOR_BTNFACE)));
    if (picture && !num(HideMe))
        picture->draw(dc, r);
}
void Tabs::draw_tab(DRAWITEMSTRUCT &item) {
    auto i = at(visible, int(item.itemID));
    if (!i)
        return;
    auto &p = pages[*i];
    auto dc = item.hDC;
    auto r = item.rcItem;
    int state = *i == num(PageIndex) ? 2 : *i == hover ? 1 : 0;
    COLORREF basic = GetSysColor(state ? COLOR_WINDOW : COLOR_BTNFACE);
    constexpr COLORREF themes[] = {0, RGB(226, 237, 253), RGB(223, 232, 200), RGB(228, 225, 235)};
    if (num(UIStyle) > 0 && num(UIStyle) < 4)
        basic = themes[num(UIStyle)];
    auto background = fallback(p.colors[state], fallback(num(NormalTabBackColor + state), basic));
    int saved = SaveDC(dc);
    if (num(TabStyle) && !num(UIStyle)) {
        POINT shape[] = {{r.left, r.bottom}, {r.left + 4, r.top}, {r.right - 4, r.top}, {r.right, r.bottom}};
        auto region = CreatePolygonRgn(shape, 4, WINDING);
        ExtSelectClipRgn(dc, region, RGN_AND);
        DeleteObject(region);
    }
    if (num(GradientTabBackColor) || num(UIStyle))
        gradient(dc, r, num(UseUserGradientColors) ? num(NormalGradientColor + state) : RGB(255, 255, 255),
                 background);
    else
        fill(dc, r, background);
    int bg = p.images[state] < 0 ? p.images[0] : p.images[state];
    if (bg >= 0 && tab_backgrounds.handle)
        ImageList_DrawEx(tab_backgrounds.handle, bg, dc, r.left, r.top, r.right - r.left, r.bottom - r.top,
                         CLR_NONE, CLR_NONE, ILD_NORMAL);
    SetDCPenColor(dc, fallback(num(BorderLineColor), GetSysColor(COLOR_3DSHADOW)));
    SelectObject(dc, GetStockObject(DC_PEN));
    MoveToEx(dc, r.left, r.bottom - 1, nullptr);
    LineTo(dc, r.left, r.top);
    LineTo(dc, r.right - 1, r.top);
    LineTo(dc, r.right - 1, r.bottom);
    int icon = p.icons[state] >= 0 ? p.icons[state] : p.icons[0];
    r.left += 4;
    if (icon >= 0 && icons.handle) {
        auto sz = icons.size();
        icons.draw(dc, icon, r.left, (r.top + r.bottom - sz.cy) / 2);
        r.left += sz.cx + 3;
    }
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, p.enabled ? fallback(num(NormalCaptionColor + state), GetSysColor(COLOR_BTNTEXT))
                               : GetSysColor(COLOR_GRAYTEXT));
    auto label = edk::os::to_wide(p.text);
    SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
    DrawTextW(dc, label.c_str(), -1, &r,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
                  (num(CaptionAlign) ? DT_LEFT : DT_CENTER));
    RestoreDC(dc, saved);
}
} // namespace iext3