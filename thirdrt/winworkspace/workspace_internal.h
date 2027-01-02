#pragma once
#include "workspace.h"
#include "doc_tabs.h"
#include "menu_strip.h"
#include <memory>
#include <string>
#include <vector>

namespace workspace::detail {

using N = abi::NotifySys;
using edk::host::notify;

inline constexpr UINT initialized = 0x806f;
inline constexpr UINT layout_after_show = WM_APP + 0x367;
inline constexpr UINT layout_menu = WM_APP + 0x368;
inline constexpr UINT layout_tabs = WM_APP + 0x369;
inline constexpr UINT_PTR subclass_id = 0x57534b31;

struct Properties {
    uint32_t format = 0x31534b57;
    int side = 0;
    int fill = 1;
};

enum Caption { Standard, Compact, Hidden, Toolbar };

struct Unit {
    struct {
        abi::dword_t form, unit;
        abi::bool_t design;
    } id{};
    Kind kind{};
    Properties props;
    Caption caption{Standard};
    bool maximized{};
    bool allow_float{true};
    bool allow_vert_dock{true};
    bool dynamic_menu{}; // true when created via DynamicMenuBar::BindWindow or DockManager::DockMenu
    std::string title;
    HWND hwnd{}, owner{}, client{}, form_root{}, mini_frame{};
    DWORD saved_exstyle{};
    bool document{}, floating{}, ready{}, busy{}, closing{}, moving{};
    bool measured{}, bands_normalized{};
    bool resizing_edge{};
    bool resizing_combo{};
    int split_origin_pos{};
    int split_origin_size{};
    int combo_origin_span{1};
    int compact_btn_down{-1}; // 0=float/dock [□], 1=close/hide [×]
    bool compact_btn_pushed{};
    int edge{}, width{}, height{}, design_w{}, design_h{};
    int row_id{}, col_order{};
    bool dock_menu{}, updating_menu{}, classic_theme{};
    HWND menu_bar{}, status_bar{};
    int doc_tabs_mode{0}; // 0=Auto(>1), 1=Always, 2=Hidden (Kind::Client)
    COLORREF tab_color{CLR_INVALID}; // custom tab tint (Kind::Document)
    std::vector<HWND> doc_order;     // stable MDI document tab order (Kind::Client)
    std::unique_ptr<DocTabStrip> doc_tabs;
    std::weak_ptr<Unit> combo_master;
    int combo_permille{500};
    std::weak_ptr<Unit> workspace;
    std::unique_ptr<MenuStrip> menu;

    bool band() const { return (kind == Kind::Pane && caption == Toolbar) || menu != nullptr; }
    bool spans_full_row() const { return menu != nullptr; }
    bool vertical_band() const {
        const int e = edge ? edge : (props.side ? props.side : 3);
        return band() && !floating && (e == 1 || e == 2);
    }

    bool fire(int index) const {
        if (!ready || id.design || !id.unit) return true;
        abi::event_notify2 e{};
        e.m_dwFormId = id.form;
        e.m_dwUnitId = id.unit;
        e.m_nEventIndex = index;
        auto handled = notify(N::NrsEventNotify2, abi::NotifyPtr(&e));
        return !(handled && e.m_blHasRetVal && !e.m_infRetData.m_bool);
    }
};

using Ref = std::shared_ptr<Unit>;

// Classic VC6 / MFC 5.95 CDockContext hollow drag tracker (click-through, non-activating, DWM-safe):
//   - docked == true  : crisp thin 2px hollow frame (1px dark outer + 1px light inner)
//   - docked == false : thick 4px hollow 8x8 checkerboard halftone frame (matches CDC::GetHalftoneBrush)
struct PreviewOverlay {
    HWND hwnd{};
    HBRUSH halftone{};
    bool docked{true};
    RECT last_rc{};

