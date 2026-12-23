#include "controls.hpp"
#include "properties.hpp"
#include "image_state.hpp"

namespace vclbase {
namespace prop = property;
namespace {

constexpr UINT_PTR gifTimer = 0x56434c;

struct UxThemeApi {
    using OpenFn = HANDLE(WINAPI*)(HWND, LPCWSTR);
    using CloseFn = HRESULT(WINAPI*)(HANDLE);
    using DrawBgFn = HRESULT(WINAPI*)(HANDLE, HDC, int, int, const RECT*, const RECT*);
    using IsActiveFn = BOOL(WINAPI*)();
    OpenFn open{};
    CloseFn close{};
    DrawBgFn draw_bg{};
    IsActiveFn is_active{};
    UxThemeApi() {
        if (HMODULE mod = LoadLibraryW(L"uxtheme.dll")) {
            open = reinterpret_cast<OpenFn>(GetProcAddress(mod, "OpenThemeData"));
            close = reinterpret_cast<CloseFn>(GetProcAddress(mod, "CloseThemeData"));
            draw_bg = reinterpret_cast<DrawBgFn>(GetProcAddress(mod, "DrawThemeBackground"));
            is_active = reinterpret_cast<IsActiveFn>(GetProcAddress(mod, "IsThemeActive"));
        }
    }
    bool active() const { return open && close && draw_bg && (!is_active || is_active()); }
};

const UxThemeApi& uxtheme() {
    static const UxThemeApi api;
    return api;
}

void draw_check(HDC dc, int x, int y, COLORREF fill, COLORREF edge) {
    const POINT pts[] = {
        {x + 2, y + 8},  {x + 4, y + 6},  {x + 6, y + 9},
        {x + 12, y + 2}, {x + 14, y + 4}, {x + 6, y + 13}
    };
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HBRUSH br = CreateSolidBrush(fill);
    auto op = SelectObject(dc, pen);
    auto ob = SelectObject(dc, br);
    Polygon(dc, pts, static_cast<int>(std::size(pts)));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

void draw_cross(HDC dc, int x, int y, COLORREF fill, COLORREF edge) {
    const POINT pts[] = {
        {x + 3, y + 2},  {x + 8, y + 6},  {x + 13, y + 2}, {x + 14, y + 3},
        {x + 10, y + 8}, {x + 14, y + 13},{x + 13, y + 14},{x + 8, y + 10},
        {x + 3, y + 14}, {x + 2, y + 13}, {x + 6, y + 8},  {x + 2, y + 3}
    };
    HPEN pen = CreatePen(PS_SOLID, 1, edge);
    HBRUSH br = CreateSolidBrush(fill);
    auto op = SelectObject(dc, pen);
    auto ob = SelectObject(dc, br);
    Polygon(dc, pts, static_cast<int>(std::size(pts)));
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(br);
    DeleteObject(pen);
}

// 绘制 Delphi VCL TBitBtn 内置 16x16 图标（Kind = 1..10）
void draw_builtin_bitbtn_glyph(HDC dc, int x, int y, int kind, bool enabled) {
    const COLORREF gray_edge = GetSysColor(COLOR_GRAYTEXT);
    const COLORREF gray_fill = RGB(192, 192, 192);
    const COLORREF green_fill = enabled ? RGB(0, 192, 0) : gray_fill;
    const COLORREF green_edge = enabled ? RGB(0, 96, 0) : gray_edge;
    const COLORREF red_fill = enabled ? RGB(224, 48, 48) : gray_fill;
    const COLORREF red_edge = enabled ? RGB(128, 20, 20) : gray_edge;
    const COLORREF blue = enabled ? RGB(0, 102, 204) : gray_edge;

    switch (kind) {
    case 1: // 确认 (bkOK)
    case 4: // 是 (bkYes)
        draw_check(dc, x, y, green_fill, green_edge);
        break;
    case 2: // 取消 (bkCancel)
    case 7: // 中止 (bkAbort)
        draw_cross(dc, x, y, red_fill, red_edge);
        break;
    case 3: { // 帮助 (bkHelp)
        HFONT qfont = CreateFontW(-15, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                  OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                                  DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        auto of = SelectObject(dc, qfont);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, blue);
        RECT rc{x, y - 1, x + 16, y + 16};
        DrawTextW(dc, L"?", 1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, of);
        DeleteObject(qfont);
        break;
    }
    case 5: { // 否 (bkNo) - 红色禁止圆环
        HPEN pen = CreatePen(PS_SOLID, 2, red_fill);
        auto op = SelectObject(dc, pen);
        auto ob = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
        Ellipse(dc, x + 2, y + 2, x + 14, y + 14);
        MoveToEx(dc, x + 4, y + 4, nullptr);
        LineTo(dc, x + 12, y + 12);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pen);
        break;
    }
    case 6: { // 关闭 (bkClose) - 门框与绿色退出箭头
        HPEN frame = CreatePen(PS_SOLID, 1, enabled ? RGB(72, 72, 84) : gray_edge);
        HBRUSH door = CreateSolidBrush(enabled ? RGB(236, 224, 184) : gray_fill);
        auto op = SelectObject(dc, frame);
        auto ob = SelectObject(dc, door);
        Rectangle(dc, x + 2, y + 2, x + 10, y + 14);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(door);
        DeleteObject(frame);
        const POINT arrow[] = {
            {x + 7, y + 7}, {x + 11, y + 7}, {x + 11, y + 4},
            {x + 15, y + 8}, {x + 11, y + 12}, {x + 11, y + 9}, {x + 7, y + 9}
        };
        HPEN apen = CreatePen(PS_SOLID, 1, green_edge);
        HBRUSH abr = CreateSolidBrush(green_fill);
        op = SelectObject(dc, apen);
        ob = SelectObject(dc, abr);
        Polygon(dc, arrow, static_cast<int>(std::size(arrow)));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(abr);
        DeleteObject(apen);
        break;
    }
    case 8: { // 重试 (bkRetry) - 绿色循环箭头
        HPEN pen = CreatePen(PS_SOLID, 2, green_fill);
        auto op = SelectObject(dc, pen);
        Arc(dc, x + 2, y + 2, x + 14, y + 14, x + 12, y + 4, x + 14, y + 9);
        SelectObject(dc, op);
        DeleteObject(pen);
        const POINT head[] = {{x + 10, y + 2}, {x + 14, y + 2}, {x + 14, y + 6}};
        HPEN hpen = CreatePen(PS_SOLID, 1, green_edge);
        HBRUSH hbr = CreateSolidBrush(green_fill);
        op = SelectObject(dc, hpen);
        auto ob = SelectObject(dc, hbr);
        Polygon(dc, head, 3);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(hbr);
        DeleteObject(hpen);
        break;
    }
    case 9: { // 忽略 (bkIgnore) - 绿色前进箭头
        const POINT arrow[] = {
            {x + 2, y + 6}, {x + 9, y + 6}, {x + 9, y + 3},
            {x + 14, y + 8}, {x + 9, y + 13}, {x + 9, y + 10}, {x + 2, y + 10}
        };
        HPEN pen = CreatePen(PS_SOLID, 1, green_edge);
        HBRUSH br = CreateSolidBrush(green_fill);
        auto op = SelectObject(dc, pen);
        auto ob = SelectObject(dc, br);
        Polygon(dc, arrow, static_cast<int>(std::size(arrow)));
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(br);
        DeleteObject(pen);
        break;
    }
    case 10: // 全部 (bkAll) - 双绿色对勾
        draw_check(dc, x - 2, y, green_fill, green_edge);
        draw_check(dc, x + 2, y, green_fill, green_edge);
        break;
    default:
        break;
    }
}

} // namespace

void Control::load_images(int property) {
    const auto load = [&](int field) {
        auto result = std::make_shared<ImageState>(blob(field));
        return result->valid() ? result : nullptr;
    };
    switch (kind) {
    case Kind::Panel: image = load(prop::Panel::BkImage); break;
    case Kind::BitButton: image = load(prop::BitButton::Glyph); break;
    case Kind::GifButton:
        if (property < 0 || property == prop::GifButton::Gif1) image = load(prop::GifButton::Gif1);
        if (property < 0 || property == prop::GifButton::Gif2) hoverImage = load(prop::GifButton::Gif2);
        imageFrame = 0;
        if (image && image->count() > 1) SetTimer(window, gifTimer, image->delay(0), nullptr);
        else KillTimer(window, gifTimer);
        break;
    default: break;
    }
}

bool Control::glyph_message(UINT msg, WPARAM wp) {
    if (kind != Kind::GifButton && kind != Kind::BitButton && kind != Kind::RbSplitter) return false;
    if (msg == WM_MOUSEMOVE && !hot) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window};
        TrackMouseEvent(&track);
        hot = true;
    } else if (msg == WM_MOUSELEAVE) {
        hot = false;
    } else if (msg == WM_TIMER && wp == gifTimer) {
        const auto selected = hot && hoverImage ? hoverImage : image;
        if (selected) {
            imageFrame = (imageFrame + 1) % selected->count();
            SetTimer(window, gifTimer, selected->delay(imageFrame), nullptr);
            InvalidateRect(window, nullptr, FALSE);
        }
        return true;
    } else return false;
    if (kind == Kind::GifButton) {
        imageFrame = 0;
        const auto selected = hot && hoverImage ? hoverImage : image;
        if (selected && selected->count() > 1) SetTimer(window, gifTimer, selected->delay(0), nullptr);
        else KillTimer(window, gifTimer);
    }
    InvalidateRect(window, nullptr, FALSE);
    return false;
}

