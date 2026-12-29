#include "grid.hpp"
#include "image_state.hpp"

#include <commctrl.h>
#include <windowsx.h>

#include <ctime>
#include <numeric>

namespace egrid {
namespace {
COLORREF native_color(int color, int fallback) {
    if (color == static_cast<int>(0xff000000u) || color == -1)
        return GetSysColor(fallback);
    return static_cast<COLORREF>(color) & 0xffffff;
}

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

std::wstring format_date(std::wstring_view format, SYSTEMTIME date) {
    std::tm tm{};
    tm.tm_year = date.wYear - 1900;
    tm.tm_mon = date.wMonth - 1;
    tm.tm_mday = date.wDay;
    wchar_t output[128]{};
    const std::wstring pattern(format.empty() ? L"%Y-%m-%d" : format);
    wcsftime(output, std::size(output), pattern.c_str(), &tm);
    return output;
}

int scroll_position(HWND window, int bar, WPARAM wp, int current, int page) {
    switch (LOWORD(wp)) {
    case SB_LINELEFT: return current - 1;
    case SB_LINERIGHT: return current + 1;
    case SB_PAGELEFT: return current - page;
    case SB_PAGERIGHT: return current + page;
    case SB_LEFT: return INT_MIN;
    case SB_RIGHT: return INT_MAX;
    case SB_THUMBPOSITION:
    case SB_THUMBTRACK: {
        SCROLLINFO info{sizeof(info), SIF_TRACKPOS | SIF_POS | SIF_RANGE};
        GetScrollInfo(window, bar, &info);
        const int hi = static_cast<int>(HIWORD(wp));
        if (info.nMax <= 0xffff && info.nTrackPos == info.nPos && hi != (info.nPos & 0xffff))
            return hi;
        return info.nTrackPos;
    }
    default: return current;
    }
}

constexpr UINT_PTR k_keydown_tracker_id = 0x45475244u; // 'EGRD'
constexpr UINT k_msg_finish_edit = WM_APP + 0x47;
constexpr UINT_PTR k_flash_timer_id = 0x45475246u; // 'EGRF'

// 双缓冲：整帧先画到内存位图再贴回，消除滚动/重绘时的闪烁。
// 滚动条几何：轨道范围、滑块长度与滑块当前起点，用于自行处理滑块拖动。
struct BarMetrics {
    int begin{};
    int extent{};
    int thumb{};
    int thumb_pos{};
    int count{};
    int page{};
    int minimum{};
    int position{};
    bool ok{};
};

bool bar_metrics(HWND window, bool horizontal, BarMetrics &out) {
    SCROLLINFO info{sizeof(info), SIF_ALL};
    if (!GetScrollInfo(window, horizontal ? SB_HORZ : SB_VERT, &info) || info.nMax < info.nMin)
        return false;
    RECT client{};
    GetClientRect(window, &client);
    const int arrow = GetSystemMetrics(horizontal ? SM_CXHSCROLL : SM_CYHSCROLL);
    out.begin = arrow;
    out.extent = (horizontal ? client.right : client.bottom) - arrow * 2;
    if (out.extent <= 0)
        return false;
    out.minimum = info.nMin;
    out.position = info.nPos;
    out.count = info.nMax - info.nMin + 1;
    out.page = static_cast<int>(info.nPage ? info.nPage : 1);
    out.thumb = std::max(arrow, out.extent * out.page / out.count);
    out.ok = out.thumb < out.extent && out.count > out.page;
    out.thumb_pos = out.begin;
    if (out.ok)
        out.thumb_pos += (out.extent - out.thumb) * (info.nPos - info.nMin) / (out.count - out.page);
    return true;
}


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

LRESULT CALLBACK keydown_tracker(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, &keydown_tracker, key);
        return DefSubclassProc(window, message, wp, lp);
    }
    if (message == WM_KEYDOWN) {
        if (auto base = find(window)) {
            auto *grid = static_cast<Grid *>(base.get());
            const auto prev_seq = grid->keydown_start_caret_seq;
            grid->keydown_start_caret_seq = grid->caret_api_seq;
            ++grid->keydown_depth;
            struct Guard {
                std::shared_ptr<Unit> keep;
                Grid *grid;
                std::uint64_t prev_seq;
                ~Guard() {
                    --grid->keydown_depth;
                    grid->keydown_start_caret_seq = prev_seq;
                }
            } guard{std::move(base), grid, prev_seq};
            return DefSubclassProc(window, message, wp, lp);
        }
    }
    return DefSubclassProc(window, message, wp, lp);
}