    HBRUSH halftone_brush();
    static LRESULT CALLBACK proc(HWND w, UINT msg, WPARAM wp, LPARAM lp);
    void show(RECT screen_rect, bool is_docked = true);
    void hide();
};

struct DropTarget {
    bool valid{};
    int edge{3};
    int row_id{0};
    int col_order{0};
    bool same_row{};
    RECT preview_screen{};
};

// 1:1 MFC 5.95 CCoolDialogBar NC layout (6px inner resize edge + optional 6px dual-pane combo
// splitter + 17px compact leading strip: top horizontal strip with right [□][×] for Left/Right
// docks, and left vertical strip with stacked [×]/[□] + vertical gripper for Top/Bottom docks).
struct CoolLayout {
    int edge{1};
    bool has_splitter{};
    bool has_combo_splitter{};
    bool has_compact_bar{};
    bool compact_vertical{};
    RECT split_rc{};
    RECT combo_split_rc{};
    RECT strip_rc{};
    RECT grip_rc{};
    RECT btn_float_rc{};
    RECT btn_close_rc{};
    RECT caption_rc{};
};

// Shared module state accessors
std::vector<std::weak_ptr<Unit>> &menubars();
std::vector<HWND> &mini_frames();
bool &syncing_nc();
PreviewOverlay &preview_overlay();

// Window subclass & frame procedures
LRESULT CALLBACK control_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK frame_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK resize_proc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
LRESULT CALLBACK mini_frame_proc(HWND, UINT, WPARAM, LPARAM);

// workspace_unit.cpp: core state, MDI hook, lookup, window creation & EDK unit interface
void register_mdi_client(HWND client);
void unregister_mdi_client(HWND client);
Ref state(HWND w);
Ref lookup(abi::hunit_t unit);
Ref lookup(abi::munit id);
std::wstring wide(const std::string &title);
void set_title(Unit &s, const char *title);
RECT area(HWND w);
void place(HWND w, RECT r);
UINT detached_menu_swap_msg();
void prune_menubars();
Ref find_menubar_for_frame(HWND root);
Ref find_dock_in_frame(HWND root);
bool is_dock_parent(const Unit &s);
HWND find_mdi_client(HWND owner, HWND form_root);
UINT_PTR frame_hook_key(HWND bar_hwnd);
void install_frame_hook(Unit &bar);
void remove_frame_hook(Unit &bar);
HWND create_window(Unit &s, HWND parent, DWORD style, unsigned id, int x, int y, int w, int h);

// workspace_layout.cpp: toolbar sync, DockManager arrange, doc tabs & menubar placement
HWND find_child_toolbar(HWND pane_hwnd);
SIZE sync_child_toolbar(Unit &pane, int wrap_width = 0);
void fill_single(Unit &s);
void place_standalone_menubar(Unit &s);
int nearest(RECT r, POINT p);
int natural_band_width(const Unit &pane);
int natural_band_height(const Unit &pane);
void measure(Unit &pane);
void normalize_band_rows(std::vector<Ref> &bands, int edge);
void arrange(const Ref &manager);
void sync_doc_tabs(Unit &host);
void fit(Unit &s);
void refit_siblings(HWND parent);
Ref attach_menubar_internal(HWND frame, HWND host_parent, bool allow_float, bool allow_vert);
void sync_menu(const Ref &manager);
void dock_bar_to_side(Unit &bar, int side);

// workspace_floating.cpp: floating mini-frames, NC activation sync & drag preview overlay
Ref mini_frame_unit(HWND mf);
HWND outer_hwnd(const Unit &s);
void sync_owned_mini_frames_active(HWND frame, BOOL active);
bool is_owned_floating(HWND frame, HWND candidate);
HWND create_mini_frame(HWND pane_hwnd, HWND owner_root, const wchar_t *title,
                       int x, int y, int w, int h, DWORD style, DWORD ex_style);
void floating(Unit &s, bool value);

// workspace_dock_drag.cpp: dock target hit-testing, drop commit & modal outline tracker
DropTarget compute_drop_target(Unit &s, POINT screen_pt);
void commit_dock_target(Unit &s, const DropTarget &t);
void drop(Unit &s);
void track_dock_drag(Unit &s, POINT start_pt);

// workspace_chrome.cpp: CoolDialogBar NC layout, button rendering & control_proc
bool is_active_combo_secondary(const Unit &s);
CoolLayout compute_cool_layout(const Unit &s, int bw, int bh);
void draw_cool_button(HDC dc, RECT rc, int kind, bool pushed);

} // namespace workspace::detail
