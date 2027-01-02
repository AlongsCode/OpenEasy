// Test-only mock .fne library simulating EXUI transparent containers (选择夹EX / 分组框EX),
// an internal sub-page wrapper container, and EXUI child controls that query host_notify_sys
// during ITF_CREATE_UNIT and initially attach their proxy HWND to the root form.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <edk/abi.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <unordered_map>

namespace abi = edk::abi;

namespace {

abi::pfn_notify_sys_t g_notify_sys = nullptr;

struct CwndSlot {
    HWND hwnd = nullptr;
};

struct MockUnitRecord {
    HWND        hwnd = nullptr;
    HWND        page_hwnd = nullptr; // non-null for 内部页容器EX
    int32_t     kind = 0;            // 1=Form, 2=TabEx, 3=BtnEx, 4=PageContainerEx, 5=PageBtnEx, 6=GroupEx
    int32_t     wm_move_count = 0;
    int32_t     wm_pos_changed_count = 0;
    int32_t     saw_prg_type = 0;
    int32_t     saw_winform_count = 0;
    int32_t     saw_winform_hwnd_by_idx = 0;
    int32_t     saw_winform_hwnd_by_id = 0;
    int32_t     saw_root_unit_ptr = 0;
    int32_t     saw_parent_unit_ptr = 0;
    int32_t     saw_parent_unit_ptr_checked = 0;
    int32_t     saw_parent_data_type = 0;
    int32_t     saw_parent_is_ewin = 0;
    int32_t     saw_customize_rescued_on_screen = 0;
    int32_t     saw_noactivate_popup_untouched = 0;
};

std::unordered_map<abi::hunit_t, CwndSlot*>       g_cwnds;
std::unordered_map<abi::hunit_t, MockUnitRecord*> g_records;
std::unordered_map<HWND, MockUnitRecord*>         g_by_hwnd;

constexpr wchar_t kMockWndClass[] = L"EasyMockExuiContainerTestWnd";

LRESULT CALLBACK mock_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto it = g_by_hwnd.find(hwnd);
    if (it != g_by_hwnd.end() && it->second) {
        if (msg == WM_MOVE) {
            ++it->second->wm_move_count;
        } else if (msg == WM_WINDOWPOSCHANGED) {
            ++it->second->wm_pos_changed_count;
        } else if (msg == WM_ERASEBKGND) {
            if ((::GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TRANSPARENT) != 0) {
                return 1;
            }
        } else if (msg == WM_NCDESTROY) {
            g_by_hwnd.erase(hwnd);
        }
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void ensure_mock_class() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = &mock_wndproc;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kMockWndClass;
    ::RegisterClassW(&wc);
    registered = true;
}

abi::hunit_t wrap_hwnd(HWND hwnd) {
    auto* slot = new CwndSlot{hwnd};
    const auto hu = reinterpret_cast<abi::hunit_t>(slot);
    g_cwnds[hu] = slot;
    return hu;
}

void query_host_callbacks(MockUnitRecord& rec, HWND passed_parent_hwnd, uint32_t form_id, uint32_t parent_unit_id_hint) {
    if (!g_notify_sys) return;
    rec.saw_prg_type = static_cast<int32_t>(g_notify_sys(abi::NotifySys::NrsGetPrgType, 0, 0));
    rec.saw_winform_count = static_cast<int32_t>(g_notify_sys(abi::NotifySys::NrsGetWinformCount, 0, 0));
    HWND wf0 = reinterpret_cast<HWND>(g_notify_sys(abi::NotifySys::NrsGetWinformHwnd, 0, 0));
    HWND wf_last = (rec.saw_winform_count > 0)
        ? reinterpret_cast<HWND>(g_notify_sys(abi::NotifySys::NrsGetWinformHwnd,
                                              static_cast<abi::notify_param_t>(rec.saw_winform_count - 1), 0))
        : nullptr;
    HWND wfid = reinterpret_cast<HWND>(g_notify_sys(abi::NotifySys::NrsGetWinformHwnd, form_id, 0));
    rec.saw_winform_hwnd_by_idx = (wf0 && ::IsWindow(wf0)) ? 1 : 0;
    rec.saw_winform_hwnd_by_id = (wfid && ::IsWindow(wfid) && wfid == wf_last) ? 1 : 0;
    const auto root_hu = g_notify_sys(abi::NotifySys::NrsGetUnitPtr, form_id, 0);
    rec.saw_root_unit_ptr = (root_hu != 0) ? 1 : 0;
    if (parent_unit_id_hint != 0u) {
        const auto phu = g_notify_sys(abi::NotifySys::NrsGetUnitPtr, form_id, parent_unit_id_hint);
        const auto phu_chk = g_notify_sys(abi::NotifySys::NrsGetAndCheckUnitPtr, form_id, parent_unit_id_hint);
        const auto pdt = g_notify_sys(abi::NotifySys::NrsGetUnitDataType, form_id, parent_unit_id_hint);
        rec.saw_parent_unit_ptr = (phu != 0) ? 1 : 0;
        rec.saw_parent_unit_ptr_checked = (phu_chk != 0 && phu_chk == phu) ? 1 : 0;
        rec.saw_parent_data_type = static_cast<int32_t>(pdt);
    }
    if (passed_parent_hwnd) {
        rec.saw_parent_is_ewin = static_cast<int32_t>(
            g_notify_sys(abi::NotifySys::NasIsEwin, abi::NotifyPtr(passed_parent_hwnd), 0));
    }
}

uint32_t decode_parent_hint(abi::byte_t* data, std::int32_t size) {
    if (!data || size < 4) return 0u;
    uint32_t hint = 0u;
    std::memcpy(&hint, data, 4);
    return hint;
}

template <int32_t Kind>
abi::hunit_t __stdcall mock_create_unit(
    abi::byte_t* pAllData, std::int32_t nAllDataSize,
    abi::dword_t dwStyle, abi::handle_t hParentWnd, std::uint32_t uId, abi::handle_t,
    std::int32_t x, std::int32_t y, std::int32_t cx, std::int32_t cy,
    abi::dword_t dwWinFormID, abi::dword_t, abi::handle_t, abi::bool_t) {
    ensure_mock_class();
    HWND passed_parent = reinterpret_cast<HWND>(hParentWnd);
    auto* rec = new MockUnitRecord{};
    rec->kind = Kind;
    if constexpr (Kind != 1) {
        query_host_callbacks(*rec, passed_parent, dwWinFormID, decode_parent_hint(pAllData, nAllDataSize));
    }

    HWND create_parent = passed_parent;
    DWORD ex_style = 0;
    DWORD style = static_cast<DWORD>(dwStyle) | WS_CHILD | WS_VISIBLE;
    if constexpr (Kind == 1) {
        style |= WS_CLIPCHILDREN;
    } else if constexpr (Kind == 2 || Kind == 3 || Kind == 6) {
        ex_style |= WS_EX_TRANSPARENT;
        if constexpr (Kind == 3 || Kind == 6) {
            // Intentionally attach proxy HWND to the root form (simulating EXUI container escape drift!)
            if (g_notify_sys) {
                HWND wf = reinterpret_cast<HWND>(g_notify_sys(abi::NotifySys::NrsGetWinformHwnd, dwWinFormID, 0));
                if (wf && ::IsWindow(wf)) {
                    create_parent = wf;
                }
            }
        }
    } else if constexpr (Kind == 5) {
        // Attach inside 内部页容器EX's internal sub-page wrapper HWND if present
        auto pit = g_by_hwnd.find(passed_parent);
        if (pit != g_by_hwnd.end() && pit->second && pit->second->page_hwnd && ::IsWindow(pit->second->page_hwnd)) {
            create_parent = pit->second->page_hwnd;
        }
    }

    HWND hwnd = ::CreateWindowExW(
        ex_style, kMockWndClass, L"", style,
        x, y, cx > 0 ? cx : 80, cy > 0 ? cy : 28,
        create_parent, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(uId)),
        ::GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        delete rec;
        return 0;
    }
    rec->hwnd = hwnd;
    g_by_hwnd[hwnd] = rec;