LRESULT CALLBACK edit_keyboard(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR key, DWORD_PTR data) {
    auto &grid = *reinterpret_cast<Grid *>(data);
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, &edit_keyboard, key);
        return DefSubclassProc(window, message, wp, lp);
    }
    if (message == WM_GETDLGCODE)
        return DefSubclassProc(window, message, wp, lp) | DLGC_WANTALLKEYS;
    if (message == WM_CHAR && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE))
        return 0;
    if (message == WM_KEYDOWN && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE)) {
        HWND grid_window = grid.window;
        HWND ed = grid.editor;
        const auto kind = grid.type(grid.editing);
        const bool is_combo = kind == CellType::List || kind == CellType::EditList;
        if (is_combo && ed && IsWindow(ed) && SendMessageW(ed, CB_GETDROPPEDSTATE, 0, 0) != 0)
            SendMessageW(ed, CB_SHOWDROPDOWN, FALSE, 0);
        const LPARAM shift = GetKeyState(VK_SHIFT) < 0 ? 1 : 0;
        SendMessageW(grid_window, k_msg_finish_edit, wp, shift);
        return 0;
    }
    return DefSubclassProc(window, message, wp, lp);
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
}

void install_keydown_tracker(HWND window) {
    if (window && IsWindow(window))
        SetWindowSubclass(window, &keydown_tracker, k_keydown_tracker_id, 0);
}

std::wstring window_text(HWND window) {
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(window)) + 1, L'\0');
    text.resize(GetWindowTextW(window, text.data(), static_cast<int>(text.size())));
    return text;
}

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

Grid::ScrollGeom Grid::scroll_geometry(bool horizontal) {
    ScrollGeom geom{};
    RECT client{};
    GetClientRect(window, &client);
    const int thickness = std::max(8, GetSystemMetrics(SM_CXVSCROLL));
    // 是否显示滚动条直接按内容尺寸判断，不依赖 SCROLLINFO/样式状态，避免宿主环境下状态不同步。
    const auto needs_bar = [this, &client, thickness](bool bar_horizontal) {
        const auto &sizes = bar_horizontal ? widths : heights;
        const int fixed = bar_horizontal ? fixed_cols() : fixed_rows();
        if (static_cast<int>(sizes.size()) <= fixed + 1)
            return false;
        int sum = 0;
        for (int size : sizes)
            sum += size;
        const int extent = (bar_horizontal ? client.right - client.left : client.bottom - client.top) - thickness;
        return sum > extent;
    };
    const bool bar_horizontal = needs_bar(true);
    const bool bar_vertical = needs_bar(false);
    if (!(horizontal ? bar_horizontal : bar_vertical))
        return geom;
    const auto &sizes = horizontal ? widths : heights;
    geom.total = static_cast<int>(sizes.size());
    geom.first = horizontal ? fixed_cols() : fixed_rows();
    geom.pos = horizontal ? first_visible.col : first_visible.row;
    const int right = client.right - (bar_vertical ? thickness : 0);
    const int bottom = client.bottom - (bar_horizontal ? thickness : 0);
    if (horizontal) {
        geom.begin = RECT{client.left, client.bottom - thickness, client.left + thickness, client.bottom};
        geom.end = RECT{right - thickness, client.bottom - thickness, right, client.bottom};
        geom.track = RECT{client.left + thickness, client.bottom - thickness, right - thickness, client.bottom};
    } else {
        geom.begin = RECT{client.right - thickness, client.top, client.right, client.top + thickness};
        geom.end = RECT{client.right - thickness, bottom - thickness, client.right, bottom};
        geom.track = RECT{client.right - thickness, client.top + thickness, client.right, bottom - thickness};
    }
    const int extent = horizontal ? right - client.left : bottom - client.top;
    int fixed_size = 0;
    for (int index = 0; index < geom.first; ++index)
        fixed_size += sizes[index];
    const int scroll_extent = std::max(1, extent - fixed_size);
    int visible = 0;
    int used = 0;
    for (int index = geom.first; index < geom.total; ++index) {
        used += sizes[index];
        ++visible;
        if (used > scroll_extent)
            break;
    }
    geom.page = std::max(1, visible);
    const int span = horizontal ? geom.track.right - geom.track.left : geom.track.bottom - geom.track.top;
    if (span <= 0)
        return ScrollGeom{};
    int thumb = static_cast<int>(static_cast<long long>(span) * geom.page / std::max(1, geom.total));
    thumb = std::clamp(thumb, thickness, span);
    const int span_range = span - thumb;
    const int steps = std::max(1, geom.total - geom.page);
    int offset = static_cast<int>(static_cast<long long>(span_range) * (geom.pos - geom.first) / steps);
    offset = std::clamp(offset, 0, span_range);
    if (horizontal)
        geom.thumb = RECT{geom.track.left + offset, geom.track.top, geom.track.left + offset + thumb, geom.track.bottom};
    else
        geom.thumb = RECT{geom.track.left, geom.track.top + offset, geom.track.right, geom.track.top + offset + thumb};
    geom.ok = true;
    return geom;
}

