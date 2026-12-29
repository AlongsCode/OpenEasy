#include "calendar_control.hpp"

#include <windowsx.h>

namespace cncalendar {
using namespace calendar_dates;

namespace {

constexpr int year_combo = 1019, month_combo = 1020;
constexpr int first_combo_year = 1902, last_combo_year = 2047;
constexpr int header_height = 30, weekday_height = 20, footer_height = 20;
constexpr UINT dispatch_event = WM_APP + 1;

// 原版农历日期支持库（CnCalendar）的配色方案。
constexpr COLORREF header_bg_color = RGB(134, 138, 183);
constexpr COLORREF header_text_color = RGB(255, 255, 255);
constexpr COLORREF bar_bg_color = RGB(41, 109, 180);
constexpr COLORREF weekday_text_color = RGB(255, 255, 255);
constexpr COLORREF weekend_text_color = RGB(0, 255, 255);
constexpr COLORREF cell_bg_color = RGB(255, 250, 192);
constexpr COLORREF outside_bg_color = RGB(212, 216, 215);
constexpr COLORREF selected_bg_color = RGB(143, 234, 122);
constexpr COLORREF hovered_bg_color = bar_bg_color;
constexpr COLORREF hovered_text_color = RGB(255, 255, 255);
constexpr COLORREF lunar_text_color = RGB(255, 0, 0);
constexpr COLORREF selected_lunar_text_color = RGB(0, 0, 255);
constexpr COLORREF solar_text_color = RGB(0, 0, 0);
constexpr COLORREF border_color = RGB(0, 0, 255);
constexpr COLORREF footer_text_color = RGB(255, 255, 255);

constexpr std::wstring_view solar_month_names[] = {
    L"一月", L"二月", L"三月", L"四月", L"五月", L"六月",
    L"七月", L"八月", L"九月", L"十月", L"十一月", L"十二月",
};

RECT client(HWND hwnd) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    return rect;
}

RECT grid_rect(RECT rect, bool header) {
    rect.top = std::min<LONG>(rect.bottom, rect.top + weekday_height + (header ? header_height : 0));
    rect.bottom = std::max(rect.top, rect.bottom - footer_height);
    return rect;
}

LONG column_x(RECT grid, int column) {
    const LONG span = std::max<LONG>(0, grid.right - grid.left - 1);
    return grid.left + span * column / 7;
}

LONG row_y(RECT grid, int row) {
    const LONG span = std::max<LONG>(0, grid.bottom - grid.top);
    return grid.top + span * row / 6;
}

RECT cell_rect(RECT grid, int index) {
    const int row = index / 7, column = index % 7;
    return {column_x(grid, column), row_y(grid, row), column_x(grid, column + 1), row_y(grid, row + 1)};
}

void fill_solid(HDC dc, RECT rect, COLORREF color) {
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return;
    SetBkColor(dc, color);
    ExtTextOutW(dc, 0, 0, ETO_OPAQUE, &rect, nullptr, 0, nullptr);
}

void draw_line(HDC dc, LONG x1, LONG y1, LONG x2, LONG y2) {
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
}

void draw_text(HDC dc, std::wstring_view text, RECT rect, UINT flags) {
    if (!text.empty() && rect.right > rect.left && rect.bottom > rect.top)
        DrawTextW(dc, text.data(), static_cast<int>(text.size()), &rect, flags | DT_NOPREFIX);
}

void add_combo(HWND combo, const std::wstring& name, int value) {
    auto index = SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
    if (index >= 0)
        SendMessageW(combo, CB_SETITEMDATA, index, value);
}

bool select_combo(HWND combo, int value) {
    const auto count = SendMessageW(combo, CB_GETCOUNT, 0, 0);
    for (LRESULT index = 0; index < count; ++index) {
        if (SendMessageW(combo, CB_GETITEMDATA, index, 0) == value) {
            SendMessageW(combo, CB_SETCURSEL, index, 0);
            return true;
        }
    }
    SendMessageW(combo, CB_SETCURSEL, -1, 0);
    return false;
}

int combo_value(HWND combo) {
    const auto index = SendMessageW(combo, CB_GETCURSEL, 0, 0);
    return index == CB_ERR ? 0 : static_cast<int>(SendMessageW(combo, CB_GETITEMDATA, index, 0));
}

} // namespace

void CalendarControl::create_header(HWND host) {
    const auto make_combo = [host](int id, int left, int width) {
        HWND combo = CreateWindowExW(0, WC_COMBOBOXW, L"", WS_TABSTOP | WS_CHILD | WS_VSCROLL | CBS_DROPDOWNLIST,
            left, 4, width, 250, host, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        if (!combo)
            throw std::runtime_error("无法创建农历年月选择框");
        SendMessageW(combo, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), FALSE);
        return combo;
    };
    years_ = make_combo(year_combo, 4, 101);
    months_ = make_combo(month_combo, 109, 60);
    listed_year_ = 0;
    update_header();
}

