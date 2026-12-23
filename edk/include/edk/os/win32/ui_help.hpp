#pragma once
#ifndef EDK_OS_WIN32_UI_HELP_HPP
#define EDK_OS_WIN32_UI_HELP_HPP

// 按需引入的 Win32 UI 辅助入口（聚合 ui_handle / utf8 / subclass，并提供
// WindowRegistry、CustomWindowClass、UnitBase 及 NotifySys 1007–1011 封装）。

#ifndef _WIN32
#error "edk/os/win32/ui_help.hpp is Windows-only. Include edk/os/ui_handle.hpp for OS-neutral code."
#endif

#include "../ui_handle.hpp"
#include "utf8.hpp"
#include "subclass.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <utility>

namespace edk::os::win32 {

// ============================================================================
// 1. Common Controls One-Time Initializer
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
// 2. Concrete Win32 HWND Registry (NAS 1007–1011)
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

    // Dispatch NotifyLib 1007–1011 directly for krnln_next / custom Win32 hosts.
    // Exact contract verified against ide/SupportLibrary.cpp & ide/tests/design_notify_smoke.cpp:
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
// 3. CustomWindowClass RAII Helper (RegisterClassExW / UnregisterClassW)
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

// 轻量级 Win32 控件基类（支持虚函数覆写与按需分配的 lambda 回调）
class UnitBase : public edk::os::ui::WindowHandleBase {
public:
    HWND                       m_hWnd           = nullptr;
    HWND                       m_hInitialParent = nullptr;
    std::uint32_t              m_dwWinFormID    = 0;
    std::uint32_t              m_dwUnitID       = 0;
    UINT                       m_uId            = 0;
    bool                       m_inDesignMode   = false;
    edk::abi::pfn_notify_sys_t m_notifySys      = nullptr;

    UnitBase() noexcept = default;
    ~UnitBase() override {
        m_subclass.detach();
    }

    UnitBase(const UnitBase&) = delete;
    UnitBase& operator=(const UnitBase&) = delete;

    // Create a native Win32 / ComCtl32 child control (preserving native system class names
    // such as "Button", "Edit", "SysListView32", "SysTreeView32") and automatically attach
    // SetWindowSubclass + adaptive parent reflection + WM_SHOWWINDOW reparent detection.
    bool create_control(
        DWORD exStyle,
        std::string_view className,
        std::string_view text,
        DWORD style,
        int x,
        int y,
        int width,
        int height,
        HWND hParent,
        UINT uId,
        HINSTANCE hInstance = nullptr,
        void* createParam = nullptr) noexcept
    {
        m_subclass.detach();
        m_hWnd = nullptr;
        m_hInitialParent = hParent;
        m_uId = uId;
        set_raw_native(0);

        HWND hWnd = create_child_window(
            exStyle, className, text, style,
            x, y, width, height, hParent, uId, hInstance, createParam);
        if (!hWnd) return false;

        m_hWnd = hWnd;
        set_native(hWnd);

        if (!m_subclass.attach(hWnd, &UnitBase::subclass_trampoline, this, hParent)) {
            ::DestroyWindow(hWnd);
            m_hWnd = nullptr;
            set_raw_native(0);
            return false;
        }
        return true;
    }

    // Attach UnitBase subclassing + adaptive reflection to an already-created HWND.
    bool attach_hwnd(HWND hWnd, HWND hInitialParent = nullptr) noexcept {
        m_subclass.detach();
        m_hWnd = nullptr;
        set_raw_native(0);
        if (!hWnd || !::IsWindow(hWnd)) return false;

        m_hWnd = hWnd;
        m_hInitialParent = hInitialParent ? hInitialParent : ::GetParent(hWnd);
        set_native(hWnd);
        if (!m_subclass.attach(hWnd, &UnitBase::subclass_trampoline, this, m_hInitialParent)) {
            m_hWnd = nullptr;
            set_raw_native(0);
            return false;
        }
        return true;
    }

    void detach_hwnd() noexcept {
        m_subclass.detach();
        m_hWnd = nullptr;
        set_raw_native(0);
    }

    void destroy_window() noexcept {
        if (m_hWnd && ::IsWindow(m_hWnd)) {
            ::DestroyWindow(m_hWnd);
        }
    }

