#pragma once
#include <windows.h>
#include <string>
#include <vector>

namespace workspace {
// Pure Win32 GDI dockable/floatable menu bar (Scheme B, classic 5.9 / CodeGuru CMenuBar).
// The host frame retains WM_COMMAND dispatch and accelerators; MenuStrip owns the detached
// HMENU only while attached, and restores it cleanly on destruction.
class MenuStrip {
    struct Item {
        std::wstring text;
        std::wstring plain;
        wchar_t access_key{};
        int access_pos{-1};
        int menu_pos{-1};
        UINT cmd_id{};
        bool has_popup{};
        bool disabled{};
        SIZE horz_size{};
        int v_line_from{};
        int v_line_to{};
        RECT rc{};
    };

    enum class TrackState { None, Hover, Button, Popup };
    static constexpr int kNoSlot = -1;
    static constexpr int kIconSlot = -2;

    HWND frame{};
    HWND host{};
    HWND active{};
    HMENU menu{};
    HMENU current_popup{};
    HFONT font_horz{};
    HFONT font_vert{};
    int v_inset{2};
    int item_h{20};
    bool design_mode{};
    bool vertical{};
    bool floating{};
    bool show_gripper{true};
    int dock_edge{3}; // 1=left, 2=right, 3=top, 4=bottom
    bool frame_active{true};
    bool tracking_mouse{};

    std::vector<Item> items;
    RECT icon_rect{};
    RECT cap_rects[3]{}; // 0=min, 1=restore, 2=close

    TrackState track_state{TrackState::None};
    int hover_slot{kNoSlot};
    int cur_slot{kNoSlot};
    int next_slot{kNoSlot};
    bool loop_popup{};
    bool process_left_arrow{true};
    bool process_right_arrow{true};
    bool ignore_alt_up{};
    POINT last_mouse{-32768, -32768};

    int cap_down{-1};
    bool cap_pushed{};

    void rebuild_fonts();
    void destroy_fonts();
    void populate_design_preview();
    void measure_items();
    HICON active_child_icon() const;
    int hit_test_trackable(POINT pt) const;
    int hit_test_caption(POINT pt) const;
    bool slot_valid(int slot) const;
    int step_trackable(int from, bool prev) const;
    void draw_item(HDC dc, int index) const;
    void draw_icon(HDC dc) const;
    void draw_captions(HDC dc) const;
    void paint_to(HDC dc) const;
    void track_popup(int slot);
    void popup_once(int slot);
    void invalidate() const;
    bool on_menu_input(MSG &m);
    static LRESULT CALLBACK msg_filter(int code, WPARAM wp, LPARAM lp);

  public:
    MenuStrip() = default;
    MenuStrip(const MenuStrip &) = delete;
    MenuStrip &operator=(const MenuStrip &) = delete;
    ~MenuStrip();

    bool attach(HWND frame, HWND host, bool design);
    void adopt_menu(HMENU next);
    void update();
    void refresh();
    void rebuild_metrics();

    int thickness() const;
    int gripper_extent() const { return (!floating && show_gripper) ? 10 : 0; }
    SIZE ideal_size(int max_width = 0) const;
    void layout(HWND client, int edge, bool is_floating, bool with_gripper = true);

    bool handle_host_message(UINT msg, WPARAM wp, LPARAM lp, LRESULT &out);
    void on_menu_select(WPARAM wp, LPARAM lp);
    void on_frame_nc_activate(bool active_state);
    bool mnemonic(WPARAM key);
    bool open_first();
    bool is_tracking_popup() const { return track_state == TrackState::Popup; }
};
} // namespace workspace
