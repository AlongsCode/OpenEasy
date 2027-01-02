#pragma once

// 轻量级 Win32 控件基类 UnitBase（支持虚函数覆写与按需分配的 lambda 回调）。

#ifndef _WIN32
#error "edk/os/win32/unit_base.hpp is Windows-only. Include edk/os/ui_handle.hpp for OS-neutral code."
#endif

#include "../ui_handle.hpp"
#include "utf8.hpp"
#include "subclass.hpp"
#include "detail/unit_callbacks.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace edk::os::win32 {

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
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, WORD, LRESULT&> ||
                  std::is_invocable_r_v<bool, Fn&, LRESULT&> ||
                  std::is_invocable_v<Fn&, WORD> ||
                  std::is_invocable_v<Fn&>)
    void on_self_command(WORD notifyCode, Fn&& fn) {
        ensure_callbacks().set_command(notifyCode, std::forward<Fn>(fn));
    }

    // Reflected WM_NOTIFY by NMHDR::code (e.g. NM_CLICK, LVN_ITEMCHANGED, TVN_SELCHANGEDW).
    template <typename Fn>
        requires (std::is_invocable_v<Fn&, const NMHDR*, LRESULT&> ||
                  std::is_invocable_v<Fn&, const NMHDR*> ||
                  std::is_invocable_v<Fn&>)
    void on_self_notify(UINT notifyCode, Fn&& fn) {
        ensure_callbacks().set_notify(notifyCode, std::forward<Fn>(fn));
    }

    // Reflected WM_CTLCOLOR* handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, UINT, HDC, LRESULT&> ||
                  std::is_invocable_r_v<HBRUSH, Fn&, UINT, HDC> ||
                  std::is_invocable_r_v<HBRUSH, Fn&, HDC>)
    void on_self_ctlcolor(Fn&& fn) {
        ensure_callbacks().set_ctlcolor(std::forward<Fn>(fn));
    }

    // Reflected WM_DRAWITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, DRAWITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, DRAWITEMSTRUCT*>)
    void on_self_draw_item(Fn&& fn) {
        ensure_callbacks().set_draw_item(std::forward<Fn>(fn));
    }

    // Reflected WM_MEASUREITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, MEASUREITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, MEASUREITEMSTRUCT*>)
    void on_self_measure_item(Fn&& fn) {
        ensure_callbacks().set_measure_item(std::forward<Fn>(fn));
    }

    // Reflected WM_DELETEITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, DELETEITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, DELETEITEMSTRUCT*>)
    void on_self_delete_item(Fn&& fn) {
        ensure_callbacks().set_delete_item(std::forward<Fn>(fn));
    }

    // Reflected WM_COMPAREITEM handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, COMPAREITEMSTRUCT*, LRESULT&> ||
                  std::is_invocable_v<Fn&, COMPAREITEMSTRUCT*>)
    void on_self_compare_item(Fn&& fn) {
        ensure_callbacks().set_compare_item(std::forward<Fn>(fn));
    }

    // Reflected WM_HSCROLL / WM_VSCROLL handler.
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, UINT, WORD, WORD, LRESULT&> ||
                  std::is_invocable_v<Fn&, UINT, WORD, WORD> ||
                  std::is_invocable_v<Fn&, WORD, WORD>)
    void on_self_scroll(Fn&& fn) {
        ensure_callbacks().set_scroll(std::forward<Fn>(fn));
    }

    // Raw Win32 message lambda hook (any message ID, e.g. WM_LBUTTONDOWN, WM_PAINT, WM_USER + N).
    template <typename Fn>
        requires (std::is_invocable_r_v<bool, Fn&, HWND, WPARAM, LPARAM, LRESULT&> ||
                  std::is_invocable_v<Fn&, HWND, WPARAM, LPARAM> ||
                  std::is_invocable_r_v<bool, Fn&, WPARAM, LPARAM, LRESULT&> ||
                  std::is_invocable_v<Fn&, WPARAM, LPARAM> ||
                  std::is_invocable_v<Fn&>)
    void on_msg(UINT msg, Fn&& fn) {
        ensure_callbacks().set_msg(msg, std::forward<Fn>(fn));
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
    detail::UnitCallbackTable& ensure_callbacks() {
        if (!m_callbacks) {
            m_callbacks = std::make_unique<detail::UnitCallbackTable>();
        }
        if (m_hWnd && ::IsWindow(m_hWnd) && !m_subclass.attached()) {
            const HWND initParent = m_hInitialParent ? m_hInitialParent : ::GetParent(m_hWnd);
            m_hInitialParent = initParent;
            set_native(m_hWnd);
            m_subclass.attach(m_hWnd, &UnitBase::subclass_trampoline, this, initParent);
        }
        return *m_callbacks;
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
            detail::UnitCallbackTable::dispatch_nc_destroy(self->m_callbacks, hWnd, wParam, lParam);
            self->m_hWnd = nullptr;
            self->set_raw_native(0);
            self->on_nc_destroy(hWnd);
            return false;
        }

        LRESULT lr = 0;
        if (detail::UnitCallbackTable::dispatch(self->m_callbacks, hWnd, msg, wParam, lParam, lr)) {
            if (pResult) *pResult = lr;
            return true;
        }

        const bool handled = self->on_message(hWnd, msg, wParam, lParam, lr);
        if (handled && pResult) {
            *pResult = lr;
        }
        return handled;
    }

    SubclassGuard                              m_subclass;
    std::unique_ptr<detail::UnitCallbackTable> m_callbacks;
};

} // namespace edk::os::win32
