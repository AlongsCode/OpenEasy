// 独立沙盒宿主：host_notify_sys（含 NrsGetUnitPtr/NrsGetWinformHwnd 等）、CWnd/HUNIT 辅助与非可视图标子类化

#include "fne_host_internal.hpp"

#include <cwchar>

namespace easycore_ide::fne_host {

namespace {

const LiveUnit* find_live_unit_by_id(const LiveForm* form, uint32_t unit_id) {
    if (!form || form->units.empty()) return nullptr;
    if (unit_id == 0u) return &form->units.front();
    for (const auto& u : form->units) {
        if (u.id == unit_id) return &u;
    }
    return nullptr;
}

abi::notify_ret_t on_host_get_unit_ptr(uint32_t form_id, uint32_t unit_id) {
    if (!g_server_state) return 0u;
    const LiveForm* form = g_server_state->find_form_live(form_id);
    const LiveUnit* u = find_live_unit_by_id(form, unit_id);
    return u ? static_cast<abi::notify_ret_t>(u->hunit) : 0u;
}

abi::notify_ret_t on_host_get_unit_data_type(uint32_t form_id, uint32_t unit_id) {
    if (!g_server_state) return 0u;
    const LiveForm* form = g_server_state->find_form_live(form_id);
    const LiveUnit* u = find_live_unit_by_id(form, unit_id);
    return u ? static_cast<abi::notify_ret_t>(u->data_type) : 0u;
}

abi::notify_ret_t on_host_get_winform_count() {
    if (!g_server_state) return 0u;
    return static_cast<abi::notify_ret_t>(g_server_state->collect_live_forms().size());
}

abi::notify_ret_t on_host_get_winform_hwnd(abi::notify_param_t param) {
    if (!g_server_state) return 0u;
    auto hwnd_of_form = [](const LiveForm* f) -> HWND {
        if (!f || f->units.empty()) return nullptr;
        HWND w = f->units.front().hwnd;
        if ((!w || !::IsWindow(w)) && f->units.front().hunit != 0) {
            w = hwnd_of_hunit(f->units.front().hunit, f->units.front().data_type);
        }
        return (w && ::IsWindow(w)) ? w : nullptr;
    };
    const auto forms = g_server_state->collect_live_forms();
    if (param < forms.size()) {
        if (HWND w = hwnd_of_form(forms[static_cast<size_t>(param)])) {
            return abi::NotifyPtr(w);
        }
        return 0u;
    }
    if constexpr (sizeof(param) > sizeof(uint32_t)) {
        if (param > UINT32_MAX) return 0u;
    }
    if (param != 0u) {
        if (LiveForm* f = g_server_state->find_form_live(static_cast<uint32_t>(param))) {
            if (HWND w = hwnd_of_form(f)) {
                return abi::NotifyPtr(w);
            }
        }
    }
    return 0u;
}

bool on_host_is_ewin(HWND hwnd) {
    if (!g_server_state || !hwnd || !::IsWindow(hwnd)) return false;
    for (const LiveForm* f : g_server_state->collect_live_forms()) {
        if (!f) continue;
        for (const auto& u : f->units) {
            if (u.hwnd == hwnd) return true;
        }
    }
    return false;
}

void on_host_chk_tab_visible_by_id(uint32_t form_id, uint32_t /*tab_unit_id*/) {
    if (!g_server_state) return;
    if (LiveForm* form = g_server_state->find_form_live(form_id)) {
        sync_tab_children_visibility(*form);
    }
}

bool is_legacy_format_for_data_type(uint32_t data_type) {
    const auto* lib = lib_for_data_type(data_type);
    return lib && lib->info && abi::is_legacy_lib_format_ver(lib->info->m_dwLibFormatVer);
}

HWND seh_read_legacy_cwnd_hwnd(abi::hunit_t hunit) {
#if defined(_WIN32) && !defined(_WIN64)
    if (hunit < 0x10000u) return nullptr;
    HWND candidate = nullptr;
    __try {
        // 老 32 位 VC6/MFC42 支持库（m_dwLibFormatVer <= 20000101）未调 1007 而是直接返回 CWnd* 时，
        // m_hWnd 固定位于对象起始地址 +0x1C 偏移处。
        candidate = *reinterpret_cast<HWND const*>(static_cast<uintptr_t>(hunit) + 0x1Cu);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
    return (candidate && ::IsWindow(candidate)) ? candidate : nullptr;
#else
    (void)hunit;
    return nullptr;
#endif
}

struct NonVisualIconState {
    HMODULE  mod = nullptr;
    uint32_t bmp_id = 0;
};
constexpr UINT_PTR kNonVisualIconSubclassId = 0x45434E56u; // 'ECNV'

void paint_nonvisual_icon_dc(HDC hdc, HWND hwnd, HMODULE mod, uint32_t bmp_id) {
    if (!hdc || !hwnd) return;
    RECT rc{};
    ::GetClientRect(hwnd, &rc);
    if (rc.right <= rc.left || rc.bottom <= rc.top) return;
    ::FillRect(hdc, &rc, ::GetSysColorBrush(COLOR_BTNFACE));
    ::DrawEdge(hdc, &rc, EDGE_RAISED, BF_RECT);
    if (!mod || bmp_id == 0u) return;
    HBITMAP hbmp = static_cast<HBITMAP>(
        ::LoadImageW(mod, MAKEINTRESOURCEW(bmp_id), IMAGE_BITMAP, 0, 0, LR_DEFAULTCOLOR));
    if (!hbmp) return;
    BITMAP bm{};
    if (::GetObjectW(hbmp, sizeof(bm), &bm) == sizeof(bm) && bm.bmWidth > 0 && bm.bmHeight > 0) {
        HDC src_dc = ::CreateCompatibleDC(hdc);
        if (src_dc) {
            HGDIOBJ old_src = ::SelectObject(src_dc, hbmp);
            const int w = bm.bmWidth;
            const int h = bm.bmHeight;
            const int dx = rc.left + ((rc.right - rc.left) - w) / 2;
            const int dy = rc.top + ((rc.bottom - rc.top) - h) / 2;
            const COLORREF key = ::GetPixel(src_dc, 0, 0);
            HBITMAP mask_bmp = ::CreateBitmap(w, h, 1, 1, nullptr);
            HBITMAP fg_bmp = ::CreateCompatibleBitmap(hdc, w, h);
            HDC mask_dc = ::CreateCompatibleDC(hdc);
            HDC fg_dc = ::CreateCompatibleDC(hdc);
            if (mask_bmp && fg_bmp && mask_dc && fg_dc) {
                HGDIOBJ old_m = ::SelectObject(mask_dc, mask_bmp);
                HGDIOBJ old_f = ::SelectObject(fg_dc, fg_bmp);
                ::SetBkColor(src_dc, key);
                ::BitBlt(mask_dc, 0, 0, w, h, src_dc, 0, 0, SRCCOPY);
                ::BitBlt(fg_dc, 0, 0, w, h, src_dc, 0, 0, SRCCOPY);
                ::SetTextColor(fg_dc, RGB(0, 0, 0));
                ::SetBkColor(fg_dc, RGB(255, 255, 255));
                ::BitBlt(fg_dc, 0, 0, w, h, mask_dc, 0, 0, 0x00220326u); // DSna
                const int saved = ::SaveDC(hdc);
                ::SetTextColor(hdc, RGB(0, 0, 0));
                ::SetBkColor(hdc, RGB(255, 255, 255));
                ::BitBlt(hdc, dx, dy, w, h, mask_dc, 0, 0, SRCAND);
                ::BitBlt(hdc, dx, dy, w, h, fg_dc, 0, 0, SRCPAINT);
                if (saved) ::RestoreDC(hdc, saved);
                ::SelectObject(fg_dc, old_f);
                ::SelectObject(mask_dc, old_m);
            } else {
                ::BitBlt(hdc, dx, dy, w, h, src_dc, 0, 0, SRCCOPY);
            }
            if (fg_dc) ::DeleteDC(fg_dc);
            if (mask_dc) ::DeleteDC(mask_dc);
            if (fg_bmp) ::DeleteObject(fg_bmp);
            if (mask_bmp) ::DeleteObject(mask_bmp);
            ::SelectObject(src_dc, old_src);
            ::DeleteDC(src_dc);
        }
    }
    ::DeleteObject(hbmp);
}

LRESULT CALLBACK nonvisual_icon_subclass_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp,
                                              UINT_PTR id, DWORD_PTR data) {
    auto* st = reinterpret_cast<NonVisualIconState*>(data);
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC hdc = ::BeginPaint(hwnd, &ps);
        if (hdc && st) paint_nonvisual_icon_dc(hdc, hwnd, st->mod, st->bmp_id);
        ::EndPaint(hwnd, &ps);
        return 0;
    }
    if (msg == WM_PRINTCLIENT) {
        if (wp && st) paint_nonvisual_icon_dc(reinterpret_cast<HDC>(wp), hwnd, st->mod, st->bmp_id);
        return 0;
    }
    if (msg == WM_NCDESTROY) {
        ::RemoveWindowSubclass(hwnd, nonvisual_icon_subclass_proc, id);
        delete st;
    }
    return ::DefSubclassProc(hwnd, msg, wp, lp);
}

} // namespace