void CalendarControl::update_header() {
    if (!years_ || !months_)
        return;
    const bool solar = solar_view();
    const bool new_mode = !listed_year_ || solar != listed_solar_;
    const auto lunar = *to_lunar(date_);
    const int year = solar ? date_.year : lunar.year;
    const int month = solar ? date_.month : (lunar.leap ? -lunar.month : lunar.month);
    if (new_mode) {
        SendMessageW(years_, CB_RESETCONTENT, 0, 0);
        for (int current = first_combo_year; current <= last_combo_year; ++current) {
            auto label = solar ? L"公历 " + std::to_wstring(current) + L" 年"
                : format_date(ole_date({current, 5, 1}, 23, 59, 59), L"%Y(%S)-%y");
            add_combo(years_, label, current);
        }
    }
    if (new_mode || year != listed_year_) {
        SendMessageW(months_, CB_RESETCONTENT, 0, 0);
        const auto leap = solar ? 0 : leap_month(year);
        for (int current = 1; current <= 12; ++current) {
            add_combo(months_, solar ? std::wstring{solar_month_names[current - 1]} : lunar_month_text(current, false), current);
            if (current == leap)
                add_combo(months_, lunar_month_text(current, true), -current);
        }
    }
    listed_year_ = year;
    listed_solar_ = solar;
    select_combo(years_, year);
    select_combo(months_, month);
    const int visible = !month_view() || saved_.show_header ? SW_SHOWNA : SW_HIDE;
    ShowWindow(years_, visible);
    ShowWindow(months_, visible);
}

void CalendarControl::choose_period() {
    const int year = combo_value(years_);
    int month = combo_value(months_);
    if (!year || !month)
        return;
    if (solar_view()) {
        auto next = Date{year, month, std::min(date_.day, month_days(year, month))};
        if (!set_live_date(next))
            update_header();
    } else {
        if (month < 0 && leap_month(year) != -month)
            month = -month;
        const auto lunar = *to_lunar(date_);
        const int days = lunar_month_days(year, std::abs(month), month < 0);
        const auto next = from_lunar({year, std::abs(month), std::min(lunar.day, days), month < 0});
        if (!next || !set_live_date(*next))
            update_header();
    }
}

std::array<CalendarControl::Cell, 42> CalendarControl::month_cells() const {
    const bool solar = solar_view();
    const auto selected = *to_lunar(date_);
    const Date first = solar ? Date{date_.year, date_.month, 1}
        : *from_lunar({selected.year, selected.month, 1, selected.leap});
    const int lead = weekday(first) - 1;
    std::array<Cell, 42> cells{};
    for (int i = 0; i < static_cast<int>(cells.size()); ++i) {
        if (auto day = add_days(first, i - lead)) {
            const auto lunar = to_lunar(*day);
            const bool current = solar ? day->year == date_.year && day->month == date_.month
                : lunar && lunar->year == selected.year && lunar->month == selected.month && lunar->leap == selected.leap;
            cells[i] = {*day, lunar.value_or(LunarDate{}), current && lunar.has_value()};
        }
    }
    return cells;
}

std::optional<CalendarControl::Cell> CalendarControl::hit_date(HWND host, LPARAM position) const {
    const RECT grid = grid_rect(client(host), !month_view() || saved_.show_header);
    const POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
    if (!PtInRect(&grid, point))
        return {};
    const auto cells = month_cells();
    for (int index = 0; index < static_cast<int>(cells.size()); ++index) {
        const RECT rect = cell_rect(grid, index);
        if (cells[index].current_month && PtInRect(&rect, point))
            return cells[index];
    }
    return {};
}