    if constexpr (Kind == 4) {
        // Internal sub-page wrapper offset by (0, 30) inside 内部页容器EX
        rec->page_hwnd = ::CreateWindowExW(
            0, kMockWndClass, L"", WS_CHILD | WS_VISIBLE,
            0, 30, cx > 0 ? cx : 200, (cy > 30) ? (cy - 30) : 80,
            hwnd, nullptr, ::GetModuleHandleW(nullptr), nullptr);
    }

    const abi::hunit_t hu = wrap_hwnd(hwnd);
    g_records[hu] = rec;
    return hu;
}

abi::bool_t __stdcall mock_get_property_data(
    abi::hunit_t hUnit, std::int32_t nPropertyIndex, abi::unit_property_value* pVal) {
    auto it = g_records.find(hUnit);
    if (it == g_records.end() || !it->second || !pVal) return 0;
    auto* rec = it->second;
    RECT wr{};
    if (rec->hwnd && ::IsWindow(rec->hwnd)) {
        ::GetWindowRect(rec->hwnd, &wr);
    }
    HWND cur_parent = (rec->hwnd && ::IsWindow(rec->hwnd)) ? ::GetParent(rec->hwnd) : nullptr;
    switch (nPropertyIndex) {
        case 0: pVal->m_int = rec->wm_move_count; return 1;
        case 1: pVal->m_int = rec->wm_pos_changed_count; return 1;
        case 2: pVal->m_int = static_cast<int32_t>(wr.left); return 1;
        case 3: pVal->m_int = static_cast<int32_t>(wr.top); return 1;
        case 4: pVal->m_int = static_cast<int32_t>(reinterpret_cast<uintptr_t>(rec->hwnd) & 0x7FFFFFFFu); return 1;
        case 5: pVal->m_int = static_cast<int32_t>(reinterpret_cast<uintptr_t>(cur_parent) & 0x7FFFFFFFu); return 1;
        case 6: pVal->m_int = static_cast<int32_t>(reinterpret_cast<uintptr_t>(rec->page_hwnd) & 0x7FFFFFFFu); return 1;
        case 7: pVal->m_int = rec->saw_prg_type; return 1;
        case 8: pVal->m_int = rec->saw_winform_count; return 1;
        case 9: pVal->m_int = rec->saw_winform_hwnd_by_idx; return 1;
        case 10: pVal->m_int = rec->saw_winform_hwnd_by_id; return 1;
        case 11: pVal->m_int = rec->saw_root_unit_ptr; return 1;
        case 12: pVal->m_int = rec->saw_parent_unit_ptr; return 1;
        case 13: pVal->m_int = rec->saw_parent_unit_ptr_checked; return 1;
        case 14: pVal->m_int = rec->saw_parent_data_type; return 1;
        case 15: pVal->m_int = rec->saw_parent_is_ewin; return 1;
        case 16: {
            const LONG_PTR st = (rec->hwnd && ::IsWindow(rec->hwnd)) ? ::GetWindowLongPtrW(rec->hwnd, GWL_STYLE) : 0;
            pVal->m_int = (st & WS_CLIPCHILDREN) != 0 ? 1 : 0;
            return 1;
        }
        case 17:
            pVal->m_int = rec->saw_customize_rescued_on_screen;
            return 1;
        case 19:
            pVal->m_int = rec->saw_noactivate_popup_untouched;
            return 1;
        default: return 0;
    }
}