    void check_parent_change() noexcept {
        m_subclass.check_parent_change();
    }

    bool set_text(std::string_view utf8) const noexcept {
        return set_window_text(m_hWnd, utf8);
    }

    [[nodiscard]] std::string get_text() const {
        return get_window_text(m_hWnd);
    }

    [[nodiscard]] const SubclassGuard& subclass() const noexcept { return m_subclass; }

    // 按需分配的回调表（未注册回调时不分配）
    [[nodiscard]] bool has_callbacks() const noexcept { return m_callbacks != nullptr; }

    void clear_callbacks() noexcept { m_callbacks.reset(); }

    // Reflected WM_COMMAND by notification code (e.g. BN_CLICKED, EN_CHANGE).
    // Supports:
    //   - bool(WORD ctrlId, LRESULT&)
    //   - bool(LRESULT&)
    //   - bool()
    //   - LRESULT() (non-bool integral/pointer result)
    //   - void(WORD ctrlId)
    //   - void()
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, WORD, LRESULT&> ||
                  std::is_invocable_r_v<bool, Fn&, LRESULT&> ||
                  std::is_invocable_v<Fn&, WORD> ||
                  std::is_invocable_v<Fn&>)
    void on_self_command(WORD notifyCode, Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.command_handlers[notifyCode] = [f = DecayFn(std::forward<Fn>(fn))](WORD ctrlId, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, WORD, LRESULT&>) {
                return f(ctrlId, res);
            } else if constexpr (std::is_invocable_r_v<bool, DecayFn&, LRESULT&>) {
                (void)ctrlId;
                return f(res);
            } else if constexpr (std::is_invocable_v<DecayFn&, WORD>) {
                using R = std::invoke_result_t<DecayFn&, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(ctrlId);
                } else if constexpr (std::is_void_v<R>) {
                    f(ctrlId);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(ctrlId));
                    return true;
                }
            } else {
                (void)ctrlId;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

    // Reflected WM_NOTIFY by NMHDR::code (e.g. NM_CLICK, LVN_ITEMCHANGED, TVN_SELCHANGEDW).
    // Supports:
    //   - bool(const NMHDR*, LRESULT&)
    //   - void(const NMHDR*, LRESULT&)
    //   - bool(const NMHDR*)
    //   - LRESULT(const NMHDR*)
    //   - void(const NMHDR*)
    //   - bool() / void()
    template <typename Fn>
        requires (std::is_invocable_v<Fn&, const NMHDR*, LRESULT&> ||
                  std::is_invocable_v<Fn&, const NMHDR*> ||
                  std::is_invocable_v<Fn&>)
    void on_self_notify(UINT notifyCode, Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.notify_handlers[notifyCode] = [f = DecayFn(std::forward<Fn>(fn))](const NMHDR* nm, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_v<DecayFn&, const NMHDR*, LRESULT&>) {
                using R = std::invoke_result_t<DecayFn&, const NMHDR*, LRESULT&>;
                if constexpr (std::is_same_v<R, bool>) {
                    return f(nm, res);
                } else if constexpr (std::is_void_v<R>) {
                    f(nm, res);
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(nm, res));
                    return true;
                }
            } else if constexpr (std::is_invocable_v<DecayFn&, const NMHDR*>) {
                using R = std::invoke_result_t<DecayFn&, const NMHDR*>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(nm);
                } else if constexpr (std::is_void_v<R>) {
                    f(nm);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(nm));
                    return true;
                }
            } else {
                (void)nm;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

    // Reflected WM_CTLCOLOR* handler.
    // Supports:
    //   - bool(UINT origMsg, HDC, LRESULT&)
    //   - HBRUSH(UINT origMsg, HDC)   (returning nullptr falls through to virtual / default brush)
    //   - HBRUSH(HDC)                 (returning nullptr falls through to virtual / default brush)
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, UINT, HDC, LRESULT&> ||
                  std::is_invocable_r_v<HBRUSH, Fn&, UINT, HDC> ||
                  std::is_invocable_r_v<HBRUSH, Fn&, HDC>)
    void on_self_ctlcolor(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.ctlcolor_handler = [f = DecayFn(std::forward<Fn>(fn))](UINT origMsg, HDC hdc, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, UINT, HDC, LRESULT&>) {
                return f(origMsg, hdc, res);
            } else if constexpr (std::is_invocable_r_v<HBRUSH, DecayFn&, UINT, HDC>) {
                HBRUSH br = f(origMsg, hdc);
                if (!br) return false;
                res = reinterpret_cast<LRESULT>(br);
                return true;
            } else {
                (void)origMsg;
                HBRUSH br = f(hdc);
                if (!br) return false;
                res = reinterpret_cast<LRESULT>(br);
                return true;
            }
        };
    }

    // Reflected WM_DRAWITEM handler.
    // Supports: bool(DRAWITEMSTRUCT*, LRESULT&), bool(DRAWITEMSTRUCT*), void(DRAWITEMSTRUCT*).
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, DRAWITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, DRAWITEMSTRUCT*>)
    void on_self_draw_item(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.draw_item_handler = [f = DecayFn(std::forward<Fn>(fn))](DRAWITEMSTRUCT* dis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, DRAWITEMSTRUCT*, LRESULT&>) {
                return f(dis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, DRAWITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(dis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(dis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(dis));
                    return true;
                }
            }
        };
    }

    // Reflected WM_MEASUREITEM handler.
    // Supports: bool(MEASUREITEMSTRUCT*, LRESULT&), bool(MEASUREITEMSTRUCT*), void(MEASUREITEMSTRUCT*).
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, MEASUREITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, MEASUREITEMSTRUCT*>)
    void on_self_measure_item(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.measure_item_handler = [f = DecayFn(std::forward<Fn>(fn))](MEASUREITEMSTRUCT* mis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, MEASUREITEMSTRUCT*, LRESULT&>) {
                return f(mis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, MEASUREITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(mis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(mis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(mis));
                    return true;
                }
            }
        };
    }

    // Reflected WM_DELETEITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, DELETEITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, DELETEITEMSTRUCT*>)
    void on_self_delete_item(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.delete_item_handler = [f = DecayFn(std::forward<Fn>(fn))](DELETEITEMSTRUCT* dis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, DELETEITEMSTRUCT*, LRESULT&>) {
                return f(dis, res);
            } else {
                using R = std::invoke_result_t<DecayFn&, DELETEITEMSTRUCT*>;
                if constexpr (std::is_same_v<R, bool>) {
                    const bool ok = f(dis);
                    res = ok ? 1 : 0;
                    return ok;
                } else if constexpr (std::is_void_v<R>) {
                    f(dis);
                    res = 1;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(dis));
                    return true;
                }
            }
        };
    }

    // Reflected WM_COMPAREITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, COMPAREITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, COMPAREITEMSTRUCT*>)
    void on_self_compare_item(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.compare_item_handler = [f = DecayFn(std::forward<Fn>(fn))](COMPAREITEMSTRUCT* cis, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, COMPAREITEMSTRUCT*, LRESULT&>) {
                return f(cis, res);
            } else {
                res = static_cast<LRESULT>(f(cis));
                return true;
            }
        };
    }

    // Reflected WM_HSCROLL / WM_VSCROLL handler.
    // Supports:
    //   - bool(UINT origMsg, WORD scrollCode, WORD pos, LRESULT&)
    //   - void(UINT origMsg, WORD scrollCode, WORD pos)
    //   - bool(WORD scrollCode, WORD pos)
    //   - void(WORD scrollCode, WORD pos)
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, UINT, WORD, WORD, LRESULT&> ||
                  std::is_invocable_v<Fn&, UINT, WORD, WORD> ||
                  std::is_invocable_v<Fn&, WORD, WORD>)
    void on_self_scroll(Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.scroll_handler = [f = DecayFn(std::forward<Fn>(fn))](UINT origMsg, WORD scrollCode, WORD pos, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, UINT, WORD, WORD, LRESULT&>) {
                return f(origMsg, scrollCode, pos, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, UINT, WORD, WORD>) {
                using R = std::invoke_result_t<DecayFn&, UINT, WORD, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(origMsg, scrollCode, pos);
                } else if constexpr (std::is_void_v<R>) {
                    f(origMsg, scrollCode, pos);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(origMsg, scrollCode, pos));
                    return true;
                }
            } else {
                (void)origMsg;
                using R = std::invoke_result_t<DecayFn&, WORD, WORD>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(scrollCode, pos);
                } else if constexpr (std::is_void_v<R>) {
                    f(scrollCode, pos);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(scrollCode, pos));
                    return true;
                }
            }
        };
    }

    // Raw Win32 message lambda hook (any message ID, e.g. WM_LBUTTONDOWN, WM_PAINT, WM_USER + N).
    // Supports:
    //   - bool(HWND, WPARAM, LPARAM, LRESULT&)
    //   - void(HWND, WPARAM, LPARAM)
    //   - bool(WPARAM, LPARAM, LRESULT&)
    //   - bool(WPARAM, LPARAM) / LRESULT(WPARAM, LPARAM) / void(WPARAM, LPARAM)
    //   - bool() / void()
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, HWND, WPARAM, LPARAM, LRESULT&> ||
                  std::is_invocable_v<Fn&, HWND, WPARAM, LPARAM> ||
                  std::is_invocable_r_v<bool, Fn&, WPARAM, LPARAM, LRESULT&> ||
                  std::is_invocable_v<Fn&, WPARAM, LPARAM> ||
                  std::is_invocable_v<Fn&>)
    void on_msg(UINT msg, Fn&& fn) {
        auto& tbl = ensure_callbacks();
        using DecayFn = std::decay_t<Fn>;
        tbl.raw_msg_handlers[msg] = [f = DecayFn(std::forward<Fn>(fn))](HWND hWnd, WPARAM wParam, LPARAM lParam, LRESULT& res) mutable -> bool {
            if constexpr (std::is_invocable_r_v<bool, DecayFn&, HWND, WPARAM, LPARAM, LRESULT&>) {
                return f(hWnd, wParam, lParam, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, HWND, WPARAM, LPARAM>) {
                using R = std::invoke_result_t<DecayFn&, HWND, WPARAM, LPARAM>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(hWnd, wParam, lParam);
                } else if constexpr (std::is_void_v<R>) {
                    f(hWnd, wParam, lParam);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(hWnd, wParam, lParam));
                    return true;
                }
            } else if constexpr (std::is_invocable_r_v<bool, DecayFn&, WPARAM, LPARAM, LRESULT&>) {
                (void)hWnd;
                return f(wParam, lParam, res);
            } else if constexpr (std::is_invocable_v<DecayFn&, WPARAM, LPARAM>) {
                (void)hWnd;
                using R = std::invoke_result_t<DecayFn&, WPARAM, LPARAM>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f(wParam, lParam);
                } else if constexpr (std::is_void_v<R>) {
                    f(wParam, lParam);
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f(wParam, lParam));
                    return true;
                }
            } else {
                (void)hWnd;
                (void)wParam;
                (void)lParam;
                using R = std::invoke_result_t<DecayFn&>;
                if constexpr (std::is_same_v<R, bool>) {
                    res = 0;
                    return f();
                } else if constexpr (std::is_void_v<R>) {
                    f();
                    res = 0;
                    return true;
                } else {
                    res = static_cast<LRESULT>(f());
                    return true;
                }
            }
        };
    }

