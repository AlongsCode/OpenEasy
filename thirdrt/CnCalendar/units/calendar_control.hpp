#pragma once
#include "native.hpp"
#include "calendar_archive.hpp"
#include "calendar_dates.hpp"

namespace cncalendar {

class CalendarControl : public Unit {
public:
    explicit CalendarControl(ControlKind kind);
    bool set_date(calendar_dates::Date);
    bool set_lunar(calendar_dates::LunarDate);
    bool increase(int days);
    void open_popup();
    void close_popup(bool cancel = true);

private:
    using Date = calendar_dates::Date;
    using LunarDate = calendar_dates::LunarDate;

    LPCWSTR window_class() const override;
    DWORD style() override;
    DWORD ex_style() override;
    void apply(int property) override;
    void snapshot(int property) override;
    void archive(edk::archive_reader*, edk::archive_writer*) override;
    void convert(abi::pfn_cnv_t, intptr_t) override;
    Reply message(UINT, WPARAM, LPARAM) override;
    Reply calendar_message(HWND, UINT, WPARAM, LPARAM);
    void create_header(HWND host);
    void update_header();
    void update_display();
    void choose_period();
    void paint_calendar(HWND, HDC target = nullptr);
    void paint_date_box(HDC target = nullptr);
    void send_event(int number, std::optional<LunarDate> = {}) const;
    bool set_live_date(Date);
    bool solar_view() const { return saved_.main_view == 1; }
    bool month_view() const { return kind_ == ControlKind::Month; }

    struct Cell {
        Date day{};
        LunarDate lunar{};
        bool current_month{};
    };
    std::array<Cell, 42> month_cells() const;
    std::optional<Cell> hit_date(HWND, LPARAM) const;
    std::wstring date_caption() const;

    static LRESULT CALLBACK popup_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    static LRESULT CALLBACK button_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    const ControlKind kind_;
    SavedProperties saved_;
    Date date_{};
    Date opening_date_{};
    HWND button_{}, popup_{}, years_{}, months_{};
    int listed_year_{};
    bool listed_solar_{}, closing_{}, opening_{};
    std::optional<Date> hovered_;
    std::optional<Date> pressed_day_;
};

} // namespace cncalendar