abi::notify_ret_t notify_window(abi::NotifyLib code, abi::notify_param_t a0, abi::notify_param_t a1) {
    const auto* lib = lib_for_data_type(window_root_type());
    if (!lib || !lib->info->m_pfnNotify) return 0;
    return lib->info->m_pfnNotify(code, a0, a1);
}

abi::notify_ret_t WINAPI host_notify_sys(abi::NotifySys cmd, abi::notify_param_t a0, abi::notify_param_t a1) {
    switch (cmd) {
        case abi::NotifySys::NesGetMainHwnd:
            if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
                return abi::NotifyPtr(g_host_main_proxy_hwnd);
            }
            return abi::NotifyPtr(g_ide_main_hwnd);
        case abi::NotifySys::NasGetFormObjectMap:
            return abi::NotifyPtr(&g_empty_form_map);
        case abi::NotifySys::NasGetLibDataTypeInfo:
            return abi::NotifyPtr(core_type_for(static_cast<uint32_t>(a0)));
        case abi::NotifySys::NasGetLangId:
            return static_cast<abi::notify_ret_t>(g_core.language);
        case abi::NotifySys::NasGetVer:
            return static_cast<abi::notify_ret_t>(0x00060000u);
        case abi::NotifySys::NasGetHbitmap: {
            if (!a0 || static_cast<int>(a1) <= 0) return 0;
            // 位图与 HUNIT 均归加载该窗体的窗口提供者所有。
            if (const auto r = notify_window(abi::NotifyLib::NasGetHbitmap, a0, a1); r != 0) {
                return r;
            }
            // 兼容传统 32 位 krnln.fne 导出函数 GetHBitmap
            if (!g_core.module || !is_legacy_core(g_core.info)) return 0;
            using GetHBitmapFn = HBITMAP(WINAPI*)(const void*, int);
            auto fn = reinterpret_cast<GetHBitmapFn>(::GetProcAddress(g_core.module, "GetHBitmap"));
            return fn ? abi::NotifyPtr(fn(reinterpret_cast<const void*>(a0), static_cast<int>(a1))) : 0;
        }
        case abi::NotifySys::NasGetJsonVTable:
            return g_core.info && g_core.info->m_pfnNotify ?
                g_core.info->m_pfnNotify(abi::NotifyLib::NasGetJsonVTable, a0, a1) : 0;
        case abi::NotifySys::NasGetPicDataType:
        case abi::NotifySys::NasDecodeImageRgba:
        case abi::NotifySys::NasFreeDecodedImage:
        case abi::NotifySys::NasCreateCwndObjectFromHwnd:
        case abi::NotifySys::NasDeleteCwndObject:
        case abi::NotifySys::NasDetachCwndObject:
        case abi::NotifySys::NasGetHwndOfCwndObject:
        case abi::NotifySys::NasAttachCwndObject:
            return notify_window(static_cast<abi::NotifyLib>(abi::Raw(cmd)), a0, a1);
        case abi::NotifySys::NasIsEwin:
            return on_host_is_ewin(reinterpret_cast<HWND>(a0)) ? 1u : 0u;
        case abi::NotifySys::NrsGetUnitPtr:
        case abi::NotifySys::NrsGetAndCheckUnitPtr:
            return on_host_get_unit_ptr(static_cast<uint32_t>(a0), static_cast<uint32_t>(a1));
        case abi::NotifySys::NrsGetUnitDataType:
            return on_host_get_unit_data_type(static_cast<uint32_t>(a0), static_cast<uint32_t>(a1));
        case abi::NotifySys::NrsGetDataTypeKind: {
            const abi::lib_data_type_info* dt = core_type_for(static_cast<uint32_t>(a0));
            if (dt) {
                const uint32_t st = abi::Raw(dt->m_dwState);
                if ((st & 0x4u) != 0u) return 2u;
                if (abi::HasFlag(dt->m_dwState, abi::DataTypeState::WindowUnit)) return 1u;
            }
            return 0u;
        }
        case abi::NotifySys::NrsGetPrgType:
            return static_cast<abi::notify_ret_t>(abi::Raw(abi::ProgramType::EditVer));
        case abi::NotifySys::NrsGetWinformCount:
            return on_host_get_winform_count();
        case abi::NotifySys::NrsGetWinformHwnd:
            return on_host_get_winform_hwnd(a0);
        case abi::NotifySys::NrsChkTabVisible:
            on_host_chk_tab_visible_by_id(static_cast<uint32_t>(a0), static_cast<uint32_t>(a1));
            return 0;
        default:
            return 0;
    }
}