protected:
    // 反射消息虚函数覆写入口
    virtual bool on_self_command(WORD notifyCode, WORD ctrlId, LRESULT& result) {
        (void)notifyCode; (void)ctrlId; (void)result;
        return false;
    }

    virtual bool on_self_notify(const NMHDR* nm, LRESULT& result) {
        (void)nm; (void)result;
        return false;
    }

    virtual bool on_self_ctlcolor(UINT origMsg, HDC hdc, LRESULT& result) {
        (void)origMsg; (void)hdc; (void)result;
        return false;
    }

    virtual bool on_self_draw_item(DRAWITEMSTRUCT* dis, LRESULT& result) {
        (void)dis; (void)result;
        return false;
    }

    virtual bool on_self_measure_item(MEASUREITEMSTRUCT* mis, LRESULT& result) {
        (void)mis; (void)result;
        return false;
    }

    virtual bool on_self_delete_item(DELETEITEMSTRUCT* dis, LRESULT& result) {
        (void)dis; (void)result;
        return false;
    }

    virtual bool on_self_compare_item(COMPAREITEMSTRUCT* cis, LRESULT& result) {
        (void)cis; (void)result;
        return false;
    }

    virtual bool on_self_scroll(UINT origMsg, WORD scrollCode, WORD pos, LRESULT& result) {
        (void)origMsg; (void)scrollCode; (void)pos; (void)result;
        return false;
    }

    // Override to handle raw window messages directly. The default implementation
    // automatically dispatches reflected WM_EDK_REFLECT_BASE + msg notifications
    // to the semantic on_self_* virtual methods above.
    virtual bool on_message(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
        (void)hWnd;
        if (is_reflected_msg(msg)) {
            return dispatch_reflected_virtual(unreflect_msg(msg), wParam, lParam, result);
        }
        return false;
    }

    // Called during WM_NCDESTROY after subclass detachment and m_hWnd reset.
    virtual void on_nc_destroy(HWND hWnd) {
        (void)hWnd;
    }

