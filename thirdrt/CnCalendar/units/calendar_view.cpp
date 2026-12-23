#include "calendar_control.hpp"

#include <windowsx.h>

namespace cncalendar {
using namespace calendar_dates;

namespace {

constexpr int year_combo = 1019, month_combo = 1020;
constexpr int first_combo_year = 1902, last_combo_year = 2047;
constexpr int header_height = 26, weekday_height = 24, footer_height = 23;
constexpr UINT dispatch_event = WM_APP + 1;

RECT client(HWND hwnd) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    return rect;
}

RECT grid_rect(RECT rect, bool header) {
    rect.top += weekday_height + (header ? header_height : 0);
    rect.bottom = std::max(rect.top, rect.bottom - footer_height);
    return rect;
}

RECT cell_rect(RECT grid, int index) {
    const int row = index / 7, column = index % 7;
    const LONG width = grid.right - grid.left, height = grid.bottom - grid.top;
    return {grid.left + width * column / 7, grid.top + height * row / 6,
        grid.left + width * (column + 1) / 7, grid.top + height * (row + 1) / 6};
}

void draw_text(HDC dc, std::wstring_view text, RECT rect, UINT flags) {
    if (!text.empty())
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
            left, 2, width, 250, host, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        if (!combo)
            throw std::runtime_error("无法创建农历年月选择框");
        SendMessageW(combo, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), FALSE);
        return combo;
    };
    years_ = make_combo(year_combo, 4, 101);
    months_ = make_combo(month_combo, 109, 72);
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
            add_combo(months_, solar ? std::to_wstring(current) + L"月" : lunar_month_text(current, false), current);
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
                InvalidateRect(host, nullptr, FALSE);
                if (hit)
                    send_event(1, hit->lunar);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        hovered_.reset();
        InvalidateRect(host, nullptr, FALSE);
        return 0;
    case WM_LBUTTONUP:
        if (ready && !id.design && IsWindowEnabled(host)) {
            if (auto hit = hit_date(host, l); hit && set_date(hit->day))
                PostMessageW(window, dispatch_event, 0, 0);
        }
        return 0;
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

void CalendarControl::paint_date_box() {
    const auto text = date_caption();
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT bounds = client(window);
    FillRect(dc, &bounds, GetSysColorBrush(COLOR_WINDOW));
    bounds.left += 3;
    bounds.right = std::max(bounds.left, bounds.right - 24);
    auto old_font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(IsWindowEnabled(window) ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
    draw_text(dc, text, bounds, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    SelectObject(dc, old_font);
    EndPaint(window, &paint);
}

void CalendarControl::paint_calendar(HWND host) {
    constexpr std::wstring_view weekdays[] = {L"一", L"二", L"三", L"四", L"五", L"六", L"日"};
    const auto cells = month_cells();
    const auto caption = date_caption();
    RECT bounds = client(host);
    const bool header = !month_view() || saved_.show_header;
    RECT grid = grid_rect(bounds, header);
    PAINTSTRUCT paint{};
    HDC screen = BeginPaint(host, &paint);
    HDC buffer = CreateCompatibleDC(screen);
    HBITMAP bitmap = buffer ? CreateCompatibleBitmap(screen, bounds.right, bounds.bottom) : nullptr;
    HGDIOBJ old_bitmap = bitmap ? SelectObject(buffer, bitmap) : nullptr;
    HDC dc = old_bitmap ? buffer : screen;
    FillRect(dc, &bounds, GetSysColorBrush(COLOR_WINDOW));
    auto old_font = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
    SetBkMode(dc, TRANSPARENT);
    constexpr auto center = DT_CENTER | DT_VCENTER | DT_SINGLELINE;

    const RECT heading{0, header ? header_height : 0, bounds.right, grid.top};
    FillRect(dc, &heading, GetSysColorBrush(COLOR_BTNFACE));
    SetTextColor(dc, GetSysColor(COLOR_BTNTEXT));
    for (int column = 0; column < 7; ++column) {
        const auto cell = cell_rect(grid, column);
        draw_text(dc, weekdays[column], {cell.left, heading.top, cell.right, heading.bottom}, center);
    }

    for (int index = 0; index < static_cast<int>(cells.size()); ++index) {
        const auto& cell = cells[index];
        RECT rect = cell_rect(grid, index);
        const bool chosen = cell.day == date_;
        if (chosen)
            FillRect(dc, &rect, GetSysColorBrush(COLOR_HIGHLIGHT));
        else if (hovered_ == cell.day)
            FillRect(dc, &rect, GetSysColorBrush(COLOR_BTNFACE));
        FrameRect(dc, &rect, GetSysColorBrush(COLOR_3DLIGHT));
        if (!cell.day.day)
            continue;
        SetTextColor(dc, GetSysColor(chosen ? COLOR_HIGHLIGHTTEXT : cell.current_month ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
        const auto main_text = std::to_wstring(solar_view() ? cell.day.day : cell.lunar.day);
        if (rect.bottom - rect.top >= 26) {
            const LONG split = (rect.top + rect.bottom) / 2;
            draw_text(dc, main_text, {rect.left, rect.top, rect.right, split}, center);
            auto term = solar_term_text(cell.day);
            std::wstring caption = term.empty()
                ? solar_view() ? (cell.lunar.day == 1 ? lunar_month_text(cell.lunar.month, cell.lunar.leap)
                    : lunar_day_text(cell.lunar.day))
                    : std::to_wstring(cell.day.month) + L"-" + std::to_wstring(cell.day.day)
                : std::wstring(term);
            draw_text(dc, caption, {rect.left, split, rect.right, rect.bottom}, center | DT_END_ELLIPSIS);
        } else {
            draw_text(dc, main_text, rect, center);
        }
    }

    RECT footer{4, grid.bottom, bounds.right - 4, bounds.bottom};
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    const auto status = hovered_ ? format_date(ole_date(*hovered_, 23, 59, 59), edk::os::to_wide(saved_.format)) : caption;
    draw_text(dc, status, footer, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    SelectObject(dc, old_font);
    if (old_bitmap) {
        BitBlt(screen, 0, 0, bounds.right, bounds.bottom, buffer, 0, 0, SRCCOPY);
        SelectObject(buffer, old_bitmap);
    }
    if (bitmap)
        DeleteObject(bitmap);
    if (buffer)
        DeleteDC(buffer);
    EndPaint(host, &paint);
}

} // namespace cncalendar