bool probe_core_cwnd(abi::pfn_notify_lib_t notify) {
    if (!notify || notify(abi::NotifyLib::NasGetHwndOfCwndObject, 0, 0) != 0) return false;
    HWND w = ::CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    if (!w) return false;
    const auto hwnd = abi::NotifyPtr(w);
    const auto first = notify(abi::NotifyLib::NasCreateCwndObjectFromHwnd, hwnd, 0);
    bool ok = false;
    if (first && first != abi::nr_err) {
        const auto got = notify(abi::NotifyLib::NasGetHwndOfCwndObject, first, 0);
        const auto det = notify(abi::NotifyLib::NasDetachCwndObject, first, 0);
        notify(abi::NotifyLib::NasDeleteCwndObject, first, 0);
        ok = (got == hwnd && det == hwnd);
    }
    ::DestroyWindow(w);
    return ok;
}

HWND hwnd_of_hunit(abi::hunit_t hunit, uint32_t data_type) {
    if (!hunit) return nullptr;
    if (HWND hw = reinterpret_cast<HWND>(notify_window(abi::NotifyLib::NasGetHwndOfCwndObject, hunit, 0))) {
        return hw;
    }
    if (data_type != 0 && is_legacy_format_for_data_type(data_type)) {
        return seh_read_legacy_cwnd_hwnd(hunit);
    }
    return nullptr;
}