private:
    struct CallbackTable {
        std::unordered_map<WORD, std::function<bool(WORD, LRESULT&)>>            command_handlers;
        std::unordered_map<UINT, std::function<bool(const NMHDR*, LRESULT&)>>    notify_handlers;
        std::function<bool(UINT, HDC, LRESULT&)>                                 ctlcolor_handler;
        std::function<bool(DRAWITEMSTRUCT*, LRESULT&)>                           draw_item_handler;
        std::function<bool(MEASUREITEMSTRUCT*, LRESULT&)>                        measure_item_handler;
        std::function<bool(DELETEITEMSTRUCT*, LRESULT&)>                         delete_item_handler;
        std::function<bool(COMPAREITEMSTRUCT*, LRESULT&)>                        compare_item_handler;
        std::function<bool(UINT, WORD, WORD, LRESULT&)>                          scroll_handler;
        std::unordered_map<UINT, std::function<bool(HWND, WPARAM, LPARAM, LRESULT&)>> raw_msg_handlers;
    };

    CallbackTable& ensure_callbacks() {
        if (!m_callbacks) {
            m_callbacks = std::make_unique<CallbackTable>();
        }
        if (m_hWnd && ::IsWindow(m_hWnd) && !m_subclass.attached()) {
            const HWND initParent = m_hInitialParent ? m_hInitialParent : ::GetParent(m_hWnd);
            m_hInitialParent = initParent;
            set_native(m_hWnd);
            m_subclass.attach(m_hWnd, &UnitBase::subclass_trampoline, this, initParent);
        }
        return *m_callbacks;
    }

    bool dispatch_callbacks(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
        if (!m_callbacks) return false;

        // 1. Check raw message lambda first (copy std::function to stay re-entrancy safe).
        if (const auto it = m_callbacks->raw_msg_handlers.find(msg);
            it != m_callbacks->raw_msg_handlers.end() && it->second) {
            auto fn = it->second;
            if (fn(hWnd, wParam, lParam, result)) return true;
        }

        // 2. Check semantic reflected lambda callbacks.
        if (!is_reflected_msg(msg) || !m_callbacks) return false;

        const UINT origMsg = unreflect_msg(msg);
        switch (origMsg) {
        case WM_COMMAND: {
            const WORD notifyCode = HIWORD(wParam);
            const WORD ctrlId = LOWORD(wParam);
            if (const auto it = m_callbacks->command_handlers.find(notifyCode);
                it != m_callbacks->command_handlers.end() && it->second) {
                auto fn = it->second;
                if (fn(ctrlId, result)) return true;
            }
            return false;
        }
        case WM_NOTIFY: {
            if (lParam == 0) return false;
            const auto* nm = reinterpret_cast<const NMHDR*>(lParam);
            if (const auto it = m_callbacks->notify_handlers.find(nm->code);
                it != m_callbacks->notify_handlers.end() && it->second) {
                auto fn = it->second;
                if (fn(nm, result)) return true;
            }
            return false;
        }
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC: {
            if (m_callbacks->ctlcolor_handler) {
                auto fn = m_callbacks->ctlcolor_handler;
                if (fn(origMsg, reinterpret_cast<HDC>(wParam), result)) return true;
            }
            return false;
        }
        case WM_DRAWITEM: {
            if (lParam != 0 && m_callbacks->draw_item_handler) {
                auto fn = m_callbacks->draw_item_handler;
                if (fn(reinterpret_cast<DRAWITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_MEASUREITEM: {
            if (lParam != 0 && m_callbacks->measure_item_handler) {
                auto fn = m_callbacks->measure_item_handler;
                if (fn(reinterpret_cast<MEASUREITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_DELETEITEM: {
            if (lParam != 0 && m_callbacks->delete_item_handler) {
                auto fn = m_callbacks->delete_item_handler;
                if (fn(reinterpret_cast<DELETEITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_COMPAREITEM: {
            if (lParam != 0 && m_callbacks->compare_item_handler) {
                auto fn = m_callbacks->compare_item_handler;
                if (fn(reinterpret_cast<COMPAREITEMSTRUCT*>(lParam), result)) return true;
            }
            return false;
        }
        case WM_HSCROLL:
        case WM_VSCROLL: {
            if (m_callbacks->scroll_handler) {
                auto fn = m_callbacks->scroll_handler;
                if (fn(origMsg, LOWORD(wParam), HIWORD(wParam), result)) return true;
            }
            return false;
        }
        default:
            return false;
        }
    }

    bool dispatch_reflected_virtual(UINT origMsg, WPARAM wParam, LPARAM lParam, LRESULT& result) {
        switch (origMsg) {
        case WM_COMMAND:
            return on_self_command(HIWORD(wParam), LOWORD(wParam), result);
        case WM_NOTIFY:
            return (lParam != 0) ? on_self_notify(reinterpret_cast<const NMHDR*>(lParam), result) : false;
        case WM_CTLCOLORMSGBOX:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLORDLG:
        case WM_CTLCOLORSCROLLBAR:
        case WM_CTLCOLORSTATIC:
            return on_self_ctlcolor(origMsg, reinterpret_cast<HDC>(wParam), result);
        case WM_DRAWITEM:
            return (lParam != 0) ? on_self_draw_item(reinterpret_cast<DRAWITEMSTRUCT*>(lParam), result) : false;
        case WM_MEASUREITEM:
            return (lParam != 0) ? on_self_measure_item(reinterpret_cast<MEASUREITEMSTRUCT*>(lParam), result) : false;
        case WM_DELETEITEM:
            return (lParam != 0) ? on_self_delete_item(reinterpret_cast<DELETEITEMSTRUCT*>(lParam), result) : false;
        case WM_COMPAREITEM:
            return (lParam != 0) ? on_self_compare_item(reinterpret_cast<COMPAREITEMSTRUCT*>(lParam), result) : false;
        case WM_HSCROLL:
        case WM_VSCROLL:
            return on_self_scroll(origMsg, LOWORD(wParam), HIWORD(wParam), result);
        default:
            return false;
        }
    }

    static bool subclass_trampoline(
        void* ctx,
        HWND hWnd,
        UINT msg,
        WPARAM wParam,
        LPARAM lParam,
        LRESULT* pResult) noexcept
    {
        auto* self = static_cast<UnitBase*>(ctx);
        if (!self) return false;

        if (msg == WM_NCDESTROY) {
            if (self->m_callbacks) {
                if (const auto it = self->m_callbacks->raw_msg_handlers.find(WM_NCDESTROY);
                    it != self->m_callbacks->raw_msg_handlers.end() && it->second) {
                    auto fn = it->second;
                    LRESULT ignored = 0;
                    fn(hWnd, wParam, lParam, ignored);
                }
            }
            self->m_hWnd = nullptr;
            self->set_raw_native(0);
            self->on_nc_destroy(hWnd);
            return false;
        }

        LRESULT lr = 0;
        if (self->m_callbacks && self->dispatch_callbacks(hWnd, msg, wParam, lParam, lr)) {
            if (pResult) *pResult = lr;
            return true;
        }

        const bool handled = self->on_message(hWnd, msg, wParam, lParam, lr);
        if (handled && pResult) {
            *pResult = lr;
        }
        return handled;
    }

    SubclassGuard                  m_subclass;
    std::unique_ptr<CallbackTable> m_callbacks;
};

// ============================================================================
// 5. Third-Party Library Convenience Helpers for Host NotifySys (1007–1011)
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

#endif // EDK_OS_WIN32_UI_HELP_HPP
