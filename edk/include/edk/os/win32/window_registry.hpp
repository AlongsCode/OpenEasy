#pragma once

// Win32 通用控件初始化、WindowRegistry（NAS 1007–1011）、CustomWindowClass 与宿主封装辅助。

#ifndef _WIN32
#error "edk/os/win32/window_registry.hpp is Windows-only. Include edk/os/ui_handle.hpp for OS-neutral code."
#endif

#include "../ui_handle.hpp"
#include "utf8.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace edk::os::win32 {

// ============================================================================
// Common Controls One-Time Initializer
// ============================================================================
inline bool ensure_common_controls(
    DWORD icc = ICC_WIN95_CLASSES | ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_TREEVIEW_CLASSES) noexcept
{
    INITCOMMONCONTROLSEX icex{};
    icex.dwSize = sizeof(icex);
    icex.dwICC = icc;
    return ::InitCommonControlsEx(&icex) != FALSE;
}

// ============================================================================
// Concrete Win32 HWND Registry (NAS 1007–1011)
// ============================================================================
struct Win32IsWindowAlive {
    [[nodiscard]] bool operator()(HWND hWnd) const noexcept {
        return hWnd != nullptr && ::IsWindow(hWnd) != FALSE;
    }
};

struct Win32DestroyWindow {
    void operator()(HWND hWnd) const noexcept {
        if (hWnd != nullptr && ::IsWindow(hWnd) != FALSE) {
            ::DestroyWindow(hWnd);
        }
    }
};

class WindowRegistry
    : public edk::os::ui::WindowHandleRegistry<HWND, Win32IsWindowAlive, Win32DestroyWindow> {
public:
    using base_type = edk::os::ui::WindowHandleRegistry<HWND, Win32IsWindowAlive, Win32DestroyWindow>;

    explicit WindowRegistry(bool destroy_window_on_delete = true)
        : base_type(), destroy_window_on_delete_(destroy_window_on_delete) {}

    void set_destroy_window_on_delete(bool enabled) noexcept {
        destroy_window_on_delete_ = enabled;
    }

    [[nodiscard]] bool destroy_window_on_delete() const noexcept {
        return destroy_window_on_delete_;
    }

    // Dispatch NotifyLib 1007–1011 directly for ERT / Win32 hosts:
    //   - 1007(hwnd, 0)       -> creates permanent wrapper; rejects null, !IsWindow, or duplicate HWND.
    //   - 1008(hunit, flags)  -> deletes wrapper; if still attached && flags == 0 && destroy_window_on_delete_,
    //                            destroys HWND via ::DestroyWindow; if detached or flags != 0, keeps HWND alive.
    //   - 1009(hunit, 0)      -> detaches and returns HWND without destroying HWND or deleting wrapper.
    //   - 1010(hunit, 0)      -> returns attached live HWND, or 0 for null/detached/deleted hunit (zero UAF).
    //   - 1011(hwnd, hunit)   -> attaches HWND (dwParam1) to detached HUNIT (dwParam2); returns 1 or 0.
    [[nodiscard]] edk::abi::notify_ret_t dispatch_notify_lib(
        edk::abi::NotifyLib code,
        edk::abi::notify_param_t dwParam1,
        edk::abi::notify_param_t dwParam2,
        bool& handled)
    {
        return dispatch_notify_1007_1011(code, dwParam1, dwParam2, handled, destroy_window_on_delete_);
    }

    [[nodiscard]] std::optional<edk::abi::notify_ret_t> try_dispatch_notify_lib(
        edk::abi::NotifyLib code,
        edk::abi::notify_param_t dwParam1,
        edk::abi::notify_param_t dwParam2)
    {
        return try_dispatch_notify_1007_1011(code, dwParam1, dwParam2, destroy_window_on_delete_);
    }

private:
    bool destroy_window_on_delete_ = true;
};

inline WindowRegistry& default_window_registry() noexcept {
    static WindowRegistry instance;
    return instance;
}

// ============================================================================
// CustomWindowClass RAII Helper (RegisterClassExW / UnregisterClassW)
// ============================================================================
class CustomWindowClass {
public:
    CustomWindowClass() noexcept = default;
    ~CustomWindowClass() noexcept { unregister(); }

    CustomWindowClass(const CustomWindowClass&) = delete;
    CustomWindowClass& operator=(const CustomWindowClass&) = delete;

    CustomWindowClass(CustomWindowClass&& other) noexcept
        : class_name_(std::move(other.class_name_))
        , instance_(other.instance_)
        , atom_(other.atom_)
        , owned_(other.owned_)
    {
        other.instance_ = nullptr;
        other.atom_ = 0;
        other.owned_ = false;
    }

    CustomWindowClass& operator=(CustomWindowClass&& other) noexcept {
        if (this != &other) {
            unregister();
            class_name_ = std::move(other.class_name_);
            instance_ = other.instance_;
            atom_ = other.atom_;
            owned_ = other.owned_;
            other.instance_ = nullptr;
            other.atom_ = 0;
            other.owned_ = false;
        }
        return *this;
    }

