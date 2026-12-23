#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

namespace workspace {
// 1:1 Pure Win32 GDI transcription of classic Easy Language 5.95 CCustomTabCtrl
// (Excel-style sloped trapezoid bottom MDI document tab strip with overflow scroll arrows
// and right-click close menu).
class DocTabStrip {
  public:
    struct Entry {
        HWND hwnd{};
        std::wstring label;
        COLORREF color{CLR_INVALID}; // CLR_INVALID => default COLOR_WINDOW / COLOR_BTNFACE
    };

    using ActivateFn = std::function<void(HWND)>;
    using CloseFn = std::function<void(HWND)>;

  private:
    HWND hwnd{};
    HFONT font_normal{};
    HFONT font_bold{};
    std::vector<Entry> entries;
    int active_index{-1};
    int first_index{0};
    ActivateFn on_activate;
    CloseFn on_close;

    void ensure_fonts();
    void destroy_fonts();
    int measure_tab(HDC dc, const std::wstring &text, int height) const;
    static void tab_points(const RECT &r, int kind, POINT (&pts)[6]);
    bool compute_layout(HDC dc, const RECT &client, int &first, std::vector<RECT> &rects,
                        std::vector<int> &kinds, bool reveal) const;
    int hit_test(POINT pt) const;
    void draw_tab(HDC dc, const RECT &r, int kind, const std::wstring &text, bool active,
                  COLORREF custom_color) const;
    void paint_to(HDC dc);
    void show_context_menu(int index, POINT screen_pt);
    static LRESULT CALLBACK wnd_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp);

  public:
    DocTabStrip() = default;
    DocTabStrip(const DocTabStrip &) = delete;
    DocTabStrip &operator=(const DocTabStrip &) = delete;
    ~DocTabStrip();

    bool create(HWND parent, ActivateFn activate_cb, CloseFn close_cb);
    void destroy();
    HWND handle() const { return hwnd; }
    static constexpr int strip_height() { return 22; }

    void set_documents(std::vector<Entry> list, int active);
    void set_visible(bool visible);
    void place(RECT r);
};
} // namespace workspace