struct MockOffscreenDialogState {
    HWND root_owner = nullptr;
    bool rescued_on_screen = false;
    HWND noact_popup = nullptr;
    RECT noact_init_rc{};
    bool noact_activated = false;
    bool noact_untouched = false;
    ULONGLONG start_tick = 0;
};

constexpr wchar_t kMockNoActPopupClass[] = L"EasyMockNoActivatePopupWnd";

LRESULT CALLBACK mock_noact_popup_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_ACTIVATE && LOWORD(wp) != WA_INACTIVE) {
        if (auto* st = reinterpret_cast<MockOffscreenDialogState*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA))) {
            st->noact_activated = true;
        }
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void ensure_mock_noact_class() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW wc{};
    wc.lpfnWndProc = &mock_noact_popup_wndproc;
    wc.hInstance = ::GetModuleHandleW(nullptr);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kMockNoActPopupClass;
    ::RegisterClassW(&wc);
    registered = true;
}

INT_PTR CALLBACK mock_offscreen_customize_dlg_proc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<MockOffscreenDialogState*>(::GetWindowLongPtrW(dlg, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        st = reinterpret_cast<MockOffscreenDialogState*>(lp);
        ::SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ::SetWindowTextW(dlg, L"MockOffscreenCustomize");
        // Reproduce legacy/iext/iext3 behavior: position modal dialog directly over off-screen GA_ROOT.
        RECT rrc{};
        if (st && st->root_owner && ::GetWindowRect(st->root_owner, &rrc)) {
            ::SetWindowPos(dlg, nullptr, rrc.left, rrc.top, 260, 160, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        // Also create an on-screen WS_EX_NOACTIVATE popup (e.g. floating picker/tooltip-like window)
        // at a non-centered work-area coordinate to verify the host watcher leaves it untouched.
        if (st) {
            ensure_mock_noact_class();
            RECT work{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
            if (HMONITOR pmon = ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY)) {
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (::GetMonitorInfoW(pmon, &mi)) work = mi.rcWork;
            }
            const int want_x = static_cast<int>(work.left) + 20;
            const int want_y = static_cast<int>(work.top) + 20;
            st->noact_popup = ::CreateWindowExW(
                WS_EX_NOACTIVATE, kMockNoActPopupClass, L"MockNoActivatePopup",
                WS_POPUP | WS_CAPTION,
                want_x, want_y, 200, 120,
                st->root_owner, nullptr, ::GetModuleHandleW(nullptr), nullptr);
            if (st->noact_popup) {
                ::SetWindowLongPtrW(st->noact_popup, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
                ::ShowWindow(st->noact_popup, SW_SHOWNOACTIVATE);
                ::GetWindowRect(st->noact_popup, &st->noact_init_rc);
            }
        }
        if (st) {
            st->start_tick = ::GetTickCount64();
        }
        ::SetTimer(dlg, 1u, 30u, nullptr);
        return TRUE;
    }
    if (msg == WM_TIMER && wp == 1u) {
        RECT rc{};
        if (st && ::GetWindowRect(dlg, &rc)) {
            HMONITOR mon = ::MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);
            if (mon) {
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                RECT inter{};
                if (::GetMonitorInfoW(mon, &mi) && ::IntersectRect(&inter, &rc, &mi.rcWork) &&
                    rc.top >= mi.rcWork.top &&
                    (inter.right - inter.left) >= std::min<int>(rc.right - rc.left, 120) &&
                    (inter.bottom - inter.top) >= std::min<int>(rc.bottom - rc.top, 48)) {
                    st->rescued_on_screen = true;
                }
            }
        }
        const ULONGLONG elapsed = st ? (::GetTickCount64() - st->start_tick) : 2000u;
        if (st && (!st->rescued_on_screen || elapsed < 120u) && elapsed < 2000u) {
            return TRUE;
        }
        ::KillTimer(dlg, 1u);
        if (st && st->noact_popup && ::IsWindow(st->noact_popup)) {
            RECT nrc{};
            if (::GetWindowRect(st->noact_popup, &nrc) &&
                nrc.left == st->noact_init_rc.left &&
                nrc.top == st->noact_init_rc.top &&
                nrc.right == st->noact_init_rc.right &&
                nrc.bottom == st->noact_init_rc.bottom &&
                !st->noact_activated &&
                ::GetForegroundWindow() != st->noact_popup) {
                st->noact_untouched = true;
            }
            ::SetWindowLongPtrW(st->noact_popup, GWLP_USERDATA, 0);
            ::DestroyWindow(st->noact_popup);
            st->noact_popup = nullptr;
        }
        ::EndDialog(dlg, IDOK);
        return TRUE;
    }
    if (msg == WM_DESTROY && st && st->noact_popup && ::IsWindow(st->noact_popup)) {
        ::SetWindowLongPtrW(st->noact_popup, GWLP_USERDATA, 0);
        ::DestroyWindow(st->noact_popup);
        st->noact_popup = nullptr;
    }
    return FALSE;
}

abi::bool_t __stdcall mock_dlg_init_customize_data(
    abi::hunit_t hUnit, std::int32_t nPropertyIndex, abi::bool_t* pblModified, void*) {
    if (pblModified) *pblModified = 0;
    auto it = g_records.find(hUnit);
    if (it == g_records.end() || !it->second || nPropertyIndex != 18) return 0;
    auto* rec = it->second;
    HWND root = (rec->hwnd && ::IsWindow(rec->hwnd)) ? ::GetAncestor(rec->hwnd, GA_ROOT) : nullptr;
    MockOffscreenDialogState st{};
    st.root_owner = root;
    alignas(4) struct {
        DLGTEMPLATE tmpl;
        WORD menu;
        WORD wndClass;
        WORD title;
    } mem{};
    mem.tmpl.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    mem.tmpl.cx = 130;
    mem.tmpl.cy = 80;
    if (::DialogBoxIndirectParamW(::GetModuleHandleW(nullptr), &mem.tmpl, root,
                                  &mock_offscreen_customize_dlg_proc, reinterpret_cast<LPARAM>(&st)) == IDOK) {
        rec->saw_customize_rescued_on_screen = st.rescued_on_screen ? 1 : 0;
        rec->saw_noactivate_popup_untouched = st.noact_untouched ? 1 : 0;
        if (pblModified) *pblModified = 1;
        return 1;
    }
    return 0;
}

template <int32_t Kind>
abi::pfn_interface_t __stdcall mock_get_interface(abi::InterfaceId id) {
    switch (id) {
        case abi::InterfaceId::CreateUnit:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_create_unit<Kind>);
        case abi::InterfaceId::GetPropertyData:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_get_property_data);
        case abi::InterfaceId::DlgInitCustomizeData:
            return reinterpret_cast<abi::pfn_interface_t>(&mock_dlg_init_customize_data);
        default:
            return nullptr;
    }
}