Reply CalendarControl::calendar_message(HWND host, UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_PAINT: paint_calendar(host); return 0;
    case WM_PRINTCLIENT: paint_calendar(host, reinterpret_cast<HDC>(w)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: InvalidateRect(host, nullptr, FALSE); return 0;
    case WM_COMMAND:
        if (ready && !id.design && HIWORD(w) == CBN_SELCHANGE &&
            (LOWORD(w) == year_combo || LOWORD(w) == month_combo)) {
            choose_period();
            return 0;
        }
        break;
    case WM_MOUSEMOVE:
        if (ready && !id.design) {
            const auto hit = hit_date(host, l);
            const auto next = hit ? std::optional(hit->day) : std::nullopt;
            if (hovered_ != next) {
                TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, host, 0};
                TrackMouseEvent(&track);
                hovered_ = next;
                if (!month_view())
                    InvalidateRect(host, nullptr, FALSE);
                if (hit)
                    send_event(1, hit->lunar);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        if (hovered_) {
            hovered_.reset();
            if (!month_view())
                InvalidateRect(host, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (ready && !id.design && IsWindowEnabled(host)) {
            if (month_view())
                SetFocus(host);
            const auto hit = hit_date(host, l);
            pressed_day_ = hit ? std::optional(hit->day) : std::nullopt;
        }
        return 0;
    case WM_LBUTTONUP:
        if (ready && !id.design && IsWindowEnabled(host)) {
            const auto down = std::exchange(pressed_day_, std::nullopt);
            if (auto hit = hit_date(host, l); hit && down == hit->day && set_date(hit->day))
                PostMessageW(window, dispatch_event, 0, 0);
        }
        return 0;
    case WM_CANCELMODE:
    case WM_CAPTURECHANGED:
        pressed_day_.reset();
        break;
    case WM_RBUTTONUP:
        if (ready && !id.design && month_view() && IsWindowEnabled(host)) {
            if (auto hit = hit_date(host, l))
                send_event(3, hit->lunar);
        }
        return 0;
    case WM_KEYDOWN:
        if (!ready || id.design)
            return {};
        switch (w) {
        case VK_ESCAPE:
            if (popup_)
                close_popup();
            return 0;
        case VK_RETURN:
            if (popup_ && set_date(date_))
                PostMessageW(window, dispatch_event, 0, 0);
            return 0;
        case VK_LEFT: increase(-1); return 0;
        case VK_RIGHT: increase(1); return 0;
        case VK_UP: increase(-7); return 0;
        case VK_DOWN: increase(7); return 0;
        default: break;
        }
        break;
    default: break;
    }
    return {};
}

void CalendarControl::paint_date_box(HDC target) {
    const auto text = date_caption();
    PAINTSTRUCT paint{};
    HDC dc = target ? target : BeginPaint(window, &paint);
    if (!dc)
        return;
    const int saved_dc = SaveDC(dc);
    RECT bounds = client(window);
    FillRect(dc, &bounds, GetSysColorBrush(COLOR_WINDOW));
    bounds.left += 3;
    bounds.right = std::max(bounds.left, bounds.right - 24);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(IsWindowEnabled(window) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
    draw_text(dc, text, bounds, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    if (saved_dc)
        RestoreDC(dc, saved_dc);
    if (!target)
        EndPaint(window, &paint);
}

void CalendarControl::paint_calendar(HWND host, HDC target) {
    constexpr std::wstring_view long_weekdays[] = {
        L"星期一", L"星期二", L"星期三", L"星期四", L"星期五", L"星期六", L"星期日",
    };
    constexpr std::wstring_view short_weekdays[] = {L"一", L"二", L"三", L"四", L"五", L"六", L"日"};

    RECT bounds = client(host);
    PAINTSTRUCT paint{};
    HDC screen = target ? target : BeginPaint(host, &paint);
    if (!screen)
        return;
    if (bounds.right <= 0 || bounds.bottom <= 0) {
        if (!target)
            EndPaint(host, &paint);
        return;
    }

    const auto cells = month_cells();
    const auto caption = date_caption();
    const bool header = !month_view() || saved_.show_header;
    const LONG header_bottom = header ? std::min<LONG>(header_height, bounds.bottom) : 0;
    RECT grid = grid_rect(bounds, header);

    HDC buffer = target ? nullptr : CreateCompatibleDC(screen);
    HBITMAP bitmap = buffer ? CreateCompatibleBitmap(screen, bounds.right, bounds.bottom) : nullptr;
    HGDIOBJ old_bitmap = bitmap ? SelectObject(buffer, bitmap) : nullptr;
    HDC dc = old_bitmap ? buffer : screen;
    const int saved_dc = SaveDC(dc);

    fill_solid(dc, bounds, outside_bg_color);
    SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    constexpr auto center = DT_CENTER | DT_VCENTER | DT_SINGLELINE;

    if (header) {
        const RECT top_bar{0, 0, bounds.right, header_bottom};
        fill_solid(dc, top_bar, header_bg_color);
        const RECT title_rect{174, 0, std::max<LONG>(174, bounds.right - 6), header_bottom};
        SetTextColor(dc, header_text_color);
        const auto status = (!month_view() && hovered_)
            ? format_date(ole_date(*hovered_, 23, 59, 59), edk::os::to_wide(saved_.format))
            : caption;
        draw_text(dc, status, title_rect, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    const RECT heading{0, header_bottom, bounds.right, grid.top};
    fill_solid(dc, heading, bar_bg_color);
    const bool use_long_weekday = (bounds.right / 7) >= 40;
    const auto& weekdays = use_long_weekday ? long_weekdays : short_weekdays;
    for (int column = 0; column < 7; ++column) {
        const auto cell = cell_rect(grid, column);
        SetTextColor(dc, column >= 5 ? weekend_text_color : weekday_text_color);
        draw_text(dc, weekdays[column], {cell.left, heading.top + 1, cell.right, heading.bottom}, center);
    }

    std::wstring footer_terms;
    for (int index = 0; index < static_cast<int>(cells.size()); ++index) {
        const auto& cell = cells[index];
        const RECT rect = cell_rect(grid, index);
        const bool chosen = cell.day == date_;
        const bool hovered = !month_view() && !chosen && hovered_ == cell.day;
        const COLORREF bg = chosen ? selected_bg_color
            : hovered ? hovered_bg_color
            : cell.current_month ? cell_bg_color
            : outside_bg_color;
        fill_solid(dc, rect, bg);

        if (!cell.day.day)
            continue;

        if (cell.current_month && cell.lunar.day > 0) {
            if (const auto term = solar_term_text(cell.day); !term.empty()) {
                if (!footer_terms.empty())
                    footer_terms.append(L"  ");
                footer_terms.append(lunar_day_text(cell.lunar.day));
                footer_terms.append(term);
            }
        }

        const std::wstring lunar_text = cell.lunar.day == 1
            ? lunar_month_text(cell.lunar.month, cell.lunar.leap)
            : lunar_day_text(cell.lunar.day);
        const std::wstring solar_text = cell.day.day == 1
            ? std::to_wstring(cell.day.month) + L"." + std::to_wstring(cell.day.day)
            : std::to_wstring(cell.day.day);

        const RECT inner{rect.left + 1, rect.top + 1, rect.right, rect.bottom};
        if (inner.bottom - inner.top >= 22) {
            const LONG split = inner.top + (inner.bottom - inner.top + 1) / 2;
            SetTextColor(dc, hovered ? hovered_text_color : chosen ? selected_lunar_text_color : lunar_text_color);
            draw_text(dc, lunar_text, {inner.left, inner.top, inner.right, split}, center | DT_END_ELLIPSIS);
            SetTextColor(dc, hovered ? hovered_text_color : solar_text_color);
            draw_text(dc, solar_text, {inner.left, split, inner.right, inner.bottom}, center);
        } else {
            SetTextColor(dc, hovered ? hovered_text_color : chosen ? selected_lunar_text_color : solar_text_color);
            draw_text(dc, solar_view() ? solar_text : lunar_text, inner, center);
        }
    }

    const RECT footer_bg{0, grid.bottom, bounds.right, bounds.bottom};
    fill_solid(dc, footer_bg, bar_bg_color);
    const RECT footer_text_rect{
        5, grid.bottom + 1,
        std::max<LONG>(5, bounds.right - 5),
        std::max<LONG>(grid.bottom + 1, bounds.bottom - 1),
    };
    SetTextColor(dc, footer_text_color);
    draw_text(dc, footer_terms, footer_text_rect, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    HPEN border_pen = CreatePen(PS_SOLID, 1, border_color);
    if (border_pen) {
        SelectObject(dc, border_pen);
        const LONG right_edge = bounds.right - 1;
        const LONG bottom_edge = bounds.bottom - 1;
        // 星期栏、日期网格和底部节气栏的外框线。
        draw_line(dc, 0, header_bottom, bounds.right, header_bottom);
        draw_line(dc, 0, bottom_edge, bounds.right, bottom_edge);
        draw_line(dc, 0, header_bottom, 0, bounds.bottom);
        draw_line(dc, right_edge, header_bottom, right_edge, bounds.bottom);
        // 星期栏底线、网格横线、底部节气栏顶线。
        for (int row = 0; row <= 6; ++row) {
            const LONG y = row_y(grid, row);
            draw_line(dc, 0, y, bounds.right, y);
        }
        // 网格内部竖线。
        for (int column = 1; column < 7; ++column) {
            const LONG x = column_x(grid, column);
            draw_line(dc, x, grid.top, x, grid.bottom + 1);
        }
    }

    if (saved_dc)
        RestoreDC(dc, saved_dc);
    if (border_pen)
        DeleteObject(border_pen);
    if (old_bitmap) {
        BitBlt(screen, 0, 0, bounds.right, bounds.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, old_bitmap);
    }
    if (bitmap)
        DeleteObject(bitmap);
    if (buffer)
        DeleteDC(buffer);
    if (!target)
        EndPaint(host, &paint);
}

} // namespace cncalendar