void Control::paint_surface(HDC dc) {
    RECT bounds{};
    GetClientRect(window, &bounds);
    const int width = bounds.right;
    const int height = bounds.bottom;
    if (width <= 0 || height <= 0)
        return;
    const auto current = hot && hoverImage ? hoverImage : image;
    if (kind == Kind::GifButton || kind == Kind::BitButton) {
        // 双缓冲绘制，避免 GIF 动画闪帧或 PrintWindow 抓到空白中间态
        HDC memDc = CreateCompatibleDC(dc);
        HBITMAP memBmp = memDc ? CreateCompatibleBitmap(dc, width, height) : nullptr;
        HGDIOBJ oldBmp = memBmp ? SelectObject(memDc, memBmp) : nullptr;
        HDC target = memBmp ? memDc : dc;

        const bool gif = kind == Kind::GifButton;
        const bool enabled = IsWindowEnabled(window) != FALSE;
        const bool focused = GetFocus() == window;
        const bool pressed = (SendMessageW(window, BM_GETSTATE, 0, 0) & BST_PUSHED) != 0;

        FillRect(target, &bounds, GetSysColorBrush(COLOR_BTNFACE));
        bool themed = false;
        if (!gif && uxtheme().active()) {
            if (HANDLE theme = uxtheme().open(window, L"BUTTON")) {
                // BP_PUSHBUTTON = 1; PBS_NORMAL=1, PBS_HOT=2, PBS_PRESSED=3, PBS_DISABLED=4, PBS_DEFAULTED=5
                const int st = !enabled ? 4 : pressed ? 3 : hot ? 2 : focused ? 5 : 1;
                if (SUCCEEDED(uxtheme().draw_bg(theme, target, 1, st, &bounds, nullptr)))
                    themed = true;
                uxtheme().close(theme);
            }
        }
        if (!themed) {
            DrawFrameControl(target, &bounds, DFC_BUTTON,
                             DFCS_BUTTONPUSH | (pressed ? DFCS_PUSHED : 0) | (enabled ? 0 : DFCS_INACTIVE));
        }
        if (focused) {
            auto focus = bounds;
            InflateRect(&focus, -4, -4);
            DrawFocusRect(target, &focus);
        }

        const auto caption = edk::os::to_wide(window_text(window));
        const auto previous = SelectObject(target, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SIZE textSize{};
        if (!caption.empty())
            GetTextExtentPoint32W(target, caption.data(), static_cast<int>(caption.size()), &textSize);
        SetBkMode(target, TRANSPARENT);
        SetTextColor(target, enabled
                                 ? (gif ? property_color(num(prop::GifButton::CaptionColor), GetSysColor(COLOR_BTNTEXT))
                                        : GetSysColor(COLOR_BTNTEXT))
                                 : GetSysColor(COLOR_GRAYTEXT));

        const int bitKind = gif ? 0 : num(prop::BitButton::Kind);
        const bool hasBuiltin = !gif && !current && bitKind >= 1 && bitKind <= 10;
        const bool hasGlyph = (current != nullptr) || hasBuiltin;

        const int layout = gif ? num(prop::GifButton::Layout) : num(prop::BitButton::Layout);
        const int margin = gif ? num(prop::GifButton::Margin) : num(prop::BitButton::Margin);
        const int gap = (!hasGlyph || caption.empty())
                            ? 0
                            : std::max(0, gif ? num(prop::GifButton::Spacing) : num(prop::BitButton::Spacing));
        const int parts = gif ? 1 : std::clamp(num(prop::BitButton::NumGlyphs), 1, 4);
        const int part = enabled ? (pressed && parts > 2 ? 2 : 0) : (parts > 1 ? 1 : 0);
        const int iw = current ? current->width() / parts : (hasBuiltin ? 16 : 0);
        const int ih = current ? current->height() : (hasBuiltin ? 16 : 0);
        const int push = pressed ? 1 : 0;

        int gx{}, gy{}, tx{}, ty{};
        if (layout < 2) {
            int left = (margin < 0 ? (width - iw - gap - textSize.cx) / 2 : margin) + push;
            if (layout == 0) { gx = left; tx = left + iw + gap; }
            else { tx = left; gx = left + textSize.cx + gap; }
            gy = (height - ih) / 2 + push;
            ty = (height - textSize.cy) / 2 + push;
        } else {
            int top = (margin < 0 ? (height - ih - gap - textSize.cy) / 2 : margin) + push;
            if (layout == 2) { gy = top; ty = top + ih + gap; }
            else { ty = top; gy = top + textSize.cy + gap; }
            gx = (width - iw) / 2 + push;
            tx = (width - textSize.cx) / 2 + push;
        }
        if (current)
            current->paint(target, gx, gy, iw, ih, imageFrame, parts, part);
        else if (hasBuiltin)
            draw_builtin_bitbtn_glyph(target, gx, gy, bitKind, enabled);
        if (!caption.empty())
            TextOutW(target, tx, ty, caption.data(), static_cast<int>(caption.size()));
        SelectObject(target, previous);

        if (memBmp) {
            BitBlt(dc, 0, 0, width, height, memDc, 0, 0, SRCCOPY);
            SelectObject(memDc, oldBmp);
            DeleteObject(memBmp);
        }
        if (memDc)
            DeleteDC(memDc);
        return;
    }

    FillRect(dc, &bounds, background ? background : GetSysColorBrush(COLOR_BTNFACE));
    if (kind == Kind::RbSplitter) {
        const auto start = property_color(num(hot ? prop::RbSplitter::OverColor1 : prop::RbSplitter::DefaultColor1));
        const auto end = property_color(num(hot ? prop::RbSplitter::OverColor2 : prop::RbSplitter::DefaultColor2));
        const auto vertex = [](LONG x, LONG y, COLORREF color) {
            return TRIVERTEX{x, y, static_cast<COLOR16>(GetRValue(color) << 8),
                             static_cast<COLOR16>(GetGValue(color) << 8),
                             static_cast<COLOR16>(GetBValue(color) << 8), 0};
        };
        TRIVERTEX colors[]{vertex(0, 0, start), vertex(width, height, end)};
        GRADIENT_RECT gradient{0, 1};
        GradientFill(dc, colors, 2, &gradient, 1, width < height ? GRADIENT_FILL_RECT_H : GRADIENT_FILL_RECT_V);
    }
    if (kind == Kind::Splitter && num(prop::Splitter::Beveled))
        DrawEdge(dc, &bounds, EDGE_RAISED, BF_RECT);
    if (kind != Kind::Panel || !current) return;
    const int iw = current->width();
    const int ih = current->height();
    if (iw <= 0 || ih <= 0) return;
    switch (num(prop::Panel::BkAlign)) {
    case 1:
        for (int y = 0; y < height; y += ih)
            for (int x = 0; x < width; x += iw) current->paint(dc, x, y, iw, ih);
        break;
    case 2: current->paint(dc, (width - iw) / 2, (height - ih) / 2, iw, ih); break;
    case 3: current->paint(dc, 0, 0, width, height); break;
    default: current->paint(dc, 0, 0, iw, ih); break;
    }
}

} // namespace vclbase
