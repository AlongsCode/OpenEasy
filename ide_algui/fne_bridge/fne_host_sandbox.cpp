// 独立沙盒宿主：支持库槽位、CWD/目录联接隔离、代理主窗口与 SEH 安全探测

#include "fne_host_internal.hpp"

#include <winioctl.h>

#include <edk/ids.hpp>
#include <edk/runtime_identity.hpp>

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <filesystem>

namespace easycore_ide::fne_host {

CoreSlot                               g_core{};
std::unordered_map<uint16_t, CoreSlot> g_extra_libs; // slot >= 1 -> 常驻已载入第三方 .fne
DesignFormMap                          g_empty_form_map{};
HWND                                   g_ide_main_hwnd = nullptr;
// 同进程主窗口代理句柄：供支持库通过 NES_GET_MAIN_HWND 获取并执行 SetWindowLong(GWL_WNDPROC) 子类化
// 及接收外部属性编辑器进程（如 ExuiPlugin.dll -> ExuiAttributeEditor.exe）的回传消息；
// 跨进程的 EasyLens 主窗口句柄无法被 32 位宿主内支持库子类化。
HWND                                   g_host_main_proxy_hwnd = nullptr;
bool                                   g_staged_exe_dir = false;
ServerState*                           g_server_state = nullptr;

namespace {

std::vector<StagedLibCwd> g_staged_lib_cwds;
ULONGLONG                 g_proxy_last_sc_close_tick = 0;

constexpr wchar_t  kCustomizeWatchClass[] = L"EasyCoreFneProxyWatcher";
constexpr UINT_PTR kCustomizeWatchTimerId = 0x45435057u;

bool create_ntfs_directory_junction(const std::wstring& junction_dir, const std::wstring& target_dir) {
    wchar_t full_buf[4096]{};
    const DWORD full_len = ::GetFullPathNameW(target_dir.c_str(), static_cast<DWORD>(std::size(full_buf)), full_buf, nullptr);
    if (full_len == 0 || full_len >= std::size(full_buf)) return false;
    std::wstring target(full_buf, full_len);
    while (target.size() > 3 && (target.back() == L'\\' || target.back() == L'/')) {
        target.pop_back();
    }
    const std::wstring sub_name = L"\\??\\" + target;
    const std::wstring print_name = target;

    if (!::CreateDirectoryW(junction_dir.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) {
        return false;
    }
    HANDLE h = ::CreateFileW(
        junction_dir.c_str(),
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
        nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        ::RemoveDirectoryW(junction_dir.c_str());
        return false;
    }

    const size_t sub_bytes = sub_name.size() * sizeof(wchar_t);
    const size_t print_bytes = print_name.size() * sizeof(wchar_t);
    const size_t data_bytes = 8u + sub_bytes + sizeof(wchar_t) + print_bytes + sizeof(wchar_t);
    const size_t total_bytes = 8u + data_bytes;
    std::vector<uint8_t> buf(total_bytes, 0u);

    auto write_u16 = [&](size_t off, uint16_t v) { std::memcpy(buf.data() + off, &v, sizeof(v)); };
    auto write_u32 = [&](size_t off, uint32_t v) { std::memcpy(buf.data() + off, &v, sizeof(v)); };
    write_u32(0, IO_REPARSE_TAG_MOUNT_POINT);
    write_u16(4, static_cast<uint16_t>(data_bytes));
    write_u16(6, 0u);
    write_u16(8, 0u);
    write_u16(10, static_cast<uint16_t>(sub_bytes));
    write_u16(12, static_cast<uint16_t>(sub_bytes + sizeof(wchar_t)));
    write_u16(14, static_cast<uint16_t>(print_bytes));
    std::memcpy(buf.data() + 16, sub_name.data(), sub_bytes);
    std::memcpy(buf.data() + 16 + sub_bytes + sizeof(wchar_t), print_name.data(), print_bytes);

    DWORD bytes_ret = 0;
    const BOOL ok = ::DeviceIoControl(
        h, FSCTL_SET_REPARSE_POINT, buf.data(), static_cast<DWORD>(buf.size()),
        nullptr, 0, &bytes_ret, nullptr);
    ::CloseHandle(h);
    if (!ok) {
        ::RemoveDirectoryW(junction_dir.c_str());
        return false;
    }
    return true;
}

HWND find_visible_embedded_editor_child(HWND proxy_hwnd, DWORD self_pid) {
    if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return nullptr;
    for (HWND ch = ::GetWindow(proxy_hwnd, GW_CHILD); ch; ch = ::GetWindow(ch, GW_HWNDNEXT)) {
        const LONG style = ::GetWindowLongW(ch, GWL_STYLE);
        // 父窗口尚未显示时 IsWindowVisible(ch) 恒为 FALSE，必须检查子窗口自身的 WS_VISIBLE 样式位。
        if ((style & WS_VISIBLE) == 0) continue;
        RECT rc{};
        const bool has_rc = (::GetWindowRect(ch, &rc) != FALSE);
        const int w = has_rc ? (rc.right - rc.left) : 0;
        const int h = has_rc ? (rc.bottom - rc.top) : 0;
        DWORD child_pid = 0;
        ::GetWindowThreadProcessId(ch, &child_pid);
        if (child_pid != 0 && child_pid != self_pid) {
            if (w >= 64 && h >= 64) return ch;
            continue;
        }
        wchar_t cls[64]{};
        ::GetClassNameW(ch, cls, 64);
        if (::_wcsicmp(cls, L"#32770") != 0 && w >= 120 && h >= 80) {
            return ch;
        }
    }
    return nullptr;
}

LRESULT CALLBACK host_main_proxy_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SYSCOMMAND && (wp & 0xFFF0u) == SC_CLOSE) {
        // 第三方插件（如 ExuiPlugin.dll）把顶层主窗的 WM_CLOSE 视为“宿主 IDE 退出”，
        // 会销毁常驻编辑会话导致下次再点属性无效；优先把关闭请求转发给嵌入子窗口走常规取消流程，
        // 若子窗口 1.5 秒内未关闭且用户再次点击 ×，再回退到 WM_CLOSE 取消。
        if (HWND child = find_visible_embedded_editor_child(hwnd, ::GetCurrentProcessId())) {
            const ULONGLONG now = ::GetTickCount64();
            if (g_proxy_last_sc_close_tick == 0 || (now - g_proxy_last_sc_close_tick) > 1500ull) {
                g_proxy_last_sc_close_tick = now;
                ::PostMessageW(child, WM_CLOSE, 0, 0);
                return 0;
            }
            g_proxy_last_sc_close_tick = 0;
        }
    }
    if (msg == WM_CLOSE) {
        // 第三方支持库插件（如 ExuiPlugin.dll）会长期子类化并缓存该代理句柄；
        // 若插件未拦截 WM_CLOSE，仅隐藏而不销毁窗口，避免后续再次编辑属性时句柄失效。
        ::ShowWindow(hwnd, SW_HIDE);
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

void position_proxy_for_customize(HWND proxy_hwnd, HWND ide_hwnd) {
    if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return;
    RECT work{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
    HMONITOR mon = (ide_hwnd && ::IsWindow(ide_hwnd))
        ? ::MonitorFromWindow(ide_hwnd, MONITOR_DEFAULTTONEAREST)
        : ::MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        }
    }
    const int work_w = std::max<int>(480, static_cast<int>(work.right - work.left));
    const int work_h = std::max<int>(360, static_cast<int>(work.bottom - work.top));
    int want_w = std::min(work_w, 1300);
    int want_h = std::min(work_h, 780);
    int x = work.left + (work_w - want_w) / 2;
    int y = work.top + (work_h - want_h) / 2;
    RECT orc{};
    if (ide_hwnd && ::IsWindow(ide_hwnd) && ::GetWindowRect(ide_hwnd, &orc)) {
        const int ow = static_cast<int>(orc.right - orc.left);
        const int oh = static_cast<int>(orc.bottom - orc.top);
        if (ow >= 480 && oh >= 360) {
            want_w = std::clamp(std::max(ow, 1280), 480, work_w);
            want_h = std::clamp(std::max(oh, 760), 360, work_h);
            const int cx = orc.left + ow / 2;
            const int cy = orc.top + oh / 2;
            x = std::clamp(cx - want_w / 2, static_cast<int>(work.left), static_cast<int>(work.right) - want_w);
            y = std::clamp(cy - want_h / 2, static_cast<int>(work.top), static_cast<int>(work.bottom) - want_h);
        }
    }
    ::SetWindowPos(proxy_hwnd, nullptr, x, y, want_w, want_h,
                   SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
}

bool is_rect_substantially_on_work_area(const RECT& rc) {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return false;
    HMONITOR mon = ::MonitorFromRect(&rc, MONITOR_DEFAULTTONULL);
    if (!mon) return false;
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!::GetMonitorInfoW(mon, &mi)) return false;
    RECT inter{};
    if (!::IntersectRect(&inter, &rc, &mi.rcWork)) return false;
    if (rc.top < mi.rcWork.top) return false;
    const int rw = static_cast<int>(rc.right - rc.left);
    const int rh = static_cast<int>(rc.bottom - rc.top);
    const int iw = static_cast<int>(inter.right - inter.left);
    const int ih = static_cast<int>(inter.bottom - inter.top);
    return iw >= std::min(rw, 120) && ih >= std::min(rh, 48);
}

void bring_popup_to_front(HWND popup, HWND ide_hwnd) {
    if (!popup || !::IsWindow(popup)) return;
    HWND fg = ::GetForegroundWindow();
    const DWORD self_tid = ::GetCurrentThreadId();
    const DWORD fg_tid = fg ? ::GetWindowThreadProcessId(fg, nullptr) : 0;
    const bool attached = (fg_tid != 0 && fg_tid != self_tid) &&
                          (::AttachThreadInput(fg_tid, self_tid, TRUE) != FALSE);
    // 跨进程沙盒弹窗由子进程创建，短暂脉冲 HWND_TOPMOST -> HWND_NOTOPMOST 可立即越过主 IDE 窗口置前，
    // 同时不永久保持 Topmost，避免遮挡用户切换到其他应用时的窗口。
    ::SetWindowPos(popup, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    ::SetWindowPos(popup, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    ::BringWindowToTop(popup);
    ::SetForegroundWindow(popup);
    ::SetActiveWindow(popup);
    if (attached) {
        ::AttachThreadInput(fg_tid, self_tid, FALSE);
    }
    (void)ide_hwnd;
}

void center_popup_on_ide_monitor(HWND popup, HWND ide_hwnd) {
    if (!popup || !::IsWindow(popup)) return;
    RECT pr{};
    if (!::GetWindowRect(popup, &pr)) return;
    const int pw = std::max<int>(1, static_cast<int>(pr.right - pr.left));
    const int ph = std::max<int>(1, static_cast<int>(pr.bottom - pr.top));

    const bool ide_valid = ide_hwnd && ::IsWindow(ide_hwnd) && ::IsWindowVisible(ide_hwnd) && !::IsIconic(ide_hwnd);
    HMONITOR mon = nullptr;
    if (ide_valid) {
        mon = ::MonitorFromWindow(ide_hwnd, MONITOR_DEFAULTTONULL);
    }
    if (!mon) {
        POINT pt{};
        ::GetCursorPos(&pt);
        mon = ::MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    }
    RECT work{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
    if (mon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (::GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
    }

    RECT irc{};
    const bool has_ide_rect = ide_valid && ::GetWindowRect(ide_hwnd, &irc) &&
                              is_rect_substantially_on_work_area(irc);
    auto compute_pos = [&](int w, int h) -> POINT {
        int x = work.left + (static_cast<int>(work.right - work.left) - w) / 2;
        int y = work.top + (static_cast<int>(work.bottom - work.top) - h) / 2;
        if (has_ide_rect) {
            x = irc.left + (static_cast<int>(irc.right - irc.left) - w) / 2;
            y = irc.top + (static_cast<int>(irc.bottom - irc.top) - h) / 2;
        }
        const int max_x = std::max<int>(work.left, static_cast<int>(work.right) - w);
        const int max_y = std::max<int>(work.top, static_cast<int>(work.bottom) - h);
        x = std::clamp(x, static_cast<int>(work.left), max_x);
        y = std::clamp(y, static_cast<int>(work.top), max_y);
        return POINT{x, y};
    };

    const POINT p1 = compute_pos(pw, ph);
    ::SetWindowPos(popup, HWND_TOP, p1.x, p1.y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
    // 跨不同 DPI 显示器移动后若弹窗按 PMv2 缩放改变了尺寸，再按新尺寸居中一次。
    RECT pr2{};
    if (::GetWindowRect(popup, &pr2)) {
        const int pw2 = std::max<int>(1, static_cast<int>(pr2.right - pr2.left));
        const int ph2 = std::max<int>(1, static_cast<int>(pr2.bottom - pr2.top));
        if (pw2 != pw || ph2 != ph) {
            const POINT p2 = compute_pos(pw2, ph2);
            ::SetWindowPos(popup, HWND_TOP, p2.x, p2.y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
        }
    }
    bring_popup_to_front(popup, ide_hwnd);
}

BOOL CALLBACK snapshot_preexisting_popups_enum_proc(HWND w, LPARAM lp) {
    auto* st = reinterpret_cast<CustomizeProxyWatchState*>(lp);
    if (!st || !w) return TRUE;
    if (!::IsWindowVisible(w)) return TRUE;
    if ((static_cast<DWORD>(::GetWindowLongW(w, GWL_STYLE)) & WS_CHILD) != 0) return TRUE;
    DWORD pid = 0;
    ::GetWindowThreadProcessId(w, &pid);
    if (pid == st->self_pid) {
        st->preexisting_popups.insert(w);
    }
    return TRUE;
}

struct RescueCandidate {
    HWND hwnd = nullptr;
    bool needs_center = false;
};

struct RescuePopupEnumContext {
    CustomizeProxyWatchState*    st = nullptr;
    std::vector<RescueCandidate> candidates;
};

BOOL CALLBACK rescue_offscreen_popup_enum_proc(HWND w, LPARAM lp) {
    auto* ctx = reinterpret_cast<RescuePopupEnumContext*>(lp);
    if (!ctx || !ctx->st || !w) return TRUE;
    auto* st = ctx->st;
    if (w == st->proxy_hwnd) return TRUE;
    if (st->preexisting_popups.contains(w) || st->handled_popups.contains(w)) return TRUE;
    if (!::IsWindowVisible(w) || !::IsWindowEnabled(w) || ::IsIconic(w)) return TRUE;

    DWORD pid = 0;
    ::GetWindowThreadProcessId(w, &pid);
    if (pid != st->self_pid) return TRUE;

    const DWORD style = static_cast<DWORD>(::GetWindowLongW(w, GWL_STYLE));
    if ((style & WS_CHILD) != 0) return TRUE;
    const DWORD ex_style = static_cast<DWORD>(::GetWindowLongW(w, GWL_EXSTYLE));
    if ((ex_style & (WS_EX_NOACTIVATE | WS_EX_TRANSPARENT)) != 0) return TRUE;

    wchar_t cls[64]{};
    ::GetClassNameW(w, cls, static_cast<int>(std::size(cls)));
    if (::_wcsicmp(cls, L"EasyCoreFneOffscreenHost") == 0 ||
        ::_wcsicmp(cls, kHostMainProxyClass) == 0 ||
        ::_wcsicmp(cls, kCustomizeWatchClass) == 0 ||
        ::_wcsicmp(cls, L"ComboLBox") == 0 ||
        ::_wcsicmp(cls, L"#32768") == 0 ||
        ::_wcsicmp(cls, L"SysShadow") == 0 ||
        ::_wcsicmp(cls, L"tooltips_class32") == 0 ||
        ::_wcsicmp(cls, L"IME") == 0 ||
        ::_wcsicmp(cls, L"MSCTFIME UI") == 0 ||
        ::_wcsicmp(cls, L"CiceroUIWndFrame") == 0) {
        return TRUE;
    }
    if (::_wcsicmp(cls, L"#32770") != 0 && (style & WS_CAPTION) == 0) {
        return TRUE;
    }

    RECT rc{};
    if (!::GetWindowRect(w, &rc)) return TRUE;
    const int wpx = static_cast<int>(rc.right - rc.left);
    const int hpx = static_cast<int>(rc.bottom - rc.top);
    if (wpx < 60 || hpx < 40) return TRUE;

    bool owned_by_offscreen = false;
    if (HWND owner = ::GetWindow(w, GW_OWNER); owner && ::IsWindow(owner)) {
        wchar_t ocls[64]{};
        ::GetClassNameW(owner, ocls, static_cast<int>(std::size(ocls)));
        owned_by_offscreen = (::_wcsicmp(ocls, L"EasyCoreFneOffscreenHost") == 0);
    }

    const bool needs_center = (!::IsZoomed(w) && !is_rect_substantially_on_work_area(rc)) || owned_by_offscreen;
    ctx->candidates.push_back(RescueCandidate{w, needs_center});
    return TRUE;
}

LRESULT CALLBACK customize_proxy_watch_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_TIMER && wp == kCustomizeWatchTimerId) {
        auto* st = reinterpret_cast<CustomizeProxyWatchState*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (st && st->proxy_hwnd && ::IsWindow(st->proxy_hwnd)) {
            HWND child = find_visible_embedded_editor_child(st->proxy_hwnd, st->self_pid);
            if (child) {
                if (!st->shown || !::IsWindowVisible(st->proxy_hwnd)) {
                    wchar_t ctitle[256]{};
                    const int tlen = ::GetWindowTextW(child, ctitle, 256);
                    if (tlen > 0) {
                        ::SetWindowTextW(st->proxy_hwnd, ctitle);
                    } else if (!st->fallback_title.empty()) {
                        ::SetWindowTextW(st->proxy_hwnd, st->fallback_title.c_str());
                    }
                    ::EnableWindow(st->proxy_hwnd, TRUE);
                    ::ShowWindow(st->proxy_hwnd, SW_SHOW);
                    ::SetWindowPos(st->proxy_hwnd, HWND_TOP, 0, 0, 0, 0,
                                   SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
                    ::SetForegroundWindow(st->proxy_hwnd);
                    RECT cr{};
                    if (::GetClientRect(st->proxy_hwnd, &cr)) {
                        ::PostMessageW(st->proxy_hwnd, WM_SIZE, SIZE_RESTORED,
                                       MAKELPARAM(cr.right - cr.left, cr.bottom - cr.top));
                    }
                    st->shown = true;
                }
            } else if (st->shown) {
                ::PostMessageW(st->proxy_hwnd, WM_NULL, 0, 0);
            }
            // Exui 嵌入式编辑器已显示在 proxy_hwnd 内时，不干扰代理窗口。
            if (!st->shown) {
                std::erase_if(st->handled_popups, [](HWND h) {
                    return !::IsWindow(h) || !::IsWindowVisible(h);
                });
                std::erase_if(st->preexisting_popups, [](HWND h) {
                    return !::IsWindow(h);
                });
                // 通用矫正：支持库自定义属性弹窗（如 iext/iext3 或任意第三方 .fne）首次弹出时按自底向上顺序
                // 立即置前显示在主 IDE 上方；若落于屏外或以离屏设计宿主为父窗，则一并拉回 IDE 所在屏幕居中。
                RescuePopupEnumContext enum_ctx{st, {}};
                ::EnumWindows(&rescue_offscreen_popup_enum_proc, reinterpret_cast<LPARAM>(&enum_ctx));
                for (auto it = enum_ctx.candidates.rbegin(); it != enum_ctx.candidates.rend(); ++it) {
                    HWND popup = it->hwnd;
                    if (!::IsWindow(popup) || !::IsWindowVisible(popup)) continue;
                    if (it->needs_center) {
                        center_popup_on_ide_monitor(popup, st->ide_hwnd);
                    } else {
                        bring_popup_to_front(popup, st->ide_hwnd);
                    }
                    st->handled_popups.insert(popup);
                }
            }
        }
        return 0;
    }
    return ::DefWindowProcW(hwnd, msg, wp, lp);
}

const edk::platform::platform_support_table* seh_query_platform_table(const abi::lib_info* info) {
    if (!info || !info->m_pfnNotify) return nullptr;
    __try {
        const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetPlatformTable, 0, 0);
        const auto raw = static_cast<uintptr_t>(r);
        if (r == 0 || r == abi::Raw(abi::NotifyResult::Err) || raw < 0x10000u ||
            raw > (static_cast<uintptr_t>(-1) - 0x10000u)) {
            return nullptr;
        }
        return reinterpret_cast<const edk::platform::platform_support_table*>(raw);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

} // namespace

const edk::attrs::attr_schema_table* seh_query_attr_schema_table(const abi::lib_info* info) {
    if (!info || !info->m_pfnNotify) return nullptr;
    __try {
        const auto r = info->m_pfnNotify(abi::NotifyLib::NasGetAttrSchema, 0, 0);
        if (r == 0 || r == abi::Raw(abi::NotifyResult::Err)) return nullptr;
        return reinterpret_cast<const edk::attrs::attr_schema_table*>(static_cast<uintptr_t>(r));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

const CoreSlot* lib_slot_for(uint16_t slot) {
    if (slot == 0u) return g_core.info ? &g_core : nullptr;
    auto it = g_extra_libs.find(slot);
    return (it != g_extra_libs.end() && it->second.info) ? &it->second : nullptr;
}

bool is_win32_provider(const abi::lib_info* info) {
    return info && info->m_szGuid && edk::runtime::same_id(info->m_szGuid, abi::kWin32LibraryGuid);
}

bool is_legacy_core(const abi::lib_info* info) {
    return info && info->m_szGuid && edk::runtime::from_guid(info->m_szGuid) == edk::runtime::CoreKind::Legacy;
}

uint32_t window_root_type() {
    if (is_legacy_core(g_core.info)) return 0x00010001u;
    for (const auto& [slot, lib] : g_extra_libs)
        if (is_win32_provider(lib.info)) return ((static_cast<uint32_t>(slot) + 1u) << 16) | 1u;
    return 0;
}

const CoreSlot* lib_for_data_type(uint32_t data_type) {
    const uint32_t slot1 = data_type >> 16;
    if (slot1 == 0u) return nullptr;
    return lib_slot_for(static_cast<uint16_t>(slot1 - 1u));
}

abi::lang lang_for_data_type(uint32_t data_type) {
    if (const auto* lib = lib_for_data_type(data_type)) return lib->language;
    return g_core.language;
}

const abi::lib_data_type_info* core_type_for(uint32_t data_type) {
    const auto* lib = lib_for_data_type(data_type);
    if (!lib || !lib->info || !lib->info->m_pDataType) return nullptr;
    const uint32_t idx = (data_type & 0xFFFFu) - 1u;
    if (idx >= static_cast<uint32_t>(lib->info->m_nDataTypeCount)) return nullptr;
    return &lib->info->m_pDataType[idx];
}

uint32_t find_window_type_by_name(std::string_view name_utf8) {
    const uint32_t root = window_root_type();
    const auto* provider = lib_for_data_type(root);
    if (!provider || !provider->info->m_pDataType) return 0;
    for (int32_t i = 0; i < provider->info->m_nDataTypeCount; ++i) {
        const auto& dt = provider->info->m_pDataType[i];
        if (dt.m_szName && decode_lib_str(dt.m_szName, provider->language) == name_utf8) {
            return (root & 0xffff0000u) | static_cast<uint32_t>(i + 1);
        }
    }
    return 0;
}

void cleanup_staged_lib_cwds() {
    wchar_t tmp[MAX_PATH]{};
    if (::GetTempPathW(MAX_PATH, tmp) > 0) {
        ::SetCurrentDirectoryW(tmp);
    }
    for (auto it = g_staged_lib_cwds.rbegin(); it != g_staged_lib_cwds.rend(); ++it) {
        if (!it->junction_dir.empty()) ::RemoveDirectoryW(it->junction_dir.c_str());
        if (!it->lib_dir.empty()) ::RemoveDirectoryW(it->lib_dir.c_str());
        if (!it->root_dir.empty()) ::RemoveDirectoryW(it->root_dir.c_str());
    }
    g_staged_lib_cwds.clear();
}

// 部分传统 32 位支持库（如 ExuiKrnln.fne）在 DllMain 中以相对工作目录的路径
// `"lib\\<stem>\\..."` 载入附加插件 DLL。加载前确保工作目录满足该约定。
void prepare_library_cwd_for_load(const std::wstring& fne_wpath, uint16_t slot) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path fne_path(fne_wpath);
    const fs::path fne_dir = fne_path.parent_path();
    const std::wstring stem = fne_path.stem().wstring();
    if (fne_dir.empty() || stem.empty()) return;

    const fs::path sibling_companion_dir = fne_dir / stem;
    const bool has_sibling_companion_dir = fs::is_directory(sibling_companion_dir, ec) && !ec;
    bool has_flat_companion_files = false;
    if (!has_sibling_companion_dir) {
        const fs::path parent_dir = fne_dir.parent_path();
        const bool is_native_target_dir = !parent_dir.empty() && _wcsicmp(parent_dir.filename().c_str(), L"native") == 0;
        const bool is_stem_named_dir = _wcsicmp(fne_dir.filename().c_str(), stem.c_str()) == 0;
        if (is_native_target_dir || is_stem_named_dir) {
            ec.clear();
            for (const auto& entry : fs::directory_iterator(fne_dir, ec)) {
                if (ec) break;
                std::error_code fec;
                if (!entry.is_regular_file(fec) || fec) continue;
                const std::wstring ext = entry.path().extension().wstring();
                if (_wcsicmp(ext.c_str(), L".dll") == 0 || _wcsicmp(ext.c_str(), L".exe") == 0) {
                    has_flat_companion_files = true;
                    break;
                }
            }
        }
    }

    if (g_staged_exe_dir && (has_sibling_companion_dir || has_flat_companion_files)) {
        wchar_t exe_buf[MAX_PATH]{};
        const DWORD exe_len = ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
        if (exe_len > 0 && exe_len < MAX_PATH) {
            const fs::path exe_dir = fs::path(exe_buf).parent_path();
            const fs::path lib_dir = exe_dir / L"lib";
            if (::CreateDirectoryW(lib_dir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
                const fs::path jdir = lib_dir / stem;
                const fs::path target_dir = has_sibling_companion_dir ? sibling_companion_dir : fne_dir;
                ::RemoveDirectoryW(jdir.c_str());
                if (create_ntfs_directory_junction(jdir.wstring(), target_dir.wstring())) {
                    g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), lib_dir.wstring(), {}});
                    ::SetCurrentDirectoryW(exe_dir.c_str());
                    return;
                }
            }
        }
    }

    const std::wstring dir_name = fne_dir.filename().wstring();
    if (_wcsicmp(dir_name.c_str(), L"lib") == 0 && fne_dir.has_parent_path()) {
        ::SetCurrentDirectoryW(fne_dir.parent_path().c_str());
        return;
    }

    if (!has_sibling_companion_dir && !has_flat_companion_files) {
        return;
    }

    wchar_t tmp_buf[MAX_PATH]{};
    const DWORD tmp_len = ::GetTempPathW(MAX_PATH, tmp_buf);
    if (tmp_len == 0 || tmp_len >= MAX_PATH) return;

    const fs::path stage_root = fs::path(tmp_buf) /
        (L"easy_fne_cwd_" + std::to_wstring(::GetCurrentProcessId()) + L"_" +
         std::to_wstring(slot) + L"_" + std::to_wstring(g_staged_lib_cwds.size()));
    if (!::CreateDirectoryW(stage_root.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) {
        return;
    }

    if (has_sibling_companion_dir) {
        const fs::path jdir = stage_root / L"lib";
        if (create_ntfs_directory_junction(jdir.wstring(), fne_dir.wstring())) {
            g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), {}, stage_root.wstring()});
            ::SetCurrentDirectoryW(stage_root.c_str());
            return;
        }
    } else if (has_flat_companion_files) {
        const fs::path ldir = stage_root / L"lib";
        if (::CreateDirectoryW(ldir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
            const fs::path jdir = ldir / stem;
            if (create_ntfs_directory_junction(jdir.wstring(), fne_dir.wstring())) {
                g_staged_lib_cwds.push_back(StagedLibCwd{jdir.wstring(), ldir.wstring(), stage_root.wstring()});
                ::SetCurrentDirectoryW(stage_root.c_str());
                return;
            }
            ::RemoveDirectoryW(ldir.c_str());
        }
    }
    ::RemoveDirectoryW(stage_root.c_str());
}

HWND ensure_host_main_proxy_window(HINSTANCE hinst) {
    if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
        return g_host_main_proxy_hwnd;
    }
    WNDCLASSW wc{};
    if (!::GetClassInfoW(hinst, kHostMainProxyClass, &wc)) {
        wc.lpfnWndProc = &host_main_proxy_wndproc;
        wc.hInstance = hinst;
        wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.lpszClassName = kHostMainProxyClass;
        ::RegisterClassW(&wc);
    }
    g_host_main_proxy_hwnd = ::CreateWindowExW(
        0,
        kHostMainProxyClass,
        L"自定义属性编辑器",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 760,
        nullptr, nullptr, hinst, nullptr);
    return g_host_main_proxy_hwnd;
}

void destroy_host_main_proxy_window() {
    if (g_host_main_proxy_hwnd && ::IsWindow(g_host_main_proxy_hwnd)) {
        ::DestroyWindow(g_host_main_proxy_hwnd);
    }
    g_host_main_proxy_hwnd = nullptr;
}

void cleanup_all_libraries() {
    for (auto& kv : g_extra_libs) {
        if (kv.second.module) ::FreeLibrary(kv.second.module);
    }
    g_extra_libs.clear();
    if (g_core.module) {
        ::FreeLibrary(g_core.module);
        g_core = {};
    }
}

CustomizeProxyHostScope::CustomizeProxyHostScope(HINSTANCE hinst, HWND proxy_hwnd, HWND ide_hwnd,
                                                 const std::wstring& title) {
    st.proxy_hwnd = proxy_hwnd;
    st.ide_hwnd = ide_hwnd;
    st.fallback_title = title.empty() ? L"自定义属性编辑器" : title;
    st.self_pid = ::GetCurrentProcessId();
    if (!proxy_hwnd || !::IsWindow(proxy_hwnd)) return;
    ::SetWindowTextW(proxy_hwnd, st.fallback_title.c_str());
    position_proxy_for_customize(proxy_hwnd, ide_hwnd);
    ::EnumWindows(&snapshot_preexisting_popups_enum_proc, reinterpret_cast<LPARAM>(&st));

    WNDCLASSW wc{};
    if (!::GetClassInfoW(hinst, kCustomizeWatchClass, &wc)) {
        wc.lpfnWndProc = &customize_proxy_watch_wndproc;
        wc.hInstance = hinst;
        wc.lpszClassName = kCustomizeWatchClass;
        ::RegisterClassW(&wc);
    }
    watcher = ::CreateWindowExW(0, kCustomizeWatchClass, L"", 0, 0, 0, 0, 0,
                                HWND_MESSAGE, nullptr, hinst, nullptr);
    if (watcher) {
        ::SetWindowLongPtrW(watcher, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
        ::SetTimer(watcher, kCustomizeWatchTimerId, 15u, nullptr);
    }
}

CustomizeProxyHostScope::~CustomizeProxyHostScope() {
    g_proxy_last_sc_close_tick = 0;
    if (watcher && ::IsWindow(watcher)) {
        ::KillTimer(watcher, kCustomizeWatchTimerId);
        ::SetWindowLongPtrW(watcher, GWLP_USERDATA, 0);
        ::DestroyWindow(watcher);
    }
    if (st.proxy_hwnd && ::IsWindow(st.proxy_hwnd) && ::IsWindowVisible(st.proxy_hwnd)) {
        ::ShowWindow(st.proxy_hwnd, SW_HIDE);
    }
}

// SEH 探测：逐个触碰组件类型属性表里的名称 / 说明 / 候选串指针，防止无效指针导致 32 位宿主进程异常退出。
bool seh_touch_cstr(const char* s) {
    if (!s) return true;
    if (reinterpret_cast<uintptr_t>(s) < 0x10000u) return false;
    __try {
        for (int n = 0; n < 65536; ++n) {
            if (s[n] == '\0') return true;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_touch_zz(const char* s) {
    if (!s) return true;
    if (reinterpret_cast<uintptr_t>(s) < 0x10000u) return false;
    __try {
        int n = 0;
        while (n < 262144) {
            if (s[n] == '\0') {
                if (s[n + 1] == '\0') return true;
            }
            ++n;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_touch_bytes(const void* p, size_t n) {
    if (!p || n == 0) return true;
    if (reinterpret_cast<uintptr_t>(p) < 0x10000u || n > 64u * 1024u * 1024u) return false;
    __try {
        const auto* b = static_cast<const volatile uint8_t*>(p);
        for (size_t off = 0; off < n; off += 4096) {
            (void)b[off];
        }
        (void)b[n - 1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_probe_arg_table(const abi::arg_info* args, int32_t count) {
    if (!args || count <= 0) return true;
    if (count > 256 || !seh_touch_bytes(args, static_cast<size_t>(count) * sizeof(abi::arg_info))) {
        return false;
    }
    for (int32_t i = 0; i < count; ++i) {
        const auto& a = args[i];
        if (!seh_touch_cstr(a.m_szName) || !seh_touch_cstr(a.m_szExplain)) {
            return false;
        }
    }
    return true;
}

bool seh_probe_property_table(const abi::lib_data_type_info* dt) {
    if (!dt || !dt->m_pPropertyBegin || dt->m_nPropertyCount <= 0) return true;
    if (dt->m_nPropertyCount > 4096) return false;
    for (int32_t i = 0; i < dt->m_nPropertyCount; ++i) {
        const abi::unit_property* p = nullptr;
        __try {
            p = &dt->m_pPropertyBegin[i];
            volatile int16_t t = static_cast<int16_t>(p->m_shtType);
            (void)t;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            return false;
        }
        if (!seh_touch_cstr(p->m_szName) || !seh_touch_cstr(p->m_szEgName) ||
            !seh_touch_cstr(p->m_szExplain) || !seh_touch_zz(p->m_szzPickStr)) {
            return false;
        }
    }
    return true;
}

bool seh_get_property_data(abi::pfn_get_property_data_t fn, abi::hunit_t hunit,
                           int32_t prop_idx, abi::unit_property_value* out_val,
                           DWORD* out_exc) {
    if (out_exc) *out_exc = 0;
    if (!fn || !hunit || !out_val) return false;
    __try {
        return fn(hunit, prop_idx, out_val) != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_exc) *out_exc = ::GetExceptionCode();
        return false;
    }
}

bool seh_set_property_data(abi::pfn_notify_property_changed_t fn, abi::hunit_t hunit,
                           int32_t prop_idx, abi::unit_property_value* val,
                           char** tip_raw, abi::bool_t* out_need_recreate,
                           DWORD* out_exc) {
    if (out_exc) *out_exc = 0;
    if (out_need_recreate) *out_need_recreate = 0;
    if (!fn || !hunit || !val) return false;
    __try {
        const abi::bool_t r = fn(hunit, prop_idx, val, tip_raw);
        if (out_need_recreate) *out_need_recreate = r;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (out_exc) *out_exc = ::GetExceptionCode();
        return false;
    }
}

HGLOBAL seh_get_all_property_data(abi::pfn_get_all_property_data_t fn, abi::hunit_t hunit) {
    if (!fn || !hunit) return nullptr;
    __try {
        return reinterpret_cast<HGLOBAL>(fn(hunit));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

HGLOBAL seh_convert_design_properties(PfnWin32ConvertDesignProperties fn, int32_t type_idx,
                                      abi::byte_t* data, int32_t* size, int32_t to_gbk) {
    if (!fn || !data || !size || *size <= 0) return nullptr;
    __try {
        return fn(type_idx, data, size, to_gbk);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *size = 0;
        return nullptr;
    }
}

bool seh_invoke_customize(abi::pfn_dlg_init_customize_data_t fn, abi::hunit_t hunit,
                          int32_t prop_idx, abi::bool_t* modified) {
    if (!fn || !hunit || !modified) return false;
    __try {
        fn(hunit, prop_idx, modified, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *modified = 0;
        return false;
    }
}

bool seh_query_lib_info(HMODULE mod, abi::pfn_notify_sys_t notify_sys,
                        const abi::lib_info*& out_info, DWORD& out_exc_code) {
    out_info = nullptr;
    out_exc_code = 0;
    __try {
        auto get_inf = reinterpret_cast<abi::pfn_get_lib_info_t>(
            ::GetProcAddress(mod, abi::kFuncNameGetLibInfo));
        if (!get_inf) return false;
        const abi::lib_info* info = get_inf();
        if (!info || !abi::is_supported_lib_format_ver(info->m_dwLibFormatVer)) return false;
        if (notify_sys && info->m_pfnNotify) {
            info->m_pfnNotify(abi::NotifyLib::SysNotifyFunction,
                              reinterpret_cast<abi::notify_param_t>(notify_sys), 0);
        }
        out_info = info;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        out_exc_code = ::GetExceptionCode();
        out_info = nullptr;
        return false;
    }
}

bool is_readable_mem_range(const void* ptr, size_t bytes) {
    if (!ptr || bytes == 0) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if (::VirtualQuery(ptr, &mbi, sizeof(mbi)) != sizeof(mbi)) return false;
    if (mbi.State != MEM_COMMIT || (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) != 0) return false;
    constexpr DWORD kReadMask = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((mbi.Protect & kReadMask) == 0) return false;
    const auto base = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
    const auto addr = reinterpret_cast<uintptr_t>(ptr);
    return addr >= base && (base + mbi.RegionSize - addr) >= bytes;
}

std::optional<edk::platform::TableSnapshot> query_platform_table_safe(const abi::lib_info* info) {
    const auto* tbl = seh_query_platform_table(info);
    if (!tbl || !is_readable_mem_range(tbl, sizeof(edk::platform::platform_support_table))) return std::nullopt;
    if (!edk::platform::is_valid_table(tbl)) return std::nullopt;
    if (tbl->override_count > 0u &&
        !is_readable_mem_range(tbl->overrides,
                               static_cast<size_t>(tbl->override_count) * sizeof(edk::platform::platform_override))) {
        return std::nullopt;
    }
    return edk::platform::TableSnapshot::from_abi_table(*tbl);
}

} // namespace easycore_ide::fne_host
