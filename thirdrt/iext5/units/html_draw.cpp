#include "html.hpp"
#include <windowsx.h>
#include <filesystem>
#pragma comment(lib, "msimg32")
namespace iext5 {
SIZE Document::render(HDC dc, RECT area, Icons &icons, Icons &pictures, std::wstring_view root, bool paint) {
    LONG x = area.left, y = area.top, max_x = x, line = 0;
    SetBkMode(dc, TRANSPARENT);
    auto next_line = [&] {
        x = area.left;
        y += std::max(line, 16L);
        line = 0;
    };
    for (auto &p : parts) {
        p.bounds.clear();
        if (p.line_break) {
            next_line();
            continue;
        }
        auto &images = p.icon ? icons : pictures;
        HBITMAP bmp{};
        SIZE size{};
        if (p.image >= 0)
            size = images.size();
        else if (!p.image_path.empty()) {
            auto path = (std::filesystem::path(root) / p.image_path).wstring();
            bmp = static_cast<HBITMAP>(
                LoadImageW(nullptr, path.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
            if (bmp) {
                BITMAP info{};
                GetObjectW(bmp, sizeof(info), &info);
                size = {info.bmWidth, info.bmHeight};
            }
        }
        if (size.cx > 0 && size.cy > 0) {
            if (x > area.left && x + size.cx > area.right)
                next_line();
            p.bounds.push_back({x, y, x + size.cx, y + size.cy});
            if (paint) {
                if (bmp) {
                    auto mem = CreateCompatibleDC(dc);
                    auto old = SelectObject(mem, bmp);
                    BitBlt(dc, x, y, size.cx, size.cy, mem, 0, 0, SRCCOPY);
                    SelectObject(mem, old);
                    DeleteDC(mem);
                } else
                    images.draw(dc, p.image, x, y);
            }
            if (bmp)
                DeleteObject(bmp);
            x += size.cx;
            line = std::max(line, size.cy);
            max_x = std::max(max_x, x);
            continue;
        }
        auto font = CreateFontW(-p.style.height, 0, 0, 0, p.style.bold ? FW_BOLD : FW_NORMAL, p.style.italic,
                                p.style.underline, p.style.strike, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        auto old = SelectObject(dc, font ? font : GetStockObject(DEFAULT_GUI_FONT));
        SetTextColor(dc, p.style.color);
        size_t pos = 0;
        while (pos < p.text.size()) {
            auto limit = std::max(1L, area.right - x);
            int fit{};
            SIZE measure{};
            GetTextExtentExPointW(dc, p.text.data() + pos, int(p.text.size() - pos), limit, &fit, nullptr,
                                  &measure);
            if (!fit && x != area.left) {
                next_line();
                continue;
            }
            fit = std::max(fit, 1);
            if (pos + fit < p.text.size()) {
                auto space = p.text.rfind(L' ', pos + fit - 1);
                if (space != p.text.npos && space > pos)
                    fit = int(space - pos) + 1;
            }
            GetTextExtentPoint32W(dc, p.text.data() + pos, fit, &measure);
            line = std::max(line, measure.cy);
            if (paint)
                TextOutW(dc, x, y, p.text.data() + pos, fit);
            p.bounds.push_back({x, y, x + measure.cx, y + measure.cy});
            x += measure.cx;
            max_x = std::max(max_x, x);
            pos += fit;
            if (pos < p.text.size())
                next_line();
        }
        SelectObject(dc, old);
        if (font)
            DeleteObject(font);
    }
    return {max_x - area.left, y - area.top + line};
}
const Part *Document::link_at(POINT pt) const {
    for (auto &p : parts)
        if (!p.url.empty() || !p.event.empty())
            for (auto &r : p.bounds)
                if (PtInRect(&r, pt))
                    return &p;
    return nullptr;
}
void paint_background(HDC dc, RECT r, int mode, int a, int b, int c) {
    if (a == default_color)
        a = GetSysColor(COLOR_BTNFACE);
    if (!mode) {
        SetDCBrushColor(dc, a);
        FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
        return;
    }
    auto draw = [&](RECT rc, int first, int second, bool vertical) {
        auto vertex = [](LONG x, LONG y, COLORREF cl) {
            return TRIVERTEX{
                x, y, COLOR16(GetRValue(cl) << 8), COLOR16(GetGValue(cl) << 8), COLOR16(GetBValue(cl) << 8), 0};
        };
        TRIVERTEX v[] = {vertex(rc.left, rc.top, first), vertex(rc.right, rc.bottom, second)};
        GRADIENT_RECT g{0, 1};
        GradientFill(dc, v, 2, &g, 1, vertical ? GRADIENT_FILL_RECT_V : GRADIENT_FILL_RECT_H);
    };
    bool vertical = mode % 2 == 0;
    if (mode >= 3 && mode <= 6) {
        RECT r2 = r;
        if (vertical)
            r.bottom = r2.top = (r.top + r.bottom) / 2;
        else
            r.right = r2.left = (r.left + r.right) / 2;
        draw(r, a, b, vertical);
        draw(r2, b, mode >= 5 ? c : a, vertical);
    } else
        draw(r, a, b, vertical);
}
} // namespace iext5