#include "calendar_control.hpp"
#include "components.hpp"

#pragma comment(lib, "comctl32")
#pragma comment(lib, "oleaut32")

namespace cncalendar {
using namespace calendar_dates;

namespace {

enum Property {
    CivilDate, LunarYear, LunarMonth, LunarDay, LeapMonth, MainView,
    LunarYearText, LunarMonthText, LunarDayText, ZodiacText, SolarTermText,
    Weekday, LunarMonthDays, LunarYearDays, FormatText = 17, DateText, ShowHeader = 21,
};

constexpr wchar_t date_class[] = L"CnCalendarDateBox";
constexpr wchar_t month_class[] = L"CnCalendarMonthView";
constexpr wchar_t popup_class[] = L"CnCalendarPopup";
constexpr int date_button = 1980;
constexpr UINT dispatch_event = WM_APP + 1;
constexpr int selected_event = 0, opened_event = 2, closed_event = 3;
constexpr int date_changed_event = 4, month_changed_event = 2;

void register_class(LPCWSTR name, WNDPROC procedure) {
    WNDCLASSW cls{};
    cls.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    cls.lpfnWndProc = procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = name;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        throw std::runtime_error("无法注册农历日期控件");
}

std::int32_t EDK_WINAPI notify_date_unit(abi::NotifyUnit code, abi::notify_param_t width, abi::notify_param_t height) {
    if (code != abi::NotifyUnit::GetCreateSizeInDesigner || !width || !height)
        return 0;
    *reinterpret_cast<int*>(width) = 220;
    *reinterpret_cast<int*>(height) = 24;
    return 1;
}

abi::bool_t EDK_WINAPI customize(abi::hunit_t, int, abi::bool_t*, void*) {
    return FALSE;
}

struct DateBox : CalendarControl {
    DateBox() : CalendarControl(ControlKind::Date) {}
};

struct MonthView : CalendarControl {
    MonthView() : CalendarControl(ControlKind::Month) {}
};

} // namespace

CalendarControl::CalendarControl(ControlKind kind)
    : Unit({0.0, 0, 0, 0, 0, 0, std::string{}, std::string{}, std::string{}, std::string{}, std::string{},
            0, 0, 0, 0, 0, 0, std::string{}, std::string{}, 0, 0, 1}),
      kind_(kind), date_(today()) {
    if (!to_lunar(date_))
        date_ = last_date;
    saved_.date = ole_date(date_);
}

LPCWSTR CalendarControl::window_class() const {
    LPCWSTR name = month_view() ? month_class : date_class;
    register_class(name, DefWindowProcW);
    return name;
}
DWORD CalendarControl::style() { return WS_TABSTOP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN; }
DWORD CalendarControl::ex_style() { return month_view() ? 0 : WS_EX_CLIENTEDGE; }

void CalendarControl::archive(edk::archive_reader* in, edk::archive_writer* out) {
    if (in)
        load_properties(*in, kind_, saved_);
    else
        save_properties(*out, kind_, saved_);
}

void CalendarControl::convert(abi::pfn_cnv_t fn, intptr_t data) {
    convert_string(saved_.format, fn, data);
}

void CalendarControl::apply(int property) {
    if (property == -1) {
        const auto restored = civil_date(saved_.date);
        if (restored && to_lunar(*restored))
            date_ = *restored;
        if (month_view()) {
            create_header(window);
        } else {
            button_ = CreateWindowExW(0, L"BUTTON", L"...", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(date_button)), GetModuleHandleW(nullptr), nullptr);
            if (!button_ || !SetWindowSubclass(button_, button_proc, 1, reinterpret_cast<DWORD_PTR>(this)))
                throw std::runtime_error("无法创建农历日期框按钮");
            EnableWindow(button_, IsWindowEnabled(window));
            SendMessageW(button_, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), FALSE);
            message(WM_SIZE, 0, 0);
        }
        update_display();
        if (restored && to_lunar(*restored))
            PostMessageW(window, dispatch_event, month_view() ? month_changed_event : date_changed_event, 0);
        return;
    }

    switch (property) {
    case CivilDate:
        if (auto day = civil_date(std::get<double>(props[CivilDate]));
            day && day->year >= 1901 && day->year <= 2049) {
            saved_.date = std::get<double>(props[CivilDate]);
            set_date(*day);
        }
        return;
    case LunarYear: case LunarMonth: case LunarDay: case LeapMonth: {
        auto new_lunar = *to_lunar(date_);
        switch (property) {
        case LunarYear: new_lunar.year = num(property); break;
        case LunarMonth: new_lunar.month = num(property); break;
        case LunarDay: new_lunar.day = num(property); break;
        case LeapMonth: new_lunar.leap = num(property) != 0; break;
        }
        set_lunar(new_lunar);
        saved_.date = ole_date(date_);
        return;
    }
    case MainView: saved_.main_view = num(property); break;
    case FormatText: saved_.format = str(property); break;
    case ShowHeader: if (month_view()) saved_.show_header = num(property); break;
    default: return;
    }
    update_display();
}

void CalendarControl::snapshot(int property) {
    const auto lunar = *to_lunar(date_);
    const auto value = ole_date(date_, 23, 59, 59);
    switch (property) {
    case CivilDate: props[CivilDate] = ole_date(date_, 23, 59, 59); break;
    case LunarYear: num(property) = lunar.year; break;
    case LunarMonth: num(property) = lunar.month; break;
    case LunarDay: num(property) = lunar.day; break;
    case LeapMonth: num(property) = lunar.leap; break;
    case MainView: num(property) = saved_.main_view; break;
    case LunarYearText: str(property) = runtime_text(format_date(value, L"%Y")); break;
    case LunarMonthText: str(property) = runtime_text(lunar_month_text(lunar.month, lunar.leap)); break;
    case LunarDayText: str(property) = runtime_text(lunar_day_text(lunar.day)); break;
    case ZodiacText: str(property) = runtime_text(format_date(value, L"%S")); break;
    case SolarTermText: str(property) = runtime_text(solar_term_text(date_)); break;
    case Weekday: num(property) = weekday(date_); break;
    case LunarMonthDays: num(property) = lunar_month_days(lunar.year, lunar.month, lunar.leap); break;
    case LunarYearDays: num(property) = lunar_year_days(lunar.year); break;
    case FormatText: str(property) = saved_.format; break;
    case DateText: str(property) = runtime_text(date_caption()); break;
    case ShowHeader: num(property) = saved_.show_header; break;
    default: break;
    }
}

std::wstring CalendarControl::date_caption() const {
    return format_date(ole_date(date_, 23, 59, 59), edk::os::to_wide(saved_.format));
}

void CalendarControl::update_display() {
    const auto caption = date_caption();
    SetWindowTextW(window, caption.c_str());
    update_header();
    InvalidateRect(window, nullptr, FALSE);
    if (popup_)
        InvalidateRect(popup_, nullptr, FALSE);
}

bool CalendarControl::set_live_date(Date day) {
    if (!to_lunar(day))
        return false;
    date_ = day;
    update_display();
    return true;
}

bool CalendarControl::set_date(Date day) {
    if (!set_live_date(day))
        return false;
    PostMessageW(window, dispatch_event, month_view() ? month_changed_event : date_changed_event, 0);
    return true;
}

bool CalendarControl::set_lunar(LunarDate day) {
    auto civil = from_lunar(day);
    return civil && set_date(*civil);
}

bool CalendarControl::increase(int days) {
    auto next = add_days(date_, days);
    return next && set_date(*next);
}

void CalendarControl::send_event(int number, std::optional<LunarDate> lunar) const {
    if (!ready || id.design)
        return;
    abi::event_notify event{};
    event.m_dwFormId = id.form;
    event.m_dwUnitId = id.unit;
    event.m_nEventIndex = number;
    if (lunar) {
        event.m_nArgCount = 4;
        event.m_nArgValue[0] = lunar->year;
        event.m_nArgValue[1] = lunar->month;
        event.m_nArgValue[2] = lunar->day;
        event.m_nArgValue[3] = lunar->leap;
    }
    edk::host::notify(abi::NotifySys::NrsEventNotify, abi::NotifyPtr(&event));
}

void CalendarControl::open_popup() {
    if (month_view() || popup_ || opening_ || closing_ || id.design || !IsWindowEnabled(window))
        return;
    opening_ = true;
    send_event(opened_event);
    opening_ = false;
    if (!ready || !IsWindow(window))
        return;

    register_class(popup_class, DefWindowProcW);
    RECT anchor{};
    GetWindowRect(window, &anchor);
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor);
    constexpr int width = 369, height = 257;
    const auto& bounds = monitor.rcWork;
    const int x = std::clamp<int>(anchor.left, bounds.left, std::max<int>(bounds.left, bounds.right - width));
    const int y = anchor.bottom + height <= bounds.bottom
        ? anchor.bottom : std::max<int>(bounds.top, anchor.top - height);
    opening_date_ = date_;
    hovered_.reset();
    pressed_day_.reset();
    std::unique_ptr<HWND__, decltype(&DestroyWindow)> popup(
        CreateWindowExW(WS_EX_TOOLWINDOW, popup_class, L"选择日期",
            WS_POPUP | WS_BORDER | WS_CLIPCHILDREN, x, y, width, height, GetAncestor(window, GA_ROOT),
            nullptr, GetModuleHandleW(nullptr), nullptr), DestroyWindow);
    if (!popup || !SetWindowSubclass(popup.get(), popup_proc, 1, reinterpret_cast<DWORD_PTR>(this)))
        return;
    popup_ = popup.get();
    create_header(popup_);
    HWND shown = popup.release();
    ShowWindow(shown, SW_SHOW);
    if (popup_ == shown)
        SetFocus(shown);
}

void CalendarControl::close_popup(bool cancel) {
    if (closing_ || !popup_)
        return;
    closing_ = true;
    const HWND old = popup_;
    send_event(closed_event);
    if (ready && cancel)
        set_live_date(opening_date_);
    if (IsWindow(old))
        DestroyWindow(old);
    closing_ = false;
}

LRESULT CALLBACK CalendarControl::popup_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR key, DWORD_PTR data) {
    auto self = reinterpret_cast<CalendarControl*>(data);
    auto lifetime = find(self->window);
    try {
        switch (msg) {
        case WM_CLOSE: self->close_popup(); return 0;
        case WM_ACTIVATE:
            if (LOWORD(w) == WA_INACTIVE && !IsChild(hwnd, reinterpret_cast<HWND>(l)))
                self->close_popup();
            break;
        case WM_NCDESTROY:
            self->popup_ = self->years_ = self->months_ = nullptr;
            self->listed_year_ = 0;
            self->hovered_.reset();
            self->pressed_day_.reset();
            RemoveWindowSubclass(hwnd, popup_proc, key);
            break;
        default:
            if (auto result = self->calendar_message(hwnd, msg, w, l))
                return *result;
            break;
        }
    } catch (const std::exception& e) {
        edk::host::report_error(e.what());
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

LRESULT CALLBACK CalendarControl::button_proc(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR key, DWORD_PTR data) {
    auto self = reinterpret_cast<CalendarControl*>(data);
    if (msg == WM_NCDESTROY) {
        self->button_ = nullptr;
        RemoveWindowSubclass(hwnd, button_proc, key);
    } else if (msg == WM_SETFOCUS || msg == WM_KILLFOCUS) {
        auto lifetime = find(self->window);
        self->send_event(msg == WM_SETFOCUS ? -7 : -8);
        if (!IsWindow(hwnd))
            return 0;
    }
    return DefSubclassProc(hwnd, msg, w, l);
}

Reply CalendarControl::message(UINT msg, WPARAM w, LPARAM l) {
    switch (msg) {
    case WM_NCDESTROY:
        if (popup_)
            DestroyWindow(popup_);
        return {};
    case dispatch_event: {
        const int number = static_cast<int>(w);
        send_event(number);
        if (number == selected_event && !month_view())
            close_popup(false);
        return 0;
    }
    default: break;
    }
    if (month_view())
        return calendar_message(window, msg, w, l);
    switch (msg) {
    case WM_SETFOCUS: if (button_) SetFocus(button_); break;
    case WM_ENABLE: if (button_) EnableWindow(button_, !!w); InvalidateRect(window, nullptr, FALSE); break;
    case WM_SIZE: {
        RECT rect{};
        GetClientRect(window, &rect);
        constexpr int width = 22;
        MoveWindow(button_, std::max(0L, rect.right - width), 0, width, rect.bottom, TRUE);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(w) == date_button && HIWORD(w) == BN_CLICKED) {
            open_popup();
            return 0;
        }
        break;
    case WM_PAINT: paint_date_box(); return 0;
    case WM_PRINTCLIENT: paint_date_box(reinterpret_cast<HDC>(w)); return 0;
    case WM_ERASEBKGND: return 1;
    default: break;
    }
    return {};
}

} // namespace cncalendar

abi::hunit_t EDK_WINAPI support_components::CnCalendarDateBox::CnCalendar_CnCalendar_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, std::uint32_t id,
    abi::handle_t, int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return cncalendar::create(cncalendar::make<cncalendar::DateBox>, data, size, style,
        static_cast<HWND>(parent), id, x, y, w, h, form, unit, design);
}