int Grid::scroll_part_at(POINT point, bool &horizontal) {
    for (int i = 0; i < 2; ++i) {
        const bool bar_horizontal = i == 0;
        const auto geom = scroll_geometry(bar_horizontal);
        if (!geom.ok)
            continue;
        const auto inside = [&point](const RECT &r) {
            return point.x >= r.left && point.x < r.right && point.y >= r.top && point.y < r.bottom;
        };
        if (inside(geom.begin)) {
            horizontal = bar_horizontal;
            return 1;
        }
        if (inside(geom.end)) {
            horizontal = bar_horizontal;
            return 4;
        }
        if (inside(geom.thumb)) {
            horizontal = bar_horizontal;
            return 3;
        }
        if (inside(geom.track)) {
            horizontal = bar_horizontal;
            return 2;
        }
    }
    return 0;
}

void Grid::paint_scrollbars(HDC dc, RECT client) {
    // 直接用系统 UxTheme 绘制滚动条各部分，外观与原生滚动条保持一致。
    struct ThemeApi {
        HANDLE theme{};
        HRESULT(WINAPI *draw)(HANDLE, HDC, int, int, const RECT *, const RECT *){};
    };
    static const ThemeApi api = [] {
        ThemeApi value{};
        auto module = LoadLibraryW(L"uxtheme.dll");
        if (!module)
            return value;
        using OpenFn = HANDLE(WINAPI *)(HWND, LPCWSTR);
        auto open = reinterpret_cast<OpenFn>(GetProcAddress(module, "OpenThemeData"));
        value.draw = reinterpret_cast<decltype(value.draw)>(GetProcAddress(module, "DrawThemeBackground"));
        if (open)
            value.theme = open(GetDesktopWindow(), L"SCROLLBAR");
        return value;
    }();
    for (int i = 0; i < 2; ++i) {
        const bool horizontal = i == 0;
        const auto geom = scroll_geometry(horizontal);
        if (!geom.ok)
            continue;
        const auto paint_part = [&](int part, int state, const RECT &rect) {
            if (api.theme && api.draw && SUCCEEDED(api.draw(api.theme, dc, part, state, &rect, nullptr)))
                return;
            HBRUSH brush = CreateSolidBrush(RGB(0xf0, 0xf0, 0xf0));
            FillRect(dc, &rect, brush);
            DeleteObject(brush);
        };
        const int track_part = horizontal ? 4 : 6;   // SBP_LOWERTRACKHORZ / SBP_LOWERTRACKVERT
        const int thumb_part = horizontal ? 2 : 3;   // SBP_THUMBBTNHORZ / SBP_THUMBBTNVERT
        paint_part(track_part, 1, geom.track);       // SCRBS_NORMAL
        paint_part(thumb_part, 1, geom.thumb);
        paint_part(1, horizontal ? 9 : 1, geom.begin);   // ABS_LEFTNORMAL / ABS_UPNORMAL
        paint_part(1, horizontal ? 13 : 5, geom.end);    // ABS_RIGHTNORMAL / ABS_DOWNNORMAL
    }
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

void Grid::scrollbar(bool keep_position) {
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
    auto setup = [this, &viewport, old_style, keep_position](const std::vector<int> &axis, int bar, DWORD bit,
                                                             int fixed, bool need, int &position, bool &visible_out,
                                                             int &max_origin_out) {
        const int total = static_cast<int>(axis.size());
        const int last = std::max(fixed, total - 1);
        if (!need || total <= fixed + 1) {
            position = fixed;
            visible_out = false;
            max_origin_out = fixed;
            if (bar == SB_HORZ) {
                hscroll_page_visible = 0;
                hscroll_total = total;
            } else {
                vscroll_page_visible = 0;
                vscroll_total = total;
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
        if (bar == SB_HORZ) {
            hscroll_page_visible = page;
            hscroll_total = total;
        } else {
            vscroll_page_visible = page;
            vscroll_total = total;
        }
    };
    setup(widths, SB_HORZ, WS_HSCROLL, f_cols, need_horizontal, first_visible.col, hscroll_visible, hscroll_max_origin);
    setup(heights, SB_VERT, WS_VSCROLL, f_rows, need_vertical, first_visible.row, vscroll_visible, vscroll_max_origin);
    scroll_bar_thickness = GetSystemMetrics(SM_CXVSCROLL);
    content_width = static_cast<int>(viewport.right);
    content_height = static_cast<int>(viewport.bottom);
    // 系统滚动条在本宿主里收不到点击/拖动消息，因此不挂 WS_VSCROLL/WS_HSCROLL，改为自绘。
    const auto current_style = GetWindowLongPtrW(window, GWL_STYLE);
    if (current_style & (WS_VSCROLL | WS_HSCROLL)) {
        SetWindowLongPtrW(window, GWL_STYLE, current_style & ~(WS_VSCROLL | WS_HSCROLL));
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void Grid::paint(HDC dc, RECT viewport, bool printing) {
    const RECT client = viewport;
    if (!printing) {
        if (content_width > 0 && viewport.right > content_width)
            viewport.right = content_width;
        if (content_height > 0 && viewport.bottom > content_height)
            viewport.bottom = content_height;
    }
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
    if (!printing)
        paint_scrollbars(dc, client);
}

void Grid::begin_edit(wchar_t initial) {
    if (editor || !editable(caret) || !fire(AllowEdit))
        return;
    if (!editable(caret) || !IsWindow(window))
        return;

    const Position p = caret;
    const auto kind = type(p);
    const auto &value = read_cell(p);
    if (kind == CellType::Check) {
        cell(p).checked = !value.checked;
        redraw();
        fire(AfterEdit);
        return;
    }

    edit_font = cell_font(p);
    edit_fg = native_color(color(p, false), COLOR_WINDOWTEXT);
    edit_bg = native_color(color(p, true), COLOR_WINDOW);
    if (!fire(BeforeEdit) || !IsWindow(window) || !editable(p))
        return;
    RECT rect = cell_rect(p);
    auto range = merge_range(p);
    auto end = cell_rect(range.last);
    rect.right = end.right;
    rect.bottom = end.bottom;
    const bool combo = kind == CellType::List || kind == CellType::EditList;
    const bool date = kind == CellType::Date;
    LPCWSTR cls = combo ? WC_COMBOBOXW : date ? DATETIMEPICK_CLASSW : WC_EDITW;
    DWORD flags = WS_CHILD | WS_VISIBLE | WS_TABSTOP;
    if (combo)
        flags |= WS_VSCROLL | (kind == CellType::List ? CBS_DROPDOWN : CBS_DROPDOWNLIST);
    else if (date)
        flags |= DTS_SHORTDATEFORMAT;
    else
        flags |= ES_AUTOHSCROLL | (read_cell(p).password ? ES_PASSWORD : 0);
    auto text = initial ? std::wstring(1, initial) : read_cell(p).text;
    auto child = CreateWindowExW(0, cls, text.c_str(), flags, rect.left, rect.top,
                                 rect.right - rect.left, rect.bottom - rect.top + (combo ? 132 : 0),
                                 window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!child)
        return;
    editor = child;
    editing = p;
    if (edit_font)
        edit_hfont = CreateFontIndirectW(&*edit_font);
    if (edit_hfont)
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(edit_hfont), TRUE);
    edit_brush = CreateSolidBrush(edit_bg);
    SetWindowSubclass(child, &edit_keyboard, 1, reinterpret_cast<DWORD_PTR>(this));
    if (combo) {
        for (const auto &item : columns[p.col].choices)
            SendMessageW(child, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
        if (kind == CellType::EditList)
            SendMessageW(child, CB_SELECTSTRING, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(text.c_str()));
        else
            SetWindowTextW(child, text.c_str());
        COMBOBOXINFO info{sizeof(info)};
        if (GetComboBoxInfo(child, &info) && info.hwndItem && info.hwndItem != child)
            SetWindowSubclass(info.hwndItem, &edit_keyboard, 1, reinterpret_cast<DWORD_PTR>(this));
    } else if (date) {
        SYSTEMTIME existing{};
        unsigned year{}, month{}, day{};
        if (swscanf_s(text.c_str(), L"%u%*ls", &year) == 1 && year >= 1000 && year <= 9999) {
            std::wstring_view view(text);
            auto first = view.find_first_of(L"-/.");
            if (first != view.npos && swscanf_s(text.c_str() + first + 1, L"%u%*[-/.]%u", &month, &day) == 2) {
                existing.wYear = static_cast<WORD>(year);
                existing.wMonth = static_cast<WORD>(month);
                existing.wDay = static_cast<WORD>(day);
                SendMessageW(child, DTM_SETSYSTEMTIME, GDT_VALID, reinterpret_cast<LPARAM>(&existing));
            }
        }
    } else
        SendMessageW(child, EM_SETSEL, initial ? 1 : 0, -1);
    SetFocus(child);
    if (combo && initial && kind == CellType::List)
        SendMessageW(child, CB_SETEDITSEL, 0, MAKELPARAM(1, 1));
    // 列表型单元格进入编辑即展开列表，与原版「单击下拉」一致。
    if (kind == CellType::List)
        SendMessageW(child, CB_SHOWDROPDOWN, TRUE, 0);
}
void Grid::end_edit(bool save) {
    auto child = std::exchange(editor, nullptr);
    if (!child)
        return;
    auto position = std::exchange(editing, {});
    std::wstring text;
    if (save && IsWindow(child)) {
        if (type(position) == CellType::Date) {
            SYSTEMTIME current{};
            if (SendMessageW(child, DTM_GETSYSTEMTIME, 0, reinterpret_cast<LPARAM>(&current)) == GDT_VALID)
                text = format_date(columns[position.col].date, current);
        } else
            text = window_text(child);
    }
    if (IsWindow(child))
        DestroyWindow(child);
    if (auto old = std::exchange(edit_brush, nullptr))
        DeleteObject(old);
    if (auto old = std::exchange(edit_hfont, nullptr))
        DeleteObject(old);
    if (save && valid(position)) {
        write_text(position, std::move(text));
        fire(AfterEdit);
    }
}

void Grid::clipboard(int action) {
    if (action == 2 && !valid(caret))
        return;
    auto area = selected();
    if (action != 2 && !valid(area))
        area = {caret, caret};
    if (action != 2 && !valid(area))
        return;

    if (!OpenClipboard(window))
        return;
    struct ClipboardGuard { ~ClipboardGuard() { CloseClipboard(); } } close;
    if (action == 2) {
        auto handle = GetClipboardData(CF_UNICODETEXT);
        auto raw = handle ? static_cast<const wchar_t *>(GlobalLock(handle)) : nullptr;
        if (!raw)
            return;
        std::wstring text(raw, wcsnlen_s(raw, GlobalSize(handle) / sizeof(wchar_t)));
        GlobalUnlock(handle);
        int row = caret.row, col = caret.col;
        for (size_t start = 0; start <= text.size();) {
            const auto end = text.find_first_of(L"\t\r\n", start);
            Position p{row, col};
            if (editable(p))
                write_text(p, text.substr(start, end == text.npos ? text.npos : end - start));
            if (end == text.npos)
                break;
            start = end + 1;
            if (text[end] == L'\t')
                ++col;
            else {
                ++row;
                col = caret.col;
                if (text[end] == L'\r' && start < text.size() && text[start] == L'\n')
                    ++start;
            }
        }
        return;
    }

    std::wstring text;
    for (int row = area.first.row; row <= area.last.row; ++row) {
        for (int col = area.first.col; col <= area.last.col; ++col) {
            if (col > area.first.col)
                text += L'\t';
            const auto &entry = read_cell({row, col});
            if (entry.password)
                text.append(entry.text.size(), L'*');
            else
                text += entry.text;
        }
        if (row != area.last.row)
            text += L"\r\n";
    }
    const auto size = (text.size() + 1) * sizeof(wchar_t);
    auto mem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!mem)
        return;
    auto raw = GlobalLock(mem);
    if (!raw) {
        GlobalFree(mem);
        return;
    }
    memcpy(raw, text.c_str(), size);
    GlobalUnlock(mem);
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, mem)) {
        GlobalFree(mem);
        return;
    }
    if (action == 0)
        for (int row = area.first.row; row <= area.last.row; ++row)
            for (int col = area.first.col; col <= area.last.col; ++col)
                if (editable({row, col}))
                    write_text({row, col}, {});
}

Reply Grid::message(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_DESTROY:
    case WM_NCDESTROY:
        end_edit(false);
        return {};
    case k_msg_finish_edit: {
        if (!editor)
            return 0;
        const bool save = wp != VK_ESCAPE;
        const Position edited = editing;
        end_edit(save);
        if (!IsWindow(window))
            return 0;
        SetFocus(window);
        if (wp == VK_TAB) {
            const Position next{edited.row, edited.col + (lp ? -1 : 1)};
            if (valid(next))
                set_caret(next);
        } else if (wp == VK_RETURN) {
            if (num(EnterFunction) == 1) {
                const Position next{edited.row, edited.col + 1};
                if (valid(next))
                    set_caret(next);
            } else if (num(EnterFunction) == 2) {
                const Position next{edited.row + 1, edited.col};
                if (valid(next))
                    set_caret(next);
            }
        }
        return 0;
    }
    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTTAB | DLGC_WANTCHARS;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(window, &ps);
        RECT rect{};
        GetClientRect(window, &rect);
        paint_buffered(*this, dc, rect);
        EndPaint(window, &ps);
        return 0;
    }
    case WM_PRINTCLIENT: {
        RECT rect{};
        GetClientRect(window, &rect);
        paint_buffered(*this, reinterpret_cast<HDC>(wp), rect);
        return 0;
    }
    case WM_TIMER:
        if (wp == k_flash_timer_id) {
            if (!flash_running) {
                KillTimer(window, k_flash_timer_id);
                return 0;
            }
            if (++flash_phase >= 6)
                stop_flash();
            else
                redraw();
            return 0;
        }
        return {};
    case WM_SIZE:
        scrollbar();
        redraw();
        return {};
    case WM_SETFOCUS:
        fire(-7);
        redraw();
        return {};
    case WM_KILLFOCUS:
        if (!editor)
            fire(-8);
        if (pressed_control_index >= 0)
            set_pressed_control({-1, -1}, -1);
        redraw();
        return {};
    case WM_CAPTURECHANGED:
        if (pressed_control_index >= 0)
            set_pressed_control({-1, -1}, -1);
        return {};
    case WM_MOUSEWHEEL:
    case WM_HSCROLL:
    case WM_VSCROLL: {
        const bool wheel = msg == WM_MOUSEWHEEL;
        // Shift + 滚轮用于横向滚动；没有横向可滚空间时仍按纵向处理。
        bool horizontal = msg == WM_HSCROLL || (wheel && (LOWORD(wp) & MK_SHIFT));
        if (wheel && horizontal && hscroll_max_origin <= fixed_cols())
            horizontal = false;
        const WORD code = msg == WM_MOUSEWHEEL ? 0 : LOWORD(wp);
        if (msg != WM_MOUSEWHEEL && code == SB_ENDSCROLL)
            return 0;
        const int bar = horizontal ? SB_HORZ : SB_VERT;
        int &axis = horizontal ? first_visible.col : first_visible.row;
        const int old_pos = axis;
        const int old_max = horizontal ? hscroll_max_origin : vscroll_max_origin;

        int index = old_pos;
        bool downward_intent = false;
        if (msg == WM_MOUSEWHEEL) {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int step = (delta / WHEEL_DELTA) * 3;
            if (step == 0 && delta != 0)
                step = delta > 0 ? 1 : -1;
            index = old_pos - step;
            downward_intent = delta < 0;
        } else {
            SCROLLINFO page_info{sizeof(page_info), SIF_PAGE};
            const int page = (GetScrollInfo(window, bar, &page_info) && page_info.nPage > 0)
                                 ? static_cast<int>(page_info.nPage)
                                 : 5;
            index = scroll_position(window, bar, wp, old_pos, page);
            downward_intent = (code == SB_LINEDOWN || code == SB_PAGEDOWN || code == SB_BOTTOM);
        }

        if (old_pos != index)
            end_edit(true);
        axis = index;
        // 拖动滚动条滑块时不能重设 SCROLLINFO，否则系统会打断拖动（表现为“拖不动”）。
        const bool dragging = msg != WM_MOUSEWHEEL && code == SB_THUMBTRACK;
        if (!dragging)
            scrollbar();
        redraw();

        const int new_pos = axis;
        const bool has_scroll = horizontal ? hscroll_visible : vscroll_visible;
        const int max_origin = horizontal ? hscroll_max_origin : vscroll_max_origin;
        const bool moved = (new_pos != old_pos);

        if (moved) {
            fire(horizontal ? HScrollChanged : VScrollChanged, {static_cast<int>(code), new_pos});
            if (!IsWindow(window))
                return 0;
        }
        if (!horizontal && has_scroll && new_pos >= max_origin) {
            const bool reached_bottom =
                (old_pos < old_max && moved) ||
                downward_intent ||
                ((code == SB_THUMBPOSITION || code == SB_THUMBTRACK) && old_pos < max_origin);
            if (reached_bottom)
                fire(ScrolledToBottom);
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        end_edit(true);
        SetFocus(window);
        bool bar_horizontal = false;
        const int part = scroll_part_at(point, bar_horizontal);
        if (part) {
            const auto geom = scroll_geometry(bar_horizontal);
            int &axis = bar_horizontal ? first_visible.col : first_visible.row;
            const int page_step = std::max(1, geom.page - 1);
            if (part == 1) {
                axis -= 1;
            } else if (part == 4) {
                axis += 1;
            } else if (part == 2) {
                const int coordinate = bar_horizontal ? point.x : point.y;
                const int thumb_begin = bar_horizontal ? geom.thumb.left : geom.thumb.top;
                axis += coordinate < thumb_begin ? -page_step : page_step;
            } else {
                scroll_drag_active = true;
                scroll_drag_horizontal = bar_horizontal;
                scroll_drag_offset = bar_horizontal ? point.x - geom.thumb.left : point.y - geom.thumb.top;
                SetCapture(window);
                return 0;
            }
            end_edit(true);
            scrollbar(true);
            redraw();
            return 0;
        }
        const auto p = hit(point);
        if (!valid(p))
            return 0;
        auto bounds = cell_rect(p);
        const bool col_resize = p.row < fixed_rows() && num(IsResizeWidth) && std::abs(point.x - bounds.right) <= 4;
        const bool row_resize = p.col < fixed_cols() && num(IsResizeHeight) && std::abs(point.y - bounds.bottom) <= 4;
        if (msg == WM_LBUTTONDOWN && (col_resize || row_resize)) {
            resizing = true;
            resize_horizontal = col_resize;
            resize_index = col_resize ? p.col : p.row;
            resize_initial = col_resize ? widths[p.col] : heights[p.row];
            resize_start = col_resize ? point.x : point.y;
            SetCapture(window);
            return 0;
        }
        if (fixed(p)) {
            fire(msg == WM_LBUTTONDBLCLK ? HeaderDoubleClick : HeaderClick, {p.row, p.col});
            if (num(ProcessClickFixed))
                set_caret({p.row < fixed_rows() ? fixed_rows() : p.row,
                           p.col < fixed_cols() ? fixed_cols() : p.col});
        } else {
            const int control_index = control_hit(p, point);
            if (control_index >= 0) {
                // 组件点击同样移动光标，否则随后的「被单击」事件会带着上一个单元格的行列号。
                set_caret(p);
                // 按下只记录状态并画按下态，真正的切换与事件在松开时触发（和标准按钮一致）。
                set_pressed_control(p, control_index);
                SetCapture(window);
                return 0;
            }
            set_caret(p);
            if (msg == WM_LBUTTONDBLCLK)
                begin_edit();
            else if (num(CanSelection))
                SetCapture(window);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (scroll_drag_active) {
            const POINT drag{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            const auto geom = scroll_geometry(scroll_drag_horizontal);
            if (geom.ok) {
                const int span = scroll_drag_horizontal ? geom.track.right - geom.track.left
                                                        : geom.track.bottom - geom.track.top;
                const int thumb = scroll_drag_horizontal ? geom.thumb.right - geom.thumb.left
                                                         : geom.thumb.bottom - geom.thumb.top;
                const int track_span = span - thumb;
                if (track_span > 0) {
                    const int coordinate = scroll_drag_horizontal ? drag.x : drag.y;
                    const int origin = scroll_drag_horizontal ? geom.track.left : geom.track.top;
                    const int offset = std::clamp(coordinate - origin - scroll_drag_offset, 0, track_span);
                    const int steps = std::max(1, geom.total - geom.page);
                    const int position = geom.first + offset * steps / track_span;
                    auto &axis = scroll_drag_horizontal ? first_visible.col : first_visible.row;
                    if (axis != position) {
                        end_edit(true);
                        axis = position;
                        scrollbar(true);
                        redraw();
                    }
                }
            }
            return 0;
        }
        if (GetCapture() == window && (wp & MK_LBUTTON)) {
            POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            if (resizing) {
                int distance = (resize_horizontal ? point.x : point.y) - resize_start;
                set_extent(resize_index, std::max(0, resize_initial + distance), resize_horizontal);
            } else if (num(CanSelection) && valid(caret)) {
                auto p = hit(point);
                if (valid(p)) {
                    if (num(SelectRow))
                        select({{std::min(caret.row, p.row), 0}, {std::max(caret.row, p.row), cols() - 1}});
                    else
                        select({{std::min(caret.row, p.row), std::min(caret.col, p.col)},
                                {std::max(caret.row, p.row), std::max(caret.col, p.col)}});
                }
            }
            return 0;
        }
        {
            // 悬停高亮：鼠标移到单元格内组件上时给出可点击的视觉反馈。
            const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            const auto p = hit(point);
            const int index = valid(p) ? control_hit(p, point) : -1;
            set_hot_control(index >= 0 ? p : Position{-1, -1}, index);
        }
        return {};
    case WM_LBUTTONUP: {
        if (scroll_drag_active) {
            scroll_drag_active = false;
            if (GetCapture() == window)
                ReleaseCapture();
            scrollbar(true);
            redraw();
            return 0;
        }
        if (pressed_control_index >= 0) {
            const Position pressed = pressed_control;
            const int index = pressed_control_index;
            const POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            set_pressed_control({-1, -1}, -1);
            if (GetCapture() == window)
                ReleaseCapture();
            const auto target = hit(point);
            const bool inside = valid(target) && target == pressed && control_hit(pressed, point) == index;
            if (inside && valid(pressed) && index >= 0 &&
                index < static_cast<int>(read_cell(pressed).controls.size())) {
                auto &list = cell(pressed).controls;
                auto &control = list[static_cast<std::size_t>(index)];
                const int control_id = control.id;
                if (control.kind == ControlKind::Progress) {
                    // 进度条没有选中状态，仅触发事件。
                } else if (control.kind == ControlKind::Radio) {
                    for (auto &item : list)
                        if (item.kind == ControlKind::Radio)
                            item.checked = false;
                    control.checked = true;
                } else {
                    control.checked = !control.checked;
                }
                start_flash(pressed, index);
                fire(ButtonClicked, {pressed.row, pressed.col, index, control_id});
                if (!IsWindow(window))
                    return 0;
            }
            redraw();
            return 0;
        }
        if (GetCapture() == window)
            ReleaseCapture();
        if (std::exchange(resizing, false)) {
            fire(resize_horizontal ? WidthChanged : HeightChanged, {resize_index});
            return 0;
        }
        auto p = hit({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        if (valid(p) && caret == p && editable(p) &&
            (type(p) == CellType::Check || type(p) == CellType::List))
            begin_edit();
        fire(Clicked, {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
        return 0;
    }
    case WM_KEYDOWN: {
        const bool control = GetKeyState(VK_CONTROL) < 0;
        if (editor && (wp == VK_RETURN || wp == VK_TAB || wp == VK_ESCAPE)) {
            const bool save = wp != VK_ESCAPE;
            const Position edited = editing;
            end_edit(save);
            if (!IsWindow(window))
                return 0;
            SetFocus(window);
            if (wp == VK_TAB) {
                const Position next{edited.row, edited.col + (GetKeyState(VK_SHIFT) < 0 ? -1 : 1)};
                if (valid(next))
                    set_caret(next);
            }
            return 0;
        }
        if (control && (wp == 'C' || wp == 'X' || wp == 'V')) {
            clipboard(wp == 'X' ? 0 : wp == 'C' ? 1 : 2);
            return 0;
        }
        if (keydown_depth > 0 && caret_api_seq != keydown_start_caret_seq &&
            (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN)) {
            return 0;
        }
        Position next = valid(caret) ? caret : Position{fixed_rows(), fixed_cols()};
        switch (wp) {
        case VK_LEFT: --next.col; break;
        case VK_RIGHT: ++next.col; break;
        case VK_UP: --next.row; break;
        case VK_DOWN: ++next.row; break;
        case VK_TAB: next.col += GetKeyState(VK_SHIFT) < 0 ? -1 : 1; break;
        case VK_RETURN:
            if (num(EnterFunction) == 0)
                begin_edit();
            else if (num(EnterFunction) == 1)
                set_caret({next.row, next.col + 1});
            else if (num(EnterFunction) == 2)
                set_caret({next.row + 1, next.col});
            return 0;
        case VK_F2: begin_edit(); return 0;
        case VK_DELETE: if (editable(caret)) write_text(caret, {}); return 0;
        default: return {};
        }
        if (valid(next))
            set_caret(next);
        return 0;
    }
    case WM_CHAR:
        if (wp >= 32 && wp != 127 && !editor && GetKeyState(VK_CONTROL) >= 0) {
            begin_edit(static_cast<wchar_t>(wp));
            return 0;
        }
        return {};
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
        if (editor && reinterpret_cast<HWND>(lp) == editor && edit_brush) {
            auto dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, edit_fg);
            SetBkColor(dc, edit_bg);
            return reinterpret_cast<LRESULT>(edit_brush);
        }
        return {};
    case WM_COMMAND:
        if (editor && reinterpret_cast<HWND>(lp) == editor) {
            auto code = HIWORD(wp);
            if (code == EN_KILLFOCUS || code == CBN_KILLFOCUS) {
                end_edit(true);
            } else if (code == CBN_SELCHANGE && ready && !id.design) {
                const auto index = SendMessageW(editor, CB_GETCURSEL, 0, 0);
                if (index != CB_ERR && valid(editing) && index < static_cast<LRESULT>(columns[editing.col].choices.size())) {
                    auto text = edk::os::from_wide(columns[editing.col].choices[index]);
                    abi::event_notify2 event{};
                    event.m_dwFormId = id.form;
                    event.m_dwUnitId = id.unit;
                    event.m_nEventIndex = ComboSelection;
                    event.m_nArgCount = 3;
                    event.m_arg[0].m_inf.m_dtDataType = event.m_arg[1].m_inf.m_dtDataType = abi::sdt_int;
                    event.m_arg[0].m_inf.m_int = editing.row;
                    event.m_arg[1].m_inf.m_int = editing.col;
                    event.m_arg[2].m_inf.m_dtDataType = abi::sdt_text;
                    event.m_arg[2].m_inf.m_pText = text.data();
                    edk::host::notify(abi::NotifySys::NrsEventNotify2, abi::NotifyPtr(&event));
                }
            }
        }
        return {};
    }
    return {};
}

} // namespace egrid