    bool register_class(
        std::string_view utf8ClassName,
        WNDPROC wndProc,
        HINSTANCE hInstance = nullptr,
        UINT style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS,
        HBRUSH hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1),
        HCURSOR hCursor = nullptr,
        HICON hIcon = nullptr,
        int cbWndExtra = 0)
    {
        unregister();
        if (utf8ClassName.empty() || !wndProc) return false;

        std::wstring wName = to_wide(utf8ClassName);
        if (wName.empty()) return false;

        HINSTANCE hInst = hInstance ? hInstance : ::GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(WNDCLASSEXW);
        wc.style = style;
        wc.lpfnWndProc = wndProc;
        wc.cbWndExtra = cbWndExtra;
        wc.hInstance = hInst;
        wc.hIcon = hIcon;
        wc.hCursor = hCursor ? hCursor : ::LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hbrBackground = hbrBackground;
        wc.lpszClassName = wName.c_str();

        ATOM atom = ::RegisterClassExW(&wc);
        if (atom != 0) {
            class_name_ = std::move(wName);
            instance_ = hInst;
            atom_ = atom;
            owned_ = true;
            return true;
        }

        if (::GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            WNDCLASSEXW existing{};
            existing.cbSize = sizeof(WNDCLASSEXW);
            const ATOM existingAtom = static_cast<ATOM>(::GetClassInfoExW(hInst, wName.c_str(), &existing));
            if (existingAtom != 0) {
                class_name_ = std::move(wName);
                instance_ = hInst;
                atom_ = existingAtom;
                owned_ = false; // Do not unregister a class registered elsewhere.
                return true;
            }
        }
        return false;
    }

    void unregister() noexcept {
        if (owned_ && !class_name_.empty()) {
            ::UnregisterClassW(class_name_.c_str(), instance_);
        }
        class_name_.clear();
        instance_ = nullptr;
        atom_ = 0;
        owned_ = false;
    }

    [[nodiscard]] bool valid() const noexcept { return atom_ != 0 && !class_name_.empty(); }
    [[nodiscard]] ATOM atom() const noexcept { return atom_; }
    [[nodiscard]] const wchar_t* wide_name() const noexcept { return class_name_.c_str(); }
    [[nodiscard]] std::string utf8_name() const { return from_wide(class_name_); }
    [[nodiscard]] HINSTANCE instance() const noexcept { return instance_; }

private:
    std::wstring class_name_;
    HINSTANCE    instance_ = nullptr;
    ATOM         atom_     = 0;
    bool         owned_    = false;
};

// ============================================================================
// Third-Party Library Convenience Helpers for Host NotifySys (1007–1011)
// ============================================================================
// Wraps an existing HWND via host NotifySys::NasCreateCwndObjectFromHwnd (1007).
[[nodiscard]] inline edk::abi::hunit_t wrap_hwnd(
    edk::abi::pfn_notify_sys_t notifySys,
    HWND hWnd) noexcept
{
    if (!notifySys || !hWnd) return 0;
    const auto ret = notifySys(
        edk::abi::NotifySys::NasCreateCwndObjectFromHwnd,
        edk::abi::NotifyPtr(hWnd),
        0);
    return (ret == edk::abi::nr_err) ? 0u : static_cast<edk::abi::hunit_t>(ret);
}

// Deletes a wrapped HUNIT via host NotifySys::NasDeleteCwndObject (1008).
// Set `destroyWindow = false` when only freeing the wrapper (passes dwParam2 = 1).
inline bool delete_wrapped_hwnd(
    edk::abi::pfn_notify_sys_t notifySys,
    edk::abi::hunit_t hUnit,
    bool destroyWindow = true) noexcept
{
    if (!notifySys || hUnit == 0) return false;
    const auto ret = notifySys(
        edk::abi::NotifySys::NasDeleteCwndObject,
        static_cast<edk::abi::notify_param_t>(hUnit),
        destroyWindow ? 0u : 1u);
    return ret != 0 && ret != edk::abi::nr_err;
}

// Detaches HWND from wrapper via host NotifySys::NasDetachCwndObject (1009) without destroying HWND.
[[nodiscard]] inline HWND detach_wrapped_hwnd(
    edk::abi::pfn_notify_sys_t notifySys,
    edk::abi::hunit_t hUnit) noexcept
{
    if (!notifySys || hUnit == 0) return nullptr;
    const auto ret = notifySys(
        edk::abi::NotifySys::NasDetachCwndObject,
        static_cast<edk::abi::notify_param_t>(hUnit),
        0);
    if (ret == 0 || ret == edk::abi::nr_err) return nullptr;
    return reinterpret_cast<HWND>(ret);
}

// Resolves HUNIT to HWND via host NotifySys::NasGetHwndOfCwndObject (1010).
[[nodiscard]] inline HWND get_hwnd_from_hunit(
    edk::abi::pfn_notify_sys_t notifySys,
    edk::abi::hunit_t hUnit) noexcept
{
    if (!notifySys || hUnit == 0) return nullptr;
    const auto ret = notifySys(
        edk::abi::NotifySys::NasGetHwndOfCwndObject,
        static_cast<edk::abi::notify_param_t>(hUnit),
        0);
    if (ret == 0 || ret == edk::abi::nr_err) return nullptr;
    return reinterpret_cast<HWND>(ret);
}

// Attaches HWND to a detached wrapper HUNIT via host NotifySys::NasAttachCwndObject (1011).
// Wire order: dwParam1 = HWND, dwParam2 = HUNIT.
[[nodiscard]] inline bool attach_wrapped_hwnd(
    edk::abi::pfn_notify_sys_t notifySys,
    HWND hWnd,
    edk::abi::hunit_t hUnit) noexcept
{
    if (!notifySys || !hWnd || hUnit == 0) return false;
    const auto ret = notifySys(
        edk::abi::NotifySys::NasAttachCwndObject,
        edk::abi::NotifyPtr(hWnd),
        static_cast<edk::abi::notify_param_t>(hUnit));
    return ret != 0 && ret != edk::abi::nr_err;
}

} // namespace edk::os::win32
