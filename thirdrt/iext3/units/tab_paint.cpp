#include "controls.hpp"
#include <algorithm>
#include <olectl.h>
#include <vector>
#pragma comment(lib, "oleaut32")
#pragma comment(lib, "msimg32")
namespace iext3 {
namespace {
struct XpPalette {
    COLORREF border;
    COLORREF pane_bg;
    COLORREF tab_top;
    COLORREF tab_bottom;
    COLORREF hover_top;
    COLORREF hover_bottom;
    COLORREF accent_outer;
    COLORREF accent_corner;
    COLORREF accent_inner;
};

constexpr XpPalette kXpPalettes[] = {
    // 1: 蓝色XP风格 (XP Luna Blue)
    {
        RGB(145, 167, 180),
        RGB(252, 252, 254),
        RGB(252, 252, 252),
        RGB(234, 234, 228),
        RGB(255, 255, 255),
        RGB(244, 244, 238),
        RGB(230, 139, 44),
        RGB(237, 173, 107),
        RGB(255, 200, 60),
    },
    // 2: 绿色XP风格 (XP Homestead / Olive Green)
    {
        RGB(164, 185, 127),
        RGB(250, 250, 246),
        RGB(252, 252, 249),
        RGB(232, 232, 217),
        RGB(255, 255, 252),
        RGB(242, 242, 230),
        RGB(207, 114, 37),
        RGB(224, 155, 95),
        RGB(246, 179, 82),
    },
    // 3: 银色XP风格 (XP Metallic / Silver)
    {
        RGB(145, 155, 156),
        RGB(252, 252, 254),
        RGB(254, 254, 255),
        RGB(214, 215, 224),
        RGB(255, 255, 255),
        RGB(230, 231, 239),
        RGB(230, 139, 44),
        RGB(237, 173, 107),
        RGB(255, 200, 60),
    },
};

const XpPalette *xp_palette(int ui_style) {
    if (ui_style >= 1 && ui_style <= 3)
        return &kXpPalettes[ui_style - 1];
    return nullptr;
}

bool has_color(int value) {
    return value >= 0 && (static_cast<DWORD>(value) & 0xFF000000u) == 0;
}

COLORREF fallback(int value, COLORREF base) {
    return has_color(value) ? static_cast<COLORREF>(value) : base;
}

int page_custom_color(const Page &p, int state) {
    if (has_color(p.colors[state]))
        return p.colors[state];
    if (state != 0 && has_color(p.colors[0]))
        return p.colors[0];
    return -1;
}

void fill(HDC dc, RECT rc, COLORREF color) {
    if (rc.right <= rc.left || rc.bottom <= rc.top)
        return;
    SetDCBrushColor(dc, color);
    FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void fill_rect(HDC dc, LONG l, LONG t, LONG r, LONG b, COLORREF color) {
    fill(dc, RECT{l, t, r, b}, color);
}

void frame_rect(HDC dc, RECT rc, COLORREF color) {
    if (rc.right <= rc.left || rc.bottom <= rc.top)
        return;
    SetDCBrushColor(dc, color);
    FrameRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void gradient(HDC dc, RECT rc, COLORREF from, COLORREF to, bool horizontal = false) {
    if (rc.right <= rc.left || rc.bottom <= rc.top)
        return;
    auto vertex = [](LONG x, LONG y, COLORREF c) {
        return TRIVERTEX{x, y, COLOR16(GetRValue(c) << 8), COLOR16(GetGValue(c) << 8), COLOR16(GetBValue(c) << 8), 0};
    };
    TRIVERTEX vertices[] = {vertex(rc.left, rc.top, from), vertex(rc.right, rc.bottom, to)};
    GRADIENT_RECT region{0, 1};
    GradientFill(dc, vertices, 2, &region, 1, horizontal ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
}

void draw_xp_tab_surface(HDC dc, RECT rc, int dir, bool is_sel, bool is_hot, const XpPalette &xp,
                         COLORREF border_color, int custom_bg, HIMAGELIST bg_list, int bg_img) {
    const LONG L = rc.left, T = rc.top, R = rc.right, B = rc.bottom;
    if (R - L < 4 || B - T < 4)
        return;
    const bool has_img = (bg_img >= 0 && bg_list != nullptr);
    const bool show_accent = !has_img && (is_sel || is_hot);

    auto draw_fill = [&](RECT body, bool horizontal, bool reverse_grad) {
        if (body.right <= body.left || body.bottom <= body.top)
            return;
        if (has_color(custom_bg)) {
            if (is_sel) {
                fill(dc, body, static_cast<COLORREF>(custom_bg));
            } else {
                COLORREF c0 = RGB(255, 255, 255);
                COLORREF c1 = static_cast<COLORREF>(custom_bg);
                gradient(dc, body, reverse_grad ? c1 : c0, reverse_grad ? c0 : c1, horizontal);
            }
        } else if (is_sel) {
            fill(dc, body, xp.pane_bg);
        } else {
            COLORREF c0 = is_hot ? xp.hover_top : xp.tab_top;
            COLORREF c1 = is_hot ? xp.hover_bottom : xp.tab_bottom;
            gradient(dc, body, reverse_grad ? c1 : c0, reverse_grad ? c0 : c1, horizontal);
        }
    };

    if (dir == 0) { // Top
        if (has_img) {
            RECT inner{L + 1, T + 1, R - 1, B};
            ImageList_DrawEx(bg_list, bg_img, dc, inner.left, inner.top, inner.right - inner.left,
                             inner.bottom - inner.top, CLR_NONE, CLR_NONE, ILD_NORMAL);
            fill_rect(dc, L + 1, T, R - 1, T + 1, border_color);
            SetPixelV(dc, L + 1, T + 1, border_color);
            SetPixelV(dc, R - 2, T + 1, border_color);
            fill_rect(dc, L, T + 1, L + 1, B, border_color);
            fill_rect(dc, R - 1, T + 1, R, B, border_color);
        } else if (show_accent) {
            SetPixelV(dc, L + 1, T, xp.accent_corner);
            fill_rect(dc, L + 2, T, R - 2, T + 1, xp.accent_outer);
            SetPixelV(dc, R - 2, T, xp.accent_corner);
            LONG accent_end = std::min(B, T + 3);
            fill_rect(dc, L + 1, T + 1, R - 1, accent_end, xp.accent_inner);
            draw_fill(RECT{L + 1, accent_end, R - 1, B}, false, false);
            fill_rect(dc, L, T + 1, L + 1, B, border_color);
            fill_rect(dc, R - 1, T + 1, R, B, border_color);
        } else {
            draw_fill(RECT{L + 1, T + 1, R - 1, B}, false, false);
            fill_rect(dc, L + 1, T, R - 1, T + 1, border_color);
            SetPixelV(dc, L + 1, T + 1, border_color);
            SetPixelV(dc, R - 2, T + 1, border_color);
            fill_rect(dc, L, T + 1, L + 1, B, border_color);
            fill_rect(dc, R - 1, T + 1, R, B, border_color);
        }
    } else if (dir == 1) { // Bottom
        if (has_img) {
            RECT inner{L + 1, T, R - 1, B - 1};
            ImageList_DrawEx(bg_list, bg_img, dc, inner.left, inner.top, inner.right - inner.left,
                             inner.bottom - inner.top, CLR_NONE, CLR_NONE, ILD_NORMAL);
            fill_rect(dc, L + 1, B - 1, R - 1, B, border_color);
            SetPixelV(dc, L + 1, B - 2, border_color);
            SetPixelV(dc, R - 2, B - 2, border_color);
            fill_rect(dc, L, T, L + 1, B - 1, border_color);
            fill_rect(dc, R - 1, T, R, B - 1, border_color);
        } else if (show_accent) {
            SetPixelV(dc, L + 1, B - 1, xp.accent_corner);
            fill_rect(dc, L + 2, B - 1, R - 2, B, xp.accent_outer);
            SetPixelV(dc, R - 2, B - 1, xp.accent_corner);
            LONG accent_top = std::max(T, B - 3);
            fill_rect(dc, L + 1, accent_top, R - 1, B - 1, xp.accent_inner);
            draw_fill(RECT{L + 1, T, R - 1, accent_top}, false, true);
            fill_rect(dc, L, T, L + 1, B - 1, border_color);
            fill_rect(dc, R - 1, T, R, B - 1, border_color);
        } else {
            draw_fill(RECT{L + 1, T, R - 1, B - 1}, false, true);
            fill_rect(dc, L + 1, B - 1, R - 1, B, border_color);
            SetPixelV(dc, L + 1, B - 2, border_color);
            SetPixelV(dc, R - 2, B - 2, border_color);
            fill_rect(dc, L, T, L + 1, B - 1, border_color);
            fill_rect(dc, R - 1, T, R, B - 1, border_color);
        }
    } else if (dir == 2) { // Left
        if (has_img) {
            RECT inner{L + 1, T + 1, R, B - 1};
            ImageList_DrawEx(bg_list, bg_img, dc, inner.left, inner.top, inner.right - inner.left,
                             inner.bottom - inner.top, CLR_NONE, CLR_NONE, ILD_NORMAL);
            fill_rect(dc, L, T + 1, L + 1, B - 1, border_color);
            SetPixelV(dc, L + 1, T + 1, border_color);
            SetPixelV(dc, L + 1, B - 2, border_color);
            fill_rect(dc, L + 1, T, R, T + 1, border_color);
            fill_rect(dc, L + 1, B - 1, R, B, border_color);
        } else if (show_accent) {
            SetPixelV(dc, L, T + 1, xp.accent_corner);
            fill_rect(dc, L, T + 2, L + 1, B - 2, xp.accent_outer);
            SetPixelV(dc, L, B - 2, xp.accent_corner);
            LONG accent_end = std::min(R, L + 3);
            fill_rect(dc, L + 1, T + 1, accent_end, B - 1, xp.accent_inner);
            draw_fill(RECT{accent_end, T + 1, R, B - 1}, true, false);
            fill_rect(dc, L + 1, T, R, T + 1, border_color);
            fill_rect(dc, L + 1, B - 1, R, B, border_color);
        } else {
            draw_fill(RECT{L + 1, T + 1, R, B - 1}, true, false);
            fill_rect(dc, L, T + 1, L + 1, B - 1, border_color);
            SetPixelV(dc, L + 1, T + 1, border_color);
            SetPixelV(dc, L + 1, B - 2, border_color);
            fill_rect(dc, L + 1, T, R, T + 1, border_color);
            fill_rect(dc, L + 1, B - 1, R, B, border_color);
        }
    } else { // Right
        if (has_img) {
            RECT inner{L, T + 1, R - 1, B - 1};
            ImageList_DrawEx(bg_list, bg_img, dc, inner.left, inner.top, inner.right - inner.left,
                             inner.bottom - inner.top, CLR_NONE, CLR_NONE, ILD_NORMAL);
            fill_rect(dc, R - 1, T + 1, R, B - 1, border_color);
            SetPixelV(dc, R - 2, T + 1, border_color);
            SetPixelV(dc, R - 2, B - 2, border_color);
            fill_rect(dc, L, T, R - 1, T + 1, border_color);
            fill_rect(dc, L, B - 1, R - 1, B, border_color);
        } else if (show_accent) {
            SetPixelV(dc, R - 1, T + 1, xp.accent_corner);
            fill_rect(dc, R - 1, T + 2, R, B - 2, xp.accent_outer);
            SetPixelV(dc, R - 1, B - 2, xp.accent_corner);
            LONG accent_left = std::max(L, R - 3);
            fill_rect(dc, accent_left, T + 1, R - 1, B - 1, xp.accent_inner);
            draw_fill(RECT{L, T + 1, accent_left, B - 1}, true, true);
            fill_rect(dc, L, T, R - 1, T + 1, border_color);
            fill_rect(dc, L, B - 1, R - 1, B, border_color);
        } else {
            draw_fill(RECT{L, T + 1, R - 1, B - 1}, true, true);
            fill_rect(dc, R - 1, T + 1, R, B - 1, border_color);
            SetPixelV(dc, R - 2, T + 1, border_color);
            SetPixelV(dc, R - 2, B - 2, border_color);
            fill_rect(dc, L, T, R - 1, T + 1, border_color);
            fill_rect(dc, L, B - 1, R - 1, B, border_color);
        }
    }
}

void draw_custom_tab_surface(HDC dc, RECT rc, int dir, bool trapezoid, bool use_gradient, COLORREF grad_start,
                             COLORREF bg_color, COLORREF border_color, HIMAGELIST bg_list, int bg_img) {
    const LONG L = rc.left, T = rc.top, R = rc.right, B = rc.bottom;
    if (R - L < 3 || B - T < 3)
        return;
    const bool is_vert = (dir >= 2);
    const LONG slant =
        trapezoid ? std::clamp<LONG>((is_vert ? (R - L) : (B - T)) / 4, 3, std::max<LONG>(3, (is_vert ? (B - T) : (R - L)) / 3))
                  : 0;

    POINT poly[4]{};
    if (trapezoid) {
        if (dir == 0) {
            poly[0] = {L, B};
            poly[1] = {L + slant, T};
            poly[2] = {R - 1 - slant, T};
            poly[3] = {R - 1, B};
        } else if (dir == 1) {
            poly[0] = {L, T};
            poly[1] = {L + slant, B - 1};
            poly[2] = {R - 1 - slant, B - 1};
            poly[3] = {R - 1, T};
        } else if (dir == 2) {
            poly[0] = {R, T};
            poly[1] = {L, T + slant};
            poly[2] = {L, B - 1 - slant};
            poly[3] = {R, B - 1};
        } else {
            poly[0] = {L, T};
            poly[1] = {R - 1, T + slant};
            poly[2] = {R - 1, B - 1 - slant};
            poly[3] = {L, B - 1};
        }
    }

    int saved = SaveDC(dc);
    if (trapezoid) {
        POINT dev_poly[4] = {poly[0], poly[1], poly[2], poly[3]};
        LPtoDP(dc, dev_poly, 4);
        if (HRGN rgn = CreatePolygonRgn(dev_poly, 4, WINDING)) {
            ExtSelectClipRgn(dc, rgn, RGN_AND);
            DeleteObject(rgn);
        }
    }

    if (bg_img >= 0 && bg_list) {
        ImageList_DrawEx(bg_list, bg_img, dc, L, T, R - L, B - T, CLR_NONE, CLR_NONE, ILD_NORMAL);
    } else if (use_gradient) {
        const bool rev = (dir == 1 || dir == 3);
        gradient(dc, rc, rev ? bg_color : grad_start, rev ? grad_start : bg_color, is_vert);
    } else {
        fill(dc, rc, bg_color);
    }
    if (saved)
        RestoreDC(dc, saved);

    if (trapezoid) {
        SetDCPenColor(dc, border_color);
        SelectObject(dc, GetStockObject(DC_PEN));
        Polyline(dc, poly, 4);
    } else if (dir == 0) {
        fill_rect(dc, L, T, R, T + 1, border_color);
        fill_rect(dc, L, T, L + 1, B, border_color);
        fill_rect(dc, R - 1, T, R, B, border_color);
    } else if (dir == 1) {
        fill_rect(dc, L, B - 1, R, B, border_color);
        fill_rect(dc, L, T, L + 1, B, border_color);
        fill_rect(dc, R - 1, T, R, B, border_color);
    } else if (dir == 2) {
        fill_rect(dc, L, T, L + 1, B, border_color);
        fill_rect(dc, L, T, R, T + 1, border_color);
        fill_rect(dc, L, B - 1, R, B, border_color);
    } else {
        fill_rect(dc, R - 1, T, R, B, border_color);
        fill_rect(dc, L, T, R, T + 1, border_color);
        fill_rect(dc, L, B - 1, R, B, border_color);
    }
}

void draw_vertical_stacked_text(HDC dc, const std::wstring &label, RECT content) {
    if (label.empty() || content.right <= content.left || content.bottom <= content.top)
        return;
    std::vector<std::wstring> glyphs;
    for (size_t i = 0; i < label.size();) {
        size_t len = (i + 1 < label.size() && label[i] >= 0xD800 && label[i] <= 0xDBFF && label[i + 1] >= 0xDC00 &&
                      label[i + 1] <= 0xDFFF)
                         ? 2
                         : 1;
        glyphs.emplace_back(label.substr(i, len));
        i += len;
    }
    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    const LONG step = std::max<LONG>(1, tm.tmHeight);
    const LONG total_h = step * LONG(glyphs.size());
    LONG y = content.top + std::max<LONG>(0, (content.bottom - content.top - total_h) / 2);
    for (const auto &g : glyphs) {
        if (y >= content.bottom)
            break;
        RECT cell{content.left, y, content.right, std::min(content.bottom, y + step)};
        DrawTextW(dc, g.c_str(), int(g.size()), &cell, DT_SINGLELINE | DT_CENTER | DT_VCENTER | DT_NOPREFIX);
        y += step;
    }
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
        if (!image || r.right <= r.left || r.bottom <= r.top)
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
    RECT client{};
    GetClientRect(window, &client);
    paint_control(dc, client);
}

void Tabs::draw_tab(DRAWITEMSTRUCT &) {}

void Tabs::paint_control(HDC dc, const RECT &client) {
    if (!dc || client.right <= client.left || client.bottom <= client.top)
        return;

    const COLORREF strip_bg = fallback(num(BackColor), GetSysColor(COLOR_BTNFACE));
    fill(dc, client, strip_bg);
    if (num(HideMe))
        return;

    const int ui_style = num(UIStyle);
    const XpPalette *xp = xp_palette(ui_style);
    const COLORREF border_color =
        fallback(num(BorderLineColor), xp ? xp->border : GetSysColor(COLOR_3DSHADOW));
    const COLORREF pane_bg =
        xp ? xp->pane_bg : fallback(num(PageBackColor), GetSysColor(COLOR_BTNFACE));
    const int dir = std::clamp(num(TabDirection), 0, 3);

    struct TabEntry {
        int vis_idx;
        int page_idx;
        RECT base_rc;
        bool selected;
    };

    std::vector<TabEntry> items;
    RECT tabs_union{};
    bool has_tabs = false;
    if (!num(HideTabs) && !visible.empty()) {
        items.reserve(visible.size());
        for (int vi = 0; vi < int(visible.size()); ++vi) {
            RECT r{};
            if (!TabCtrl_GetItemRect(window, vi, &r) || IsRectEmpty(&r))
                continue;
            const int pi = visible[vi];
            items.push_back({vi, pi, r, pi == num(PageIndex)});
            if (!has_tabs) {
                tabs_union = r;
                has_tabs = true;
            } else {
                UnionRect(&tabs_union, &tabs_union, &r);
            }
        }
    }

    RECT pane_rc = client;
    if (has_tabs) {
        if (dir == 0)
            pane_rc.top = std::clamp<LONG>(tabs_union.bottom, client.top, client.bottom);
        else if (dir == 1)
            pane_rc.bottom = std::clamp<LONG>(tabs_union.top, client.top, client.bottom);
        else if (dir == 2)
            pane_rc.left = std::clamp<LONG>(tabs_union.right, client.left, client.right);
        else
            pane_rc.right = std::clamp<LONG>(tabs_union.left, client.left, client.right);
    }

    if (pane_rc.right > pane_rc.left && pane_rc.bottom > pane_rc.top) {
        RECT pane_inner{pane_rc.left + 1, pane_rc.top + 1, pane_rc.right - 1, pane_rc.bottom - 1};
        fill(dc, pane_inner, pane_bg);
        if (picture)
            picture->draw(dc, pane_inner);
        frame_rect(dc, pane_rc, border_color);
    }

    if (items.empty())
        return;

    int saved_tabs = SaveDC(dc);
    if (HWND updown = FindWindowExW(window, nullptr, UPDOWN_CLASSW, nullptr); updown && IsWindowVisible(updown)) {
        RECT ud{};
        if (GetWindowRect(updown, &ud)) {
            MapWindowPoints(HWND_DESKTOP, window, reinterpret_cast<LPPOINT>(&ud), 2);
            ExcludeClipRect(dc, ud.left, ud.top, ud.right, ud.bottom);
        }
    }

    // Draw back rows before front row, and draw selected tab last so it overlaps adjacent tabs and pane border cleanly.
    std::stable_sort(items.begin(), items.end(), [&](const TabEntry &a, const TabEntry &b) {
        if (a.selected != b.selected)
            return !a.selected;
        if (dir == 0)
            return a.base_rc.top < b.base_rc.top;
        if (dir == 1)
            return a.base_rc.bottom > b.base_rc.bottom;
        if (dir == 2)
            return a.base_rc.left < b.base_rc.left;
        return a.base_rc.right > b.base_rc.right;
    });

    HFONT use_font = font ? font : static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);

    for (const auto &entry : items) {
        const auto &p = pages[entry.page_idx];
        const bool is_sel = entry.selected;
        const bool is_hot = (entry.page_idx == hover) && (!is_sel || !num(NotHoverSelTab));
        const int visual_state = is_sel ? 2 : is_hot ? 1 : 0;
        const int content_state = (is_sel && is_hot) ? 1 : visual_state;

        RECT rc = entry.base_rc;
        if (is_sel) {
            if (dir == 0) {
                rc.left = std::max(client.left, rc.left - 2);
                rc.right = std::min(client.right, rc.right + 2);
                rc.top = std::max(client.top, rc.top - 2);
                rc.bottom = std::min(client.bottom, pane_rc.top + 1);
            } else if (dir == 1) {
                rc.left = std::max(client.left, rc.left - 2);
                rc.right = std::min(client.right, rc.right + 2);
                rc.top = std::max(client.top, pane_rc.bottom - 1);
                rc.bottom = std::min(client.bottom, rc.bottom + 2);
            } else if (dir == 2) {
                rc.top = std::max(client.top, rc.top - 2);
                rc.bottom = std::min(client.bottom, rc.bottom + 2);
                rc.left = std::max(client.left, rc.left - 2);
                rc.right = std::min(client.right, pane_rc.left + 1);
            } else {
                rc.top = std::max(client.top, rc.top - 2);
                rc.bottom = std::min(client.bottom, rc.bottom + 2);
                rc.left = std::max(client.left, pane_rc.right - 1);
                rc.right = std::min(client.right, rc.right + 2);
            }
        } else {
            if (dir == 0 && rc.bottom >= pane_rc.top - 1)
                rc.bottom = pane_rc.top;
            else if (dir == 1 && rc.top <= pane_rc.bottom + 1)
                rc.top = pane_rc.bottom;
            else if (dir == 2 && rc.right >= pane_rc.left - 1)
                rc.right = pane_rc.left;
            else if (dir == 3 && rc.left <= pane_rc.right + 1)
                rc.left = pane_rc.right;
        }

        if (rc.right <= rc.left || rc.bottom <= rc.top)
            continue;

        const int bg_img = p.images[content_state] >= 0 ? p.images[content_state] : p.images[0];
        const int custom_bg = page_custom_color(p, content_state);

        if (xp) {
            draw_xp_tab_surface(dc, rc, dir, is_sel, is_hot, *xp, border_color, custom_bg, tab_backgrounds.handle,
                                bg_img);
        } else {
            const COLORREF basic = GetSysColor(is_sel ? COLOR_WINDOW : COLOR_BTNFACE);
            const COLORREF tab_bg = fallback(custom_bg, fallback(num(NormalTabBackColor + content_state), basic));
            const COLORREF grad_start =
                num(UseUserGradientColors) ? fallback(num(NormalGradientColor + content_state), RGB(255, 255, 255))
                                           : RGB(255, 255, 255);
            draw_custom_tab_surface(dc, rc, dir, num(TabStyle) != 0, num(GradientTabBackColor) != 0, grad_start, tab_bg,
                                    border_color, tab_backgrounds.handle, bg_img);
        }

        const int icon = p.icons[content_state] >= 0 ? p.icons[content_state] : p.icons[0];
        const bool has_icon = (icon >= 0 && icons.handle != nullptr);
        const SIZE icon_sz = has_icon ? icons.size() : SIZE{};
        const auto label = edk::os::u8_to_os_string(p.text);
        const COLORREF text_color =
            p.enabled ? fallback(num(NormalCaptionColor + content_state), GetSysColor(COLOR_BTNTEXT))
                      : GetSysColor(COLOR_GRAYTEXT);
        SetTextColor(dc, text_color);

        int saved_item = SaveDC(dc);
        if (dir < 2) {
            RECT content = rc;
            const LONG pad_x = (!xp && num(TabStyle)) ? std::max<LONG>(4, (rc.bottom - rc.top) / 4) : 3;
            content.left += pad_x;
            content.right -= pad_x;
            if (dir == 0) {
                content.top += is_sel ? 2 : 1;
                content.bottom -= is_sel ? 1 : 0;
            } else {
                content.top += is_sel ? 1 : 0;
                content.bottom -= is_sel ? 2 : 1;
            }
            if (content.right > content.left && content.bottom > content.top) {
                IntersectClipRect(dc, content.left, content.top, content.right, content.bottom);
                SelectObject(dc, use_font);
                if (has_icon) {
                    SIZE text_sz{};
                    if (!label.empty())
                        GetTextExtentPoint32W(dc, label.c_str(), int(label.size()), &text_sz);
                    const LONG gap = label.empty() ? 0 : 3;
                    const LONG total_w = icon_sz.cx + gap + text_sz.cx;
                    LONG start_x = num(CaptionAlign)
                                       ? content.left
                                       : std::max<LONG>(content.left, (content.left + content.right - total_w) / 2);
                    icons.draw(dc, icon, start_x, (content.top + content.bottom - icon_sz.cy) / 2);
                    content.left = start_x + icon_sz.cx + gap;
                    if (!label.empty() && content.left < content.right) {
                        DrawTextW(dc, label.c_str(), int(label.size()), &content,
                                  DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
                    }
                } else if (!label.empty()) {
                    DrawTextW(dc, label.c_str(), int(label.size()), &content,
                              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS |
                                  (num(CaptionAlign) ? DT_LEFT : DT_CENTER));
                }
            }
        } else {
            RECT content = rc;
            const LONG pad_y = (!xp && num(TabStyle)) ? std::max<LONG>(4, (rc.right - rc.left) / 4) : 3;
            content.top += pad_y;
            content.bottom -= pad_y;
            if (dir == 2) {
                content.left += is_sel ? 3 : 2;
                content.right -= is_sel ? 1 : 1;
            } else {
                content.left += is_sel ? 1 : 1;
                content.right -= is_sel ? 3 : 2;
            }
            if (content.right > content.left && content.bottom > content.top) {
                IntersectClipRect(dc, content.left, content.top, content.right, content.bottom);
                if (has_icon) {
                    icons.draw(dc, icon, (content.left + content.right - icon_sz.cx) / 2, content.top);
                    content.top += icon_sz.cy + 2;
                }
                if (!label.empty() && content.top < content.bottom) {
                    if (num(VerticalCaption)) {
                        SelectObject(dc, use_font);
                        draw_vertical_stacked_text(dc, label, content);
                    } else {
                        LOGFONTW lf{};
                        HFONT rot_font{};
                        if (GetObjectW(use_font, sizeof(lf), &lf) == sizeof(lf)) {
                            lf.lfEscapement = lf.lfOrientation = (dir == 2 ? 900 : 2700);
                            rot_font = CreateFontIndirectW(&lf);
                        }
                        SelectObject(dc, rot_font ? rot_font : use_font);
                        SIZE text_sz{};
                        GetTextExtentPoint32W(dc, label.c_str(), int(label.size()), &text_sz);
                        LONG x = 0, y = 0;
                        if (dir == 2) {
                            x = (content.left + content.right - text_sz.cy) / 2;
                            y = num(CaptionAlign) ? (content.bottom)
                                                  : (content.top + content.bottom + text_sz.cx) / 2;
                        } else {
                            x = (content.left + content.right + text_sz.cy) / 2;
                            y = num(CaptionAlign) ? (content.top)
                                                  : (content.top + content.bottom - text_sz.cx) / 2;
                        }
                        ExtTextOutW(dc, x, y, ETO_CLIPPED, &content, label.c_str(), UINT(label.size()), nullptr);
                        if (rot_font) {
                            SelectObject(dc, use_font);
                            DeleteObject(rot_font);
                        }
                    }
                }
            }
        }
        if (saved_item)
            RestoreDC(dc, saved_item);
    }

    if (saved_tabs)
        RestoreDC(dc, saved_tabs);
}

void Tabs::paint_buffered(HDC target, const RECT &paint_rect) {
    if (!target)
        return;
    RECT client{};
    GetClientRect(window, &client);
    const int width = client.right - client.left;
    const int height = client.bottom - client.top;
    if (width <= 0 || height <= 0)
        return;

    RECT clip{};
    if (!IntersectRect(&clip, &client, &paint_rect))
        return;
    const int cw = clip.right - clip.left;
    const int ch = clip.bottom - clip.top;
    if (cw <= 0 || ch <= 0)
        return;

    if (HDC mem = CreateCompatibleDC(target)) {
        if (HBITMAP bmp = CreateCompatibleBitmap(target, cw, ch)) {
            HGDIOBJ old_bmp = SelectObject(mem, bmp);
            SetWindowOrgEx(mem, clip.left, clip.top, nullptr);
            paint_control(mem, client);
            SetWindowOrgEx(mem, 0, 0, nullptr);
            BitBlt(target, clip.left, clip.top, cw, ch, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old_bmp);
            DeleteObject(bmp);
            DeleteDC(mem);
            return;
        }
        DeleteDC(mem);
    }

    int saved = SaveDC(target);
    IntersectClipRect(target, clip.left, clip.top, clip.right, clip.bottom);
    paint_control(target, client);
    if (saved)
        RestoreDC(target, saved);
}
} // namespace iext3