abi::notify_ret_t __stdcall mock_notify_lib(
    abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t p2) {
    switch (msg) {
        case abi::NotifyLib::SysNotifyFunction:
            g_notify_sys = reinterpret_cast<abi::pfn_notify_sys_t>(p1);
            return 0;
        case abi::NotifyLib::NasCreateCwndObjectFromHwnd: {
            HWND hw = reinterpret_cast<HWND>(p1);
            if (!hw || !::IsWindow(hw)) return 0;
            return wrap_hwnd(hw);
        }
        case abi::NotifyLib::NasGetHwndOfCwndObject: {
            auto it = g_cwnds.find(static_cast<abi::hunit_t>(p1));
            if (it == g_cwnds.end() || !it->second) return 0;
            return abi::NotifyPtr(it->second->hwnd);
        }
        case abi::NotifyLib::NasDetachCwndObject: {
            auto it = g_cwnds.find(static_cast<abi::hunit_t>(p1));
            if (it == g_cwnds.end() || !it->second) return 0;
            HWND hw = it->second->hwnd;
            it->second->hwnd = nullptr;
            return abi::NotifyPtr(hw);
        }
        case abi::NotifyLib::NasAttachCwndObject: {
            auto it = g_cwnds.find(static_cast<abi::hunit_t>(p1));
            if (it == g_cwnds.end() || !it->second) return 0;
            it->second->hwnd = reinterpret_cast<HWND>(p2);
            return 1;
        }
        case abi::NotifyLib::NasDeleteCwndObject: {
            const auto hu = static_cast<abi::hunit_t>(p1);
            auto rit = g_records.find(hu);
            if (rit != g_records.end()) {
                if (rit->second) {
                    if (rit->second->hwnd) g_by_hwnd.erase(rit->second->hwnd);
                    delete rit->second;
                }
                g_records.erase(rit);
            }
            auto it = g_cwnds.find(hu);
            if (it != g_cwnds.end()) {
                if (it->second) {
                    if (it->second->hwnd && ::IsWindow(it->second->hwnd)) {
                        ::DestroyWindow(it->second->hwnd);
                    }
                    delete it->second;
                }
                g_cwnds.erase(it);
            }
            return 0;
        }
        case abi::NotifyLib::FreeLibData: {
            for (auto& kv : g_records) delete kv.second;
            g_records.clear();
            g_by_hwnd.clear();
            for (auto& kv : g_cwnds) delete kv.second;
            g_cwnds.clear();
            return 0;
        }
        default:
            return 0;
    }
}

