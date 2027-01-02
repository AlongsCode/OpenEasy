#include "window_internal.hpp"
#include "image_state.hpp"

#include <numeric>

namespace egrid {
namespace {

using window_detail::k_flash_timer_id;
using window_detail::native_color;

int axis_extent(const std::vector<int> &axis, int first, int last) {
    int extent{};
    for (int i = first; i < last; ++i)
        extent += axis[i];
    return extent;
}

int axis_offset(const std::vector<int> &axis, int index, int fixed, int origin) {
    if (index < fixed)
        return axis_extent(axis, 0, index);
    return axis_extent(axis, 0, fixed) + (index >= origin ? axis_extent(axis, origin, index)
                                                         : -axis_extent(axis, index, origin));
}

int axis_hit(const std::vector<int> &axis, int fixed, int origin, int coordinate) {
    if (coordinate < 0)
        return -1;
    for (int index = 0; index < static_cast<int>(axis.size());) {
        if (index == fixed)
            index = origin;
        if (index >= static_cast<int>(axis.size()))
            break;
        if (coordinate < axis[index])
            return index;
        coordinate -= axis[index++];
    }
    return -1;
}

void draw_color(HDC dc, RECT rect, COLORREF color) {
    SetDCBrushColor(dc, color);
    FillRect(dc, &rect, reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
}

void draw_image(HDC dc, RECT bounds, const Column &column, ImageState &image) {
    if (!image.valid())
        return;
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, bounds.left, bounds.top, bounds.right, bounds.bottom);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    const int img_width = image.width(), img_height = image.height();
    switch (column.picture) {
    case PictureMode::Stretch:
        image.paint(dc, bounds.left, bounds.top, width, height);
        break;
    case PictureMode::Tile:
        for (int y = bounds.top; y < bounds.bottom; y += std::max(1, img_height))
            for (int x = bounds.left; x < bounds.right; x += std::max(1, img_width))
                image.paint(dc, x, y, img_width, img_height);
        break;
    case PictureMode::Center:
        image.paint(dc, bounds.left + (width - img_width) / 2, bounds.top + (height - img_height) / 2, img_width, img_height);
        break;
    case PictureMode::Scale: {
        const double ratio = std::min(double(width) / std::max(1, img_width), double(height) / std::max(1, img_height));
        const int w = static_cast<int>(img_width * ratio), h = static_cast<int>(img_height * ratio);
        if (w > 0 && h > 0)
            image.paint(dc, bounds.left + (width - w) / 2, bounds.top + (height - h) / 2, w, h);
        break;
    }
    case PictureMode::Normal:
        image.paint(dc, bounds.left, bounds.top, img_width, img_height);
        break;
    }
    RestoreDC(dc, saved);
}

} // namespace

namespace window_detail {

// 双缓冲：整帧先画到内存位图再贴回，消除滚动/重绘时的闪烁。
void paint_buffered(Grid &grid, HDC target, RECT rect) {
    const int width = static_cast<int>(rect.right - rect.left);
    const int height = static_cast<int>(rect.bottom - rect.top);
    if (width <= 0 || height <= 0 || !target) {
        grid.paint(target, rect);
        return;
    }
    HDC memory = CreateCompatibleDC(target);
    HBITMAP bitmap = memory ? CreateCompatibleBitmap(target, width, height) : nullptr;
    if (!memory || !bitmap) {
        grid.paint(target, rect);
        if (bitmap)
            DeleteObject(bitmap);
        if (memory)
            DeleteDC(memory);
        return;
    }
    HGDIOBJ previous = SelectObject(memory, bitmap);
    grid.paint(memory, rect);
    BitBlt(target, rect.left, rect.top, width, height, memory, 0, 0, SRCCOPY);
    SelectObject(memory, previous);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

} // namespace window_detail

void Grid::redraw() { InvalidateRect(window, nullptr, FALSE); }

void Grid::set_hot_control(Position p, int index) {
    if (hot_control == p && hot_control_index == index)
        return;
    hot_control = p;
    hot_control_index = index;
    redraw();
}

void Grid::set_pressed_control(Position p, int index) {
    if (pressed_control == p && pressed_control_index == index)
        return;
    pressed_control = p;
    pressed_control_index = index;
    redraw();
}

void Grid::start_flash(Position p, int index) {
    flash_control = p;
    flash_control_index = index;
    flash_phase = 0;
    flash_running = true;
    if (window)
        SetTimer(window, k_flash_timer_id, 40, nullptr);
    redraw();
}

void Grid::stop_flash() {
    flash_running = false;
    flash_control = {-1, -1};
    flash_control_index = -1;
    flash_phase = 0;
    if (window)
        KillTimer(window, k_flash_timer_id);
    redraw();
}

RECT Grid::cell_rect(Position p, bool) {
    const int left = axis_offset(widths, p.col, fixed_cols(), first_visible.col);
    const int top = axis_offset(heights, p.row, fixed_rows(), first_visible.row);
    return {left, top, left + widths[p.col], top + heights[p.row]};
}

Position Grid::hit(POINT point) {
    return {axis_hit(heights, fixed_rows(), first_visible.row, point.y),
            axis_hit(widths, fixed_cols(), first_visible.col, point.x)};
}

void Grid::ensure_visible(Position p) {
    RECT client{};
    GetClientRect(window, &client);
    auto change = [](const std::vector<int> &axis, int fixed, int index, int size, int &origin) {
        if (index < fixed)
            return;
        origin = std::min(origin, index);
        size -= axis_extent(axis, 0, fixed);
        while (origin < index && axis_extent(axis, origin, index + 1) > size)
            ++origin;
    };
    change(heights, fixed_rows(), p.row, client.bottom, first_visible.row);
    change(widths, fixed_cols(), p.col, client.right, first_visible.col);
    scrollbar();
}

void Grid::scrollbar() {
    if (!window || updating_scrollbar)
        return;
    struct ScrollbarGuard {
        bool &flag;
        ~ScrollbarGuard() { flag = false; }
    } guard{updating_scrollbar};
    updating_scrollbar = true;

    RECT client{};
    GetClientRect(window, &client);
    const auto old_style = GetWindowLongPtrW(window, GWL_STYLE);
    const int cx_vscroll = GetSystemMetrics(SM_CXVSCROLL);
    const int cy_hscroll = GetSystemMetrics(SM_CYHSCROLL);
    // GetClientRect omits a scrollbar as soon as its style bit is present.
    // Measure from the full client area so repeated calls do not become
    // self-sustaining: a bar that only appeared during an intermediate
    // resize must be removable again. Guard zero/ultra-narrow client areas
    // so adding scrollbar metrics back never fabricates phantom client space.
    if ((old_style & (WS_VSCROLL | WS_HSCROLL)) != 0) {
        RECT win_rect{};
        RECT border_pad{};
        const bool have_bounds =
            GetWindowRect(window, &win_rect) &&
            AdjustWindowRectEx(&border_pad, static_cast<DWORD>(old_style & ~(WS_VSCROLL | WS_HSCROLL)), FALSE,
                               static_cast<DWORD>(GetWindowLongPtrW(window, GWL_EXSTYLE)));
        if (old_style & WS_VSCROLL) {
            if (client.right > 0) {
                client.right += cx_vscroll;
            } else if (have_bounds) {
                const LONG full_w =
                    std::max<LONG>(0, (win_rect.right - win_rect.left) - (border_pad.right - border_pad.left));
                client.right = std::min<LONG>(cx_vscroll, full_w);
            }
        }
        if (old_style & WS_HSCROLL) {
            if (client.bottom > 0) {
                client.bottom += cy_hscroll;
            } else if (have_bounds) {
                const LONG full_h =
                    std::max<LONG>(0, (win_rect.bottom - win_rect.top) - (border_pad.bottom - border_pad.top));
                client.bottom = std::min<LONG>(cy_hscroll, full_h);
            }
        }
    }

    const int tolerance = std::clamp(num(LineWidth), 0, 10);
    const int f_cols = fixed_cols();
    const int f_rows = fixed_rows();
    const long long total_height = std::accumulate(heights.begin(), heights.end(), 0LL);
    const long long fixed_height = std::accumulate(heights.begin(), heights.begin() + f_rows, 0LL);
    const long long scroll_height = total_height - fixed_height;
    const bool can_scroll_v = scroll_height > 0 && rows() > f_rows + 1;

    auto apply_auto_widths = [&](long long avail_w) {
        int auto_count = 0;
        long long fixed_sum = 0;
        for (int c = 0; c < cols(); ++c) {
            if (c < static_cast<int>(auto_widths.size()) && auto_widths[c])
                ++auto_count;
            else
                fixed_sum += widths[c];
        }
        if (auto_count == 0)
            return;
        const long long remaining = avail_w - fixed_sum;
        const int fallback = std::max(0, num(ColWidth));
        if (remaining > 0) {
            const long long base = remaining / auto_count;
            long long extra = remaining % auto_count;
            for (int c = 0; c < cols(); ++c) {
                if (c < static_cast<int>(auto_widths.size()) && auto_widths[c]) {
                    const long long w = base + (extra > 0 ? 1 : 0);
                    if (extra > 0)
                        --extra;
                    widths[c] = static_cast<int>(std::clamp(w, 1LL, 0xffffLL));
                }
            }
        } else {
            for (int c = 0; c < cols(); ++c) {
                if (c < static_cast<int>(auto_widths.size()) && auto_widths[c])
                    widths[c] = fallback;
            }
        }
    };

    bool need_vertical = false, need_horizontal = false;
    if (client.right > 0 && client.bottom > 0) {
        for (int pass = 0; pass < 3; ++pass) {
            const bool next_vertical =
                can_scroll_v && total_height > static_cast<long long>(client.bottom) -
                                                   (need_horizontal ? cy_hscroll : 0) + tolerance;
            const long long avail_w =
                std::max<long long>(0, static_cast<long long>(client.right) - (next_vertical ? cx_vscroll : 0));
            apply_auto_widths(avail_w);
            const long long total_width = std::accumulate(widths.begin(), widths.end(), 0LL);
            const long long fixed_width = std::accumulate(widths.begin(), widths.begin() + f_cols, 0LL);
            const long long scroll_width = total_width - fixed_width;
            const bool can_scroll_h = scroll_width > 0 && cols() > f_cols + 1;
            const bool next_horizontal = can_scroll_h && total_width > avail_w + tolerance;
            if (next_vertical == need_vertical && next_horizontal == need_horizontal)
                break;
            need_vertical = next_vertical;
            need_horizontal = next_horizontal;
        }
    }
    const RECT viewport{0, 0, std::max<LONG>(0, client.right - (need_vertical ? cx_vscroll : 0)),
                         std::max<LONG>(0, client.bottom - (need_horizontal ? cy_hscroll : 0))};
    auto setup = [this, &viewport, old_style](const std::vector<int> &axis, int bar, DWORD bit, int fixed, bool need,
                                              int &position, bool &visible_out, int &max_origin_out) {
        const int total = static_cast<int>(axis.size());
        const int last = std::max(fixed, total - 1);
        if (!need || total <= fixed + 1) {
            position = fixed;
            visible_out = false;
            max_origin_out = fixed;
            if (old_style & bit) {
                SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, fixed, fixed, 1, fixed};
                SetScrollInfo(window, bar, &info, TRUE);
            }
            return;
        }
        const long long extent = bar == SB_HORZ ? viewport.right : viewport.bottom;
        const long long fixed_extent = std::accumulate(axis.begin(), axis.begin() + fixed, 0LL);
        const long long available = std::max(0LL, extent - fixed_extent);
        int max_origin = last;
        long long tail_used = axis[last];
        while (max_origin > fixed && tail_used + axis[max_origin - 1] <= available) {
            --max_origin;
            tail_used += axis[max_origin];
        }
        const int page = std::max(1, last - max_origin + 1);
        position = std::clamp(position, fixed, max_origin);
        visible_out = true;
        max_origin_out = max_origin;
        SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE | SIF_POS, fixed, last, static_cast<UINT>(page), position};
        SetScrollInfo(window, bar, &info, TRUE);
    };
    setup(widths, SB_HORZ, WS_HSCROLL, f_cols, need_horizontal, first_visible.col, hscroll_visible, hscroll_max_origin);
    setup(heights, SB_VERT, WS_VSCROLL, f_rows, need_vertical, first_visible.row, vscroll_visible, vscroll_max_origin);
    // Apply final visibility in case Win32 retained a stale style bit; the
    // FRAMECHANGED size notification re-enters WM_SIZE, so our per-Grid guard
    // suppresses that nested call while committing the final geometry.
    const auto current_style = GetWindowLongPtrW(window, GWL_STYLE);
    const auto style = (current_style & ~(WS_VSCROLL | WS_HSCROLL)) |
                       (need_vertical ? WS_VSCROLL : 0) | (need_horizontal ? WS_HSCROLL : 0);
    if (style != current_style) {
        SetWindowLongPtrW(window, GWL_STYLE, style);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void Grid::paint(HDC dc, RECT viewport, bool printing) {
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, viewport.left, viewport.top, viewport.right, viewport.bottom);
    draw_color(dc, viewport, native_color(num(ClientBackColor), COLOR_WINDOW));
    SetBkMode(dc, TRANSPARENT);

    const int first_row = first_visible.row;
    const int first_col = first_visible.col;
    const bool allow_selection = (num(CanSelection) != 0 || num(SelectRow) != 0) && valid(selection);
    const int row_count = rows(), col_count = cols();
    for (int row = 0; row < row_count;) {
        if (row == fixed_rows())
            row = first_row;
        if (row >= row_count)
            break;
        const int current_row = row++;
        if (heights[current_row] <= 0)
            continue;
        for (int col = 0; col < col_count;) {
            if (col == fixed_cols())
                col = first_col;
            if (col >= col_count)
                break;
            const Position here{current_row, col++};
            if (widths[here.col] <= 0)
                continue;
            auto rect = cell_rect(here, printing);
            if (rect.top >= viewport.bottom)
                break;
            if (rect.left >= viewport.right)
                break;

            const auto merged = merge_range(here);
            auto anchor = merged.first;
            if (merged.first != merged.last) {
                if (here != anchor && (here.row != std::max(anchor.row, first_row) ||
                                       here.col != std::max(anchor.col, first_col)))
                    continue;
                auto end = cell_rect(merged.last, printing);
                rect.right = end.right;
                rect.bottom = end.bottom;
            }
            RECT visible{};
            if (!IntersectRect(&visible, &rect, &viewport))
                continue;
            const auto &value = read_cell(anchor);
            const bool header = fixed(anchor);
            const bool focused = !printing && !header && anchor == caret;
            const bool cell_selected = !printing && !header && !focused && allow_selection && selection.contains(anchor);
            int background = header ? num(FixedBkColor) : color(anchor, true);
            if (!header && stripes && value.background < 0)
                background = ((stripes == 1 ? anchor.row : anchor.col) % 2) ? stripe_first : stripe_second;
            int foreground = color(anchor, false);
            if (focused) {
                foreground = num(LightColor);
            } else if (cell_selected) {
                const COLORREF sel_bg = native_color(num(SelectBkColor), COLOR_HIGHLIGHT);
                const COLORREF sel_fg = native_color(num(SelectColor), COLOR_HIGHLIGHTTEXT);
                background = static_cast<int>(sel_bg);
                foreground = static_cast<int>(sel_bg == sel_fg ? GetSysColor(COLOR_HIGHLIGHTTEXT) : sel_fg);
            }
            draw_color(dc, rect, native_color(background, header ? COLOR_BTNFACE : COLOR_WINDOW));

            RECT body = rect;
            body.left += std::clamp<int>(value.margin, 1, (rect.right - rect.left) / 2 + 1);
            body.right -= 3;
            SetTextColor(dc, native_color(foreground, COLOR_WINDOWTEXT));
            const auto kind = type(anchor);
            if (!value.controls.empty()) {
                paint_controls(dc, anchor, rect);
            } else if (kind == CellType::Check) {
                const int y = rect.top + (rect.bottom - rect.top - 13) / 2;
                RECT check{body.left, y, body.left + 13, y + 13};
                DrawFrameControl(dc, &check, DFC_BUTTON, DFCS_BUTTONCHECK | (value.checked ? DFCS_CHECKED : 0));
            } else if (kind == CellType::Picture && value.drawable) {
                draw_image(dc, rect, columns[anchor.col], *value.drawable);
            } else if (!value.text.empty()) {
                std::wstring decorated;
                std::wstring_view text = value.text;
                if (value.password) {
                    decorated.assign(value.text.size(), L'*');
                    text = decorated;
                } else if (kind == CellType::Money && !columns[anchor.col].money.empty()) {
                    decorated = columns[anchor.col].money + value.text;
                    text = decorated;
                }
                auto spec = cell_font(anchor);
                auto hf = CreateFontIndirectW(&spec);
                HGDIOBJ old = SelectObject(dc, hf ? hf : GetStockObject(DEFAULT_GUI_FONT));
                DrawTextW(dc, text.data(), static_cast<int>(text.size()), &body, value.format);
                SelectObject(dc, old);
                if (hf)
                    DeleteObject(hf);
            }

            const COLORREF grid_line = native_color(num(LineColor), COLOR_3DSHADOW);
            const int line_width = std::clamp(num(LineWidth), 1, 10);
            if (num(LineType) & 1) {
                draw_color(dc, {rect.left, rect.bottom - line_width, rect.right, rect.bottom}, grid_line);
                if (current_row == 0 && num(Border) == 0)
                    draw_color(dc, {rect.left, rect.top, rect.right, rect.top + line_width}, grid_line);
            }
            if (num(LineType) & 2) {
                draw_color(dc, {rect.right - line_width, rect.top, rect.right, rect.bottom}, grid_line);
                if (here.col == 0 && num(Border) == 0)
                    draw_color(dc, {rect.left, rect.top, rect.left + line_width, rect.bottom}, grid_line);
            }
            if (value.line) {
                auto pen = CreatePen(PS_SOLID, line_width, grid_line);
                auto old = SelectObject(dc, pen);
                if (value.line == 1 || value.line == 3) {
                    MoveToEx(dc, rect.left, rect.top, nullptr);
                    LineTo(dc, rect.right, rect.bottom);
                }
                if (value.line == 2 || value.line == 3) {
                    MoveToEx(dc, rect.right, rect.top, nullptr);
                    LineTo(dc, rect.left, rect.bottom);
                }
                SelectObject(dc, old);
                DeleteObject(pen);
            }
            if (focused) {
                RECT focus = rect;
                if (num(LineType) & 2)
                    focus.right = std::max(focus.left + 1, focus.right - line_width);
                if (num(LineType) & 1)
                    focus.bottom = std::max(focus.top + 1, focus.bottom - line_width);
                if (focus.right - focus.left > 2)
                    ++focus.left;
                SetDCBrushColor(dc, native_color(num(LightBorderColor), COLOR_WINDOWTEXT));
                FrameRect(dc, &focus, reinterpret_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
            }
        }
    }
    RestoreDC(dc, saved);
}

} // namespace egrid