abi::hunit_t EDK_WINAPI support_components::CnCalendarMonthView::CnCalendar_CnMonthCalendar_CreateUnit(
    abi::byte_t* data, int size, abi::dword_t style, abi::handle_t parent, std::uint32_t id,
    abi::handle_t, int x, int y, int w, int h, abi::dword_t form, abi::dword_t unit, abi::handle_t, abi::bool_t design) {
    return cncalendar::create(cncalendar::make<cncalendar::MonthView>, data, size, style,
        static_cast<HWND>(parent), id, x, y, w, h, form, unit, design);
}

abi::pfn_interface_t EDK_WINAPI support_components::CnCalendarDateBox::GetInterface(abi::InterfaceId id) {
    if (id == abi::InterfaceId::GetNotifyReceiver)
        return reinterpret_cast<abi::pfn_interface_t>(cncalendar::notify_date_unit);
    if (id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(cncalendar::customize);
    return cncalendar::interface_for(id, &CnCalendar_CnCalendar_CreateUnit, nullptr);
}

abi::pfn_interface_t EDK_WINAPI support_components::CnCalendarMonthView::GetInterface(abi::InterfaceId id) {
    if (id == abi::InterfaceId::DlgInitCustomizeData)
        return reinterpret_cast<abi::pfn_interface_t>(cncalendar::customize);
    return cncalendar::interface_for(id, &CnCalendar_CnMonthCalendar_CreateUnit, nullptr);
}

extern "C" abi::pfn_interface_t EDK_WINAPI cncalendar_GetInterface_CnCalendar(abi::InterfaceId id) {
    return support_components::CnCalendarDateBox::GetInterface(id);
}

extern "C" abi::pfn_interface_t EDK_WINAPI cncalendar_GetInterface_CnMonthCalendar(abi::InterfaceId id) {
    return support_components::CnCalendarMonthView::GetInterface(id);
}

extern "C" abi::pfn_interface_t EDK_WINAPI CnCalendar_GetInterface_CnCalendar(abi::InterfaceId id) {
    return cncalendar_GetInterface_CnCalendar(id);
}

extern "C" abi::pfn_interface_t EDK_WINAPI CnCalendar_GetInterface_CnMonthCalendar(abi::InterfaceId id) {
    return cncalendar_GetInterface_CnMonthCalendar(id);
}
