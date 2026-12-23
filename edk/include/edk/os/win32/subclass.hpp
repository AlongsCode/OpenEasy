#pragma once
#ifndef EDK_OS_WIN32_SUBCLASS_HPP
#define EDK_OS_WIN32_SUBCLASS_HPP

// Win32 ComCtl32 子类化与自适应消息反射：
//   - 直连路径：EDK 容器响应 WM_EDK_QUERY_REFLECT -> EDK_REFLECT_MAGIC 并调用 handle_container_reflect，子控件无需挂父窗口子类。
//   - 回退路径：旧宿主或普通 Win32 父窗不响应查询时，按父窗口挂引用计数的单层 ParentReflectorProc，转发为 WM_EDK_REFLECT_BASE + msg。
//   - 父窗变更：ComCtl32 控件在 SetParent 后仍向初始父窗发 WM_NOTIFY，而 WM_COMMAND/WM_CTLCOLOR* 发往新父窗，
//     SubclassGuard 在 WM_SHOWWINDOW 时检查并同时覆盖两个父窗。

#ifndef _WIN32
#error "edk/os/win32/subclass.hpp is Windows-only."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>

#if defined(_MSC_VER) && !defined(EDK_NO_AUTO_LINK_COMCTL32)
#pragma comment(lib, "comctl32.lib")
#endif

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace edk::os::win32 {

// 反射消息协议常量（位于 WM_APP..0xBFFF 私有段，避开 Win32 0x0000..0x03FF 与 MFC/ComCtl32 0x0400..0x7FFF）
inline constexpr UINT    WM_EDK_QUERY_REFLECT = 0xBB00u;     // WM_APP + 0x3B00
inline constexpr LRESULT EDK_REFLECT_MAGIC    = 0x45444B52L; // 'EDKR' (32-bit safe on x86 & x64)
inline constexpr UINT    WM_EDK_REFLECT_BASE  = 0xBC00u;     // 0xBC00..0xBFFF covers 0x0000..0x03FF

static_assert(WM_EDK_QUERY_REFLECT >= WM_APP && WM_EDK_QUERY_REFLECT < WM_EDK_REFLECT_BASE,
    "WM_EDK_QUERY_REFLECT must stay in safe WM_APP range below WM_EDK_REFLECT_BASE");
static_assert(WM_EDK_REFLECT_BASE >= WM_APP && (WM_EDK_REFLECT_BASE + 0x03FFu) <= 0xBFFFu,
    "WM_EDK_REFLECT_BASE + [0..0x3FF] must stay strictly within WM_APP..0xBFFF");

[[nodiscard]] inline constexpr UINT reflect_msg(UINT msg) noexcept {
    return WM_EDK_REFLECT_BASE + msg;
}

[[nodiscard]] inline constexpr bool is_reflected_msg(UINT msg) noexcept {
    return msg >= WM_EDK_REFLECT_BASE && msg < (WM_EDK_REFLECT_BASE + 0x0400u);
}

[[nodiscard]] inline constexpr UINT unreflect_msg(UINT msg) noexcept {
    return msg - WM_EDK_REFLECT_BASE;
}

namespace detail {

// Nesting-safe thread-local reflection frame so handle_container_reflect knows
// whether an EDK-subclassed child explicitly handled a reflected message even
// when its LRESULT is 0 (while still supporting raw third-party controls that
// return non-zero LRESULT without using SubclassGuard).
struct ReflectFrame {
    HWND          target        = nullptr;
    UINT          reflected_msg = 0;
    bool          child_handled = false;
    ReflectFrame* prev          = nullptr;
};

inline ReflectFrame*& current_reflect_frame() noexcept {
    thread_local ReflectFrame* frame = nullptr;
    return frame;
}

struct ScopedReflectFrame {
    ReflectFrame frame;

    ScopedReflectFrame(HWND target, UINT reflected_msg) noexcept
        : frame{ target, reflected_msg, false, current_reflect_frame() } {
        current_reflect_frame() = &frame;
    }

    ~ScopedReflectFrame() noexcept {
        current_reflect_frame() = frame.prev;
    }

    ScopedReflectFrame(const ScopedReflectFrame&) = delete;
    ScopedReflectFrame& operator=(const ScopedReflectFrame&) = delete;
};

inline void mark_reflected_handled(HWND hWnd, UINT msg) noexcept {
    ReflectFrame* cur = current_reflect_frame();
    if (cur && cur->target == hWnd && cur->reflected_msg == msg) {
        cur->child_handled = true;
    }
}

[[nodiscard]] inline constexpr bool is_ctlcolor_msg(UINT msg) noexcept {
    return msg >= WM_CTLCOLORMSGBOX && msg <= WM_CTLCOLORSTATIC;
}

[[nodiscard]] inline HWND resolve_reflect_target(
    HWND hContainer,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam) noexcept
{
    (void)wParam;
    switch (msg) {
    case WM_COMMAND:
        // Only reflect control notifications (lParam == control HWND); skip menu/accelerator (lParam == 0).
        return (lParam != 0) ? reinterpret_cast<HWND>(lParam) : nullptr;

    case WM_NOTIFY:
        if (lParam == 0) return nullptr;
        return reinterpret_cast<const NMHDR*>(lParam)->hwndFrom;

    case WM_CTLCOLORMSGBOX:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSCROLLBAR:
    case WM_CTLCOLORSTATIC:
        return reinterpret_cast<HWND>(lParam);

    case WM_DRAWITEM: {
        if (lParam == 0) return nullptr;
        const auto* dis = reinterpret_cast<const DRAWITEMSTRUCT*>(lParam);
        if (dis->CtlType == ODT_MENU) return nullptr;
        return dis->hwndItem;
    }

    case WM_MEASUREITEM: {
        if (lParam == 0) return nullptr;
        const auto* mis = reinterpret_cast<const MEASUREITEMSTRUCT*>(lParam);
        if (mis->CtlType == ODT_MENU) return nullptr;
        return ::GetDlgItem(hContainer, static_cast<int>(mis->CtlID));
    }

    case WM_COMPAREITEM: {
        if (lParam == 0) return nullptr;
        return reinterpret_cast<const COMPAREITEMSTRUCT*>(lParam)->hwndItem;
    }

    case WM_DELETEITEM: {
        if (lParam == 0) return nullptr;
        return reinterpret_cast<const DELETEITEMSTRUCT*>(lParam)->hwndItem;
    }

    case WM_HSCROLL:
    case WM_VSCROLL:
        return (lParam != 0) ? reinterpret_cast<HWND>(lParam) : nullptr;

    default:
        return nullptr;
    }
}

// Core notification reflection helper shared by EDK containers and fallback ParentReflectorProc.
// Note: does NOT answer WM_EDK_QUERY_REFLECT (handled exclusively by native EDK containers).
inline bool reflect_notification_to_child(
    HWND hContainer,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam,
    LRESULT* pResult) noexcept
{
    HWND hChild = resolve_reflect_target(hContainer, msg, wParam, lParam);
    if (!hChild || hChild == hContainer || !::IsWindow(hChild)) {
        return false;
    }

    const UINT reflected = reflect_msg(msg);
    ScopedReflectFrame scope(hChild, reflected);
    const LRESULT lr = ::SendMessageW(hChild, reflected, wParam, lParam);

    // Never hijack WM_CTLCOLOR* with a NULL HBRUSH (let container DefWindowProcW paint default brush).
    if (is_ctlcolor_msg(msg)) {
        if (lr != 0) {
            if (pResult) *pResult = lr;
            return true;
        }
        return false;
    }

    if (scope.frame.child_handled || lr != 0) {
        if (pResult) *pResult = lr;
        return true;
    }
    return false;
}

// ============================================================================
// Shared Refcounted Single-Layer Parent Reflector State (Legacy Fallback Path)
// ============================================================================
inline constexpr UINT_PTR kParentReflectorSubclassId = 0x45444B50u; // 'EDKP'

struct ParentReflectorRegistry {
    std::mutex mutex;
    std::unordered_map<HWND, std::size_t> refcounts;
};

inline ParentReflectorRegistry& parent_reflector_registry() noexcept {
    static ParentReflectorRegistry reg;
    return reg;
}

inline LRESULT CALLBACK parent_reflector_proc(
    HWND hParent,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam,
    UINT_PTR uIdSubclass,
    DWORD_PTR dwRefData) noexcept
{
    (void)dwRefData;

    if (msg == WM_NCDESTROY) {
        {
            auto& reg = parent_reflector_registry();
            std::lock_guard<std::mutex> lock(reg.mutex);
            reg.refcounts.erase(hParent);
        }
        ::RemoveWindowSubclass(hParent, &parent_reflector_proc, uIdSubclass);
        return ::DefSubclassProc(hParent, msg, wParam, lParam);
    }

    // IMPORTANT: Do NOT answer WM_EDK_QUERY_REFLECT here!
    // Leaving WM_EDK_QUERY_REFLECT unanswered on fallback-subclassed parents ensures
    // sibling children also increment the refcount instead of mistaking this legacy
    // parent for a native EDK container (which would otherwise drop refcount to 0
    // when the first child is destroyed).
    LRESULT lr = 0;
    if (reflect_notification_to_child(hParent, msg, wParam, lParam, &lr)) {
        return lr;
    }

    return ::DefSubclassProc(hParent, msg, wParam, lParam);
}

} // namespace detail

// 容器侧反射入口（在容器 WndProc 开头调用，直连路径下无需父窗口子类）
inline bool handle_container_reflect(
    HWND hContainer,
    UINT msg,
    WPARAM wParam,
    LPARAM lParam,
    LRESULT* pResult) noexcept
{
    if (msg == WM_EDK_QUERY_REFLECT) {
        if (pResult) *pResult = EDK_REFLECT_MAGIC;
        return true;
    }
    return detail::reflect_notification_to_child(hContainer, msg, wParam, lParam, pResult);
}

// Probe whether a parent window natively implements EDK container reflection.
[[nodiscard]] inline bool parent_supports_edk_reflect(HWND hParent) noexcept {
    if (!hParent || !::IsWindow(hParent)) return false;
    return ::SendMessageW(hParent, WM_EDK_QUERY_REFLECT, 0, 0) == EDK_REFLECT_MAGIC;
}

// Acquire a refcounted single-layer fallback reflector on `hParent` ONLY IF `hParent`
// does not natively support WM_EDK_QUERY_REFLECT.
// Returns true iff a fallback reflector reference was acquired (must later be released).
[[nodiscard]] inline bool acquire_parent_reflector(HWND hParent) noexcept {
    if (!hParent || !::IsWindow(hParent)) return false;

    // Probe OUTSIDE mutex to avoid holding any lock across SendMessageW.
    if (parent_supports_edk_reflect(hParent)) {
        return false; // Fast Path: no parent subclass needed.
    }

    auto& reg = detail::parent_reflector_registry();
    std::lock_guard<std::mutex> lock(reg.mutex);
    const auto it = reg.refcounts.find(hParent);
    if (it != reg.refcounts.end()) {
        ++it->second;
        return true; // Reuse existing single-layer ParentReflectorProc.
    }

    if (!::SetWindowSubclass(hParent, &detail::parent_reflector_proc, detail::kParentReflectorSubclassId, 0)) {
        return false;
    }
    reg.refcounts.emplace(hParent, 1u);
    return true;
}

// Release one reference to a fallback parent reflector; detaches when refcount hits 0.
inline void release_parent_reflector(HWND hParent) noexcept {
    if (!hParent) return;
    bool should_remove = false;
    {
        auto& reg = detail::parent_reflector_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        const auto it = reg.refcounts.find(hParent);
        if (it == reg.refcounts.end()) return;
        if (it->second <= 1u) {
            reg.refcounts.erase(it);
            should_remove = true;
        } else {
            --it->second;
        }
    }
    if (should_remove && ::IsWindow(hParent)) {
        ::RemoveWindowSubclass(hParent, &detail::parent_reflector_proc, detail::kParentReflectorSubclassId);
    }
}

// Diagnostic helpers (for verification & leak detection in tests).
[[nodiscard]] inline std::size_t active_parent_reflector_count() noexcept {
    auto& reg = detail::parent_reflector_registry();
    std::lock_guard<std::mutex> lock(reg.mutex);
    return reg.refcounts.size();
}

[[nodiscard]] inline std::size_t parent_reflector_refcount(HWND hParent) noexcept {
    if (!hParent) return 0;
    auto& reg = detail::parent_reflector_registry();
    std::lock_guard<std::mutex> lock(reg.mutex);
    const auto it = reg.refcounts.find(hParent);
    return (it != reg.refcounts.end()) ? it->second : 0u;
}

[[nodiscard]] inline bool is_parent_reflector_attached(HWND hParent) noexcept {
    return parent_reflector_refcount(hParent) > 0u;
}

// ============================================================================
// 3. Child Control SubclassGuard (SetWindowSubclass + Adaptive Reflection)
// ============================================================================
class SubclassGuard {
public:
    // Return true if the message was handled (writes output to *pResult);
    // return false to forward to DefSubclassProc.
    using MessageFn = bool (*)(void* ctx, HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, LRESULT* pResult);

    SubclassGuard() noexcept = default;
    ~SubclassGuard() noexcept { detach(); }

    SubclassGuard(const SubclassGuard&) = delete;
    SubclassGuard& operator=(const SubclassGuard&) = delete;
    SubclassGuard(SubclassGuard&&) = delete;
    SubclassGuard& operator=(SubclassGuard&&) = delete;

    // Attach SetWindowSubclass to `hWnd` (preserving native Win32 class name) and
    // adaptively ensure parent reflection on `initialParent` (and current GetParent if different).
    bool attach(
        HWND hWnd,
        MessageFn fn,
        void* ctx = nullptr,
        HWND explicitInitialParent = nullptr) noexcept
    {
        detach();
        if (!hWnd || !::IsWindow(hWnd)) return false;

        const UINT_PTR id = reinterpret_cast<UINT_PTR>(this);
        if (!::SetWindowSubclass(hWnd, &SubclassGuard::subclass_proc, id, reinterpret_cast<DWORD_PTR>(this))) {
            return false;
        }

        hwnd_ = hWnd;
        subclass_id_ = id;
        fn_ = fn;
        ctx_ = ctx;

        HWND actualParent = ::GetParent(hWnd);
        initial_parent_ = explicitInitialParent ? explicitInitialParent : actualParent;
        current_parent_ = actualParent;

        if (initial_parent_) {
            initial_parent_reflected_ = acquire_parent_reflector(initial_parent_);
        }
        if (current_parent_ && current_parent_ != initial_parent_) {
            current_parent_reflected_ = acquire_parent_reflector(current_parent_);
        }
        return true;
    }

    // Explicitly check for E-Language SetParent reparenting (also runs automatically on WM_SHOWWINDOW).
    // Keeps `initial_parent_` covered (ComCtl32 caches creation parent for WM_NOTIFY!)
    // AND probes/covers the new `GetParent(hwnd_)` for WM_COMMAND / WM_CTLCOLOR*.
    void check_parent_change() noexcept {
        if (!hwnd_ || !::IsWindow(hwnd_)) return;
        HWND nowParent = ::GetParent(hwnd_);
        if (nowParent == current_parent_) return;

        if (current_parent_reflected_ && current_parent_ && current_parent_ != initial_parent_) {
            release_parent_reflector(current_parent_);
            current_parent_reflected_ = false;
        }

        current_parent_ = nowParent;
        if (current_parent_ && current_parent_ != initial_parent_) {
            current_parent_reflected_ = acquire_parent_reflector(current_parent_);
        }
    }

    void detach() noexcept {
        if (current_parent_reflected_ && current_parent_ && current_parent_ != initial_parent_) {
            release_parent_reflector(current_parent_);
        }
        current_parent_reflected_ = false;

        if (initial_parent_reflected_ && initial_parent_) {
            release_parent_reflector(initial_parent_);
        }
        initial_parent_reflected_ = false;

        if (hwnd_ && subclass_id_ != 0) {
            if (::IsWindow(hwnd_)) {
                ::RemoveWindowSubclass(hwnd_, &SubclassGuard::subclass_proc, subclass_id_);
            }
        }
        hwnd_ = nullptr;
        initial_parent_ = nullptr;
        current_parent_ = nullptr;
        subclass_id_ = 0;
        fn_ = nullptr;
        ctx_ = nullptr;
    }

    [[nodiscard]] bool attached() const noexcept { return hwnd_ != nullptr; }
    [[nodiscard]] HWND hwnd() const noexcept { return hwnd_; }
    [[nodiscard]] HWND initial_parent() const noexcept { return initial_parent_; }
    [[nodiscard]] HWND current_parent() const noexcept { return current_parent_; }
    [[nodiscard]] bool has_initial_fallback_reflector() const noexcept { return initial_parent_reflected_; }
    [[nodiscard]] bool has_current_fallback_reflector() const noexcept { return current_parent_reflected_; }

private:
    static LRESULT CALLBACK subclass_proc(
        HWND hWnd,
        UINT msg,
        WPARAM wParam,
        LPARAM lParam,
        UINT_PTR uIdSubclass,
        DWORD_PTR dwRefData) noexcept
    {
        auto* self = reinterpret_cast<SubclassGuard*>(dwRefData);
        if (!self) {
            return ::DefSubclassProc(hWnd, msg, wParam, lParam);
        }

        if (msg == WM_SHOWWINDOW) {
            self->check_parent_change();
        }

        if (msg == WM_NCDESTROY) {
            // Snapshot callback and clear all state before invoking it so
            // self-deleting handlers (`delete this` on WM_NCDESTROY) remain safe.
            const MessageFn fn = self->fn_;
            void* const ctx = self->ctx_;

            if (self->current_parent_reflected_ && self->current_parent_ &&
                self->current_parent_ != self->initial_parent_) {
                release_parent_reflector(self->current_parent_);
            }
            self->current_parent_reflected_ = false;

            if (self->initial_parent_reflected_ && self->initial_parent_) {
                release_parent_reflector(self->initial_parent_);
            }
            self->initial_parent_reflected_ = false;

            self->hwnd_ = nullptr;
            self->initial_parent_ = nullptr;
            self->current_parent_ = nullptr;
            self->subclass_id_ = 0;
            self->fn_ = nullptr;
            self->ctx_ = nullptr;

            ::RemoveWindowSubclass(hWnd, &SubclassGuard::subclass_proc, uIdSubclass);

            if (fn) {
                LRESULT lr = 0;
                fn(ctx, hWnd, msg, wParam, lParam, &lr);
            }
            return ::DefSubclassProc(hWnd, msg, wParam, lParam);
        }

        if (self->fn_) {
            LRESULT lr = 0;
            if (self->fn_(self->ctx_, hWnd, msg, wParam, lParam, &lr)) {
                if (is_reflected_msg(msg)) {
                    detail::mark_reflected_handled(hWnd, msg);
                }
                return lr;
            }
        }

        return ::DefSubclassProc(hWnd, msg, wParam, lParam);
    }

    HWND      hwnd_                     = nullptr;
    HWND      initial_parent_           = nullptr;
    HWND      current_parent_           = nullptr;
    UINT_PTR  subclass_id_              = 0;
    MessageFn fn_                       = nullptr;
    void*     ctx_                      = nullptr;
    bool      initial_parent_reflected_ = false;
    bool      current_parent_reflected_ = false;
};

// Convenience helper matching `attach_control_subclass` API.
inline bool attach_control_subclass(
    SubclassGuard& guard,
    HWND hWnd,
    SubclassGuard::MessageFn fn,
    void* ctx = nullptr,
    HWND explicitInitialParent = nullptr) noexcept
{
    return guard.attach(hWnd, fn, ctx, explicitInitialParent);
}

} // namespace edk::os::win32

#endif // EDK_OS_WIN32_SUBCLASS_HPP