void destroy_hunit(abi::hunit_t hunit, uint32_t data_type) {
    if (!hunit) return;
    if (notify_window(abi::NotifyLib::NasGetHwndOfCwndObject, hunit, 0) != 0) {
        notify_window(abi::NotifyLib::NasDeleteCwndObject, hunit, 0);
        return;
    }
    if (data_type != 0 && is_legacy_format_for_data_type(data_type)) {
        if (HWND hw = seh_read_legacy_cwnd_hwnd(hunit); hw && ::IsWindow(hw)) {
            ::DestroyWindow(hw);
        }
    }
}

void install_nonvisual_icon_if_needed(HWND chwnd, uint32_t data_type, const abi::lib_data_type_info* dt) {
    if (!chwnd || !::IsWindow(chwnd) || !dt) return;
    if (!abi::HasFlag(dt->m_dwState, abi::DataTypeState::FunctionProvider)) return;
    if (dt->m_dwUnitBmpID == 0u) return;
    const CoreSlot* lib = lib_for_data_type(data_type);
    if (!lib || !lib->module) return;
    wchar_t cls[64]{};
    if (::GetClassNameW(chwnd, cls, 64) <= 0) return;
    // 仅对使用裸 Win32 STATIC 占位的非可视功能组件（如 vclbase 对话框、jedi 每日一贴等）默认绘制 3D 图标框，
    // 不干扰 ert 等已自带定制窗口类（_EL_*）与图标绘制的非可视组件。
    if (_wcsicmp(cls, L"Static") != 0) return;
    if (!::FindResourceW(lib->module, MAKEINTRESOURCEW(dt->m_dwUnitBmpID), RT_BITMAP)) return;
    DWORD_PTR existing = 0;
    if (::GetWindowSubclass(chwnd, nonvisual_icon_subclass_proc, kNonVisualIconSubclassId, &existing)) return;
    auto* st = new NonVisualIconState{lib->module, dt->m_dwUnitBmpID};
    if (!::SetWindowSubclass(chwnd, nonvisual_icon_subclass_proc, kNonVisualIconSubclassId,
                             reinterpret_cast<DWORD_PTR>(st))) {
        delete st;
    }
}

} // namespace easycore_ide::fne_host