const abi::unit_property kProps[] = {
    {"left", "left", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"top", "top", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"width", "width", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"height", "height", "", abi::PropertyKind::Int, abi::PropertyState::OsWindows, nullptr},
    {"tag", "tag", "", abi::PropertyKind::Text, abi::PropertyState::OsWindows, nullptr},
    {"visible", "visible", "", abi::PropertyKind::Bool, abi::PropertyState::OsWindows, nullptr},
    {"disabled", "disabled", "", abi::PropertyKind::Bool, abi::PropertyState::OsWindows, nullptr},
    {"cursor", "cursor", "", abi::PropertyKind::Cursor, abi::PropertyState::OsWindows, nullptr},
    // Diagnostic read-only properties (indices 8..24 -> prop idx 0..16):
    {"wm_move_count", "wm_move_count", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"wm_pos_changed_count", "wm_pos_changed_count", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"screen_left", "screen_left", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"screen_top", "screen_top", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"hwnd_lo", "hwnd_lo", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"parent_hwnd_lo", "parent_hwnd_lo", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"page_hwnd_lo", "page_hwnd_lo", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_prg_type", "saw_prg_type", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_winform_count", "saw_winform_count", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_winform_hwnd_by_idx", "saw_winform_hwnd_by_idx", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_winform_hwnd_by_id", "saw_winform_hwnd_by_id", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_root_unit_ptr", "saw_root_unit_ptr", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_parent_unit_ptr", "saw_parent_unit_ptr", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_parent_unit_ptr_checked", "saw_parent_unit_ptr_checked", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_parent_data_type", "saw_parent_data_type", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_parent_is_ewin", "saw_parent_is_ewin", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"has_clip_children", "has_clip_children", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"saw_customize_rescued_on_screen", "saw_customize_rescued_on_screen", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
    {"自定义弹窗", "CustomDialog", "", abi::PropertyKind::Customize, abi::PropertyState::OsWindows, nullptr},
    {"saw_noactivate_popup_untouched", "saw_noactivate_popup_untouched", "", abi::PropertyKind::Int, abi::PropertyState::ReadOnly | abi::PropertyState::OsWindows, nullptr},
};

constexpr std::int32_t kPropCount = static_cast<std::int32_t>(sizeof(kProps) / sizeof(kProps[0]));

const abi::lib_data_type_info kTypes[] = {
    {"窗口", "Window", "", 0, nullptr, abi::DataTypeState::WindowUnit | abi::DataTypeState::Container,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<1>, 0, nullptr},
    {"选择夹EX", "TabEx", "", 0, nullptr,
     abi::DataTypeState::WindowUnit | abi::DataTypeState::Container | abi::DataTypeState::TabUnit,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<2>, 0, nullptr},
    {"按钮EX", "ButtonEx", "", 0, nullptr, abi::DataTypeState::WindowUnit,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<3>, 0, nullptr},
    {"内部页容器EX", "PageContainerEx", "", 0, nullptr,
     abi::DataTypeState::WindowUnit | abi::DataTypeState::Container,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<4>, 0, nullptr},
    {"内部页按钮EX", "PageButtonEx", "", 0, nullptr, abi::DataTypeState::WindowUnit,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<5>, 0, nullptr},
    {"分组框EX", "GroupBoxEx", "", 0, nullptr,
     abi::DataTypeState::WindowUnit | abi::DataTypeState::Container,
     0, 0, nullptr, kPropCount, kProps, &mock_get_interface<6>, 0, nullptr},
};

const abi::lib_info kLibInfo = {
    abi::lib_format_ver,
    abi::kCoreLibraryGuid,
    1, 0, 0,
    6, 0,
    6, 0,
    "MockExuiCore",
    abi::lang::utf8,
    "Mock core + EXUI container parenting test fixture",
    abi::LibState::None,
    "Test", "", "", "", "", "", "", "",
    static_cast<std::int32_t>(sizeof(kTypes) / sizeof(kTypes[0])), kTypes,
    0, nullptr,
    0, nullptr, nullptr,
    nullptr, nullptr,
    &mock_notify_lib,
    nullptr, nullptr,
    0, nullptr,
    nullptr,
};

} // namespace

#if defined(_M_IX86)
#pragma comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0")
#endif

extern "C" __declspec(dllexport) const abi::lib_info* __stdcall GetNewInf() {
    return &kLibInfo;
}
