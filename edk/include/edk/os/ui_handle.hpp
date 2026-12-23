#pragma once
#ifndef EDK_OS_UI_HANDLE_HPP
#define EDK_OS_UI_HANDLE_HPP

// 平台无关的窗口句柄包装与宿主通知 1007–1011 注册表：
//   1007 Create(native, 0) -> hunit
//   1008 Delete(hunit, flags) -> 1/0（flags==0 时销毁原生句柄，!=0 或已分离时仅删包装）
//   1009 Detach(hunit, 0) -> native（仅解绑，包装存活待 1011/1008）
//   1010 GetHwnd(hunit, 0) -> native（存活表校验，无效/已删返回 0）
//   1011 Attach(native, hunit) -> 1/0（注意参数顺序：p1=native，p2=hunit）

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../abi.hpp"

namespace edk::os::ui {

namespace detail {

template <typename NativeHandle>
struct native_handle_traits {
    static_assert(
        std::is_pointer_v<NativeHandle> || std::is_integral_v<NativeHandle>,
        "edk::os::ui::WindowHandleRegistry requires a pointer or integral NativeHandle");
    static_assert(
        sizeof(NativeHandle) <= sizeof(std::uintptr_t),
        "NativeHandle must fit losslessly in std::uintptr_t / edk::abi::notify_param_t");

    [[nodiscard]] static constexpr NativeHandle null_handle() noexcept {
        if constexpr (std::is_pointer_v<NativeHandle>) {
            return nullptr;
        } else {
            return static_cast<NativeHandle>(0);
        }
    }

    [[nodiscard]] static constexpr bool is_null(NativeHandle h) noexcept {
        return h == null_handle();
    }

    [[nodiscard]] static std::uintptr_t to_raw(NativeHandle h) noexcept {
        if constexpr (std::is_pointer_v<NativeHandle>) {
            return reinterpret_cast<std::uintptr_t>(h);
        } else {
            return static_cast<std::uintptr_t>(h);
        }
    }

    [[nodiscard]] static NativeHandle from_raw(std::uintptr_t raw) noexcept {
        if constexpr (std::is_pointer_v<NativeHandle>) {
            return reinterpret_cast<NativeHandle>(raw);
        } else {
            return static_cast<NativeHandle>(raw);
        }
    }
};

} // namespace detail

// ============================================================================
// Platform-neutral opaque wrapper carried across Easy Language's hunit_t ABI.
// ============================================================================
class WindowHandleBase {
public:
    WindowHandleBase() noexcept = default;
    explicit WindowHandleBase(std::uintptr_t raw_native, void* user_data = nullptr, std::uint32_t kind_tag = 0) noexcept
        : native_raw_(raw_native), user_data_(user_data), kind_tag_(kind_tag) {}

    virtual ~WindowHandleBase() = default;

    WindowHandleBase(const WindowHandleBase&) = delete;
    WindowHandleBase& operator=(const WindowHandleBase&) = delete;

    [[nodiscard]] std::uintptr_t raw_native() const noexcept { return native_raw_; }
    void set_raw_native(std::uintptr_t raw) noexcept { native_raw_ = raw; }
    [[nodiscard]] bool is_attached() const noexcept { return native_raw_ != 0; }
    [[nodiscard]] const std::uintptr_t* native_slot_address() const noexcept { return &native_raw_; }

    template <typename NativeHandle>
    [[nodiscard]] NativeHandle native_as() const noexcept {
        return detail::native_handle_traits<NativeHandle>::from_raw(native_raw_);
    }

    template <typename NativeHandle>
    void set_native(NativeHandle h) noexcept {
        native_raw_ = detail::native_handle_traits<NativeHandle>::to_raw(h);
    }

    [[nodiscard]] void* user_data() const noexcept { return user_data_; }
    void set_user_data(void* p) noexcept { user_data_ = p; }

    [[nodiscard]] std::uint32_t kind_tag() const noexcept { return kind_tag_; }
    void set_kind_tag(std::uint32_t tag) noexcept { kind_tag_ = tag; }

private:
#if defined(_WIN32) && !defined(_WIN64)
    // Align `native_raw_` to byte offset +0x1C (28) on 32-bit Windows
    // (4-byte vptr at +0x00 + 24-byte pad at +0x04..+0x1B -> native_raw_ at +0x1C,
    // sizeof(WindowHandleBase) >= 32) so legacy x86 MFC 4.2 CWnd::m_hWnd layout
    // probes (e.g. Mfc42Wnd_Handle) work without linking MFC.
    // No extra padding is added on x64 or non-Windows platforms.
    [[maybe_unused]] std::uint32_t mfc42_compat_pad_[6]{};
#endif
    std::uintptr_t native_raw_ = 0;
    void*          user_data_  = nullptr;
    std::uint32_t  kind_tag_   = 0;
};

#if defined(_WIN32) && !defined(_WIN64)
static_assert(sizeof(WindowHandleBase) >= 32,
    "x86 WindowHandleBase must be at least 32 bytes for Mfc42Wnd ReadProcessMemory probes");
#endif

// Default liveness / destruction policies for OS-neutral usage & testing.
struct AlwaysAlive {
    template <typename NativeHandle>
    [[nodiscard]] constexpr bool operator()(NativeHandle h) const noexcept {
        return !detail::native_handle_traits<NativeHandle>::is_null(h);
    }
};

struct NoopDestroy {
    template <typename NativeHandle>
    constexpr void operator()(NativeHandle) const noexcept {}
};

// ============================================================================
// Thread-safe OS-neutral 1007–1011 Window Handle Registry.
// ============================================================================
template <
    typename NativeHandle,
    typename IsAliveFn = AlwaysAlive,
    typename DestroyFn = NoopDestroy>
class WindowHandleRegistry {
public:
    using native_handle_type = NativeHandle;
    using traits_type        = detail::native_handle_traits<NativeHandle>;

    WindowHandleRegistry() = default;
    explicit WindowHandleRegistry(IsAliveFn is_alive, DestroyFn destroy_fn = DestroyFn{})
        : is_alive_(std::move(is_alive)), destroy_fn_(std::move(destroy_fn)) {}

    ~WindowHandleRegistry() {
        clear(false);
    }

    WindowHandleRegistry(const WindowHandleRegistry&) = delete;
    WindowHandleRegistry& operator=(const WindowHandleRegistry&) = delete;
    WindowHandleRegistry(WindowHandleRegistry&&) = delete;
    WindowHandleRegistry& operator=(WindowHandleRegistry&&) = delete;

    // 1007: Create a new permanent wrapper for an alive, currently unwrapped native handle.
    // Returns 0 on null handle, dead handle, or duplicate permanent wrapper attempt.
    [[nodiscard]] edk::abi::hunit_t create_from_native(NativeHandle native) {
        if (traits_type::is_null(native)) return 0;
        const std::uintptr_t raw = traits_type::to_raw(native);
        if (raw == 0) return 0;

        std::lock_guard<std::mutex> lock(mutex_);
        if (!is_alive_(native)) return 0;

        if (native_to_hunit_.find(raw) != native_to_hunit_.end()) {
            // Native handle is alive and already permanently wrapped — reject duplicate.
            return 0;
        }

        auto wrapper = std::make_unique<WindowHandleBase>(raw);
        const edk::abi::hunit_t hunit = edk::abi::NotifyPtr(wrapper.get());
        live_.emplace(hunit, std::move(wrapper));
        native_to_hunit_.emplace(raw, hunit);
        return hunit;
    }

    // Register a caller-constructed WindowHandleBase (or derived UI unit) into the live registry.
    // If wrapper->raw_native() != 0, validates liveness and rejects duplicate native bindings.
    [[nodiscard]] edk::abi::hunit_t register_existing(std::unique_ptr<WindowHandleBase> wrapper) {
        if (!wrapper) return 0;
        const std::uintptr_t raw = wrapper->raw_native();

        std::lock_guard<std::mutex> lock(mutex_);
        if (raw != 0) {
            const NativeHandle native = traits_type::from_raw(raw);
            if (!is_alive_(native)) return 0;
            if (native_to_hunit_.find(raw) != native_to_hunit_.end()) return 0;
        }

        const edk::abi::hunit_t hunit = edk::abi::NotifyPtr(wrapper.get());
        live_.emplace(hunit, std::move(wrapper));
        if (raw != 0) {
            native_to_hunit_.emplace(raw, hunit);
        }
        return hunit;
    }

    // 1008: Delete wrapper object and remove its live/native mappings.
    // - Safe no-op (returns false) for null or unknown/already-deleted hunit.
    // - If still attached and destroy_native == true, destroys native handle OUTSIDE lock
    //   to prevent deadlocks when synchronous destroy notifications (e.g. WM_NCDESTROY) re-enter.
    // - If already detached (via 1009), deletes wrapper only without touching native handle.
    bool destroy(edk::abi::hunit_t hunit, bool destroy_native = true) {
        if (hunit == 0) return false;

        std::unique_ptr<WindowHandleBase> owned;
        std::uintptr_t raw = 0;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = live_.find(hunit);
            if (it == live_.end()) return false;

            owned = std::move(it->second);
            live_.erase(it);

            raw = owned->raw_native();
            if (raw != 0) {
                const auto nit = native_to_hunit_.find(raw);
                if (nit != native_to_hunit_.end() && nit->second == hunit) {
                    native_to_hunit_.erase(nit);
                }
                owned->set_raw_native(0);
            }
        }

        if (destroy_native && raw != 0) {
            const NativeHandle native = traits_type::from_raw(raw);
            if (is_alive_(native)) {
                destroy_fn_(native);
            }
        }
        owned.reset();
        return true;
    }

    // 1009: Detach native handle from wrapper WITHOUT destroying native handle or wrapper.
    // Wrapper remains in live set so 1011 can re-attach a new handle and 1008 later frees it.
    [[nodiscard]] NativeHandle detach(edk::abi::hunit_t hunit) {
        if (hunit == 0) return traits_type::null_handle();

        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = live_.find(hunit);
        if (it == live_.end()) return traits_type::null_handle();

        const std::uintptr_t raw = it->second->raw_native();
        if (raw == 0) return traits_type::null_handle();

        const auto nit = native_to_hunit_.find(raw);
        if (nit != native_to_hunit_.end() && nit->second == hunit) {
            native_to_hunit_.erase(nit);
        }
        it->second->set_raw_native(0);
        return traits_type::from_raw(raw);
    }

    // 1010: Resolve live wrapper to its attached native handle.
    // Safe live-set check: null, stale/freed, or detached hunit always returns null handle.
    // Automatically prunes stale native mapping if OS destroyed the native handle externally.
    [[nodiscard]] NativeHandle get_native(edk::abi::hunit_t hunit) {
        if (hunit == 0) return traits_type::null_handle();

        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = live_.find(hunit);
        if (it == live_.end()) return traits_type::null_handle();

        const std::uintptr_t raw = it->second->raw_native();
        if (raw == 0) return traits_type::null_handle();

        const NativeHandle native = traits_type::from_raw(raw);
        if (!is_alive_(native)) {
            const auto nit = native_to_hunit_.find(raw);
            if (nit != native_to_hunit_.end() && nit->second == hunit) {
                native_to_hunit_.erase(nit);
            }
            it->second->set_raw_native(0);
            return traits_type::null_handle();
        }
        return native;
    }

    // 1011 (C++ order: wrapper hunit first, native handle second):
    // Binds an alive, unwrapped native handle to a live, currently detached wrapper.
    // Returns false if hunit is null/unknown/already-attached, or native is null/dead/already-wrapped.
    [[nodiscard]] bool attach(edk::abi::hunit_t hunit, NativeHandle native) {
        if (hunit == 0 || traits_type::is_null(native)) return false;
        const std::uintptr_t raw = traits_type::to_raw(native);
        if (raw == 0) return false;

        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = live_.find(hunit);
        if (it == live_.end()) return false;

        // Reject reattach of an already-attached wrapper (caller must detach first).
        if (it->second->raw_native() != 0) return false;

        if (!is_alive_(native)) return false;

        // Reject native handle already permanently wrapped by another wrapper.
        if (native_to_hunit_.find(raw) != native_to_hunit_.end()) return false;

        it->second->set_raw_native(raw);
        native_to_hunit_.emplace(raw, hunit);
        return true;
    }

    // Notify registry that a native handle was destroyed externally (e.g. WM_NCDESTROY).
    // Clears the native mapping while keeping the wrapper safely valid until 1008 deletes it.
    bool on_native_destroyed(NativeHandle native) {
        if (traits_type::is_null(native)) return false;
        const std::uintptr_t raw = traits_type::to_raw(native);
        if (raw == 0) return false;

        std::lock_guard<std::mutex> lock(mutex_);
        const auto nit = native_to_hunit_.find(raw);
        if (nit == native_to_hunit_.end()) return false;

        const edk::abi::hunit_t hunit = nit->second;
        native_to_hunit_.erase(nit);
        if (const auto it = live_.find(hunit); it != live_.end() && it->second->raw_native() == raw) {
            it->second->set_raw_native(0);
        }
        return true;
    }

    [[nodiscard]] edk::abi::hunit_t find_by_native(NativeHandle native) const {
        if (traits_type::is_null(native)) return 0;
        const std::uintptr_t raw = traits_type::to_raw(native);
        if (raw == 0) return 0;

        std::lock_guard<std::mutex> lock(mutex_);
        const auto nit = native_to_hunit_.find(raw);
        return (nit != native_to_hunit_.end()) ? nit->second : 0;
    }

    [[nodiscard]] bool contains(edk::abi::hunit_t hunit) const {
        if (hunit == 0) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return live_.find(hunit) != live_.end();
    }

    [[nodiscard]] WindowHandleBase* get_wrapper(edk::abi::hunit_t hunit) const {
        if (hunit == 0) return nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = live_.find(hunit);
        return (it != live_.end()) ? it->second.get() : nullptr;
    }

    [[nodiscard]] std::size_t size() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return live_.size();
    }

    [[nodiscard]] bool empty() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return live_.empty();
    }

    void clear(bool destroy_natives = false) {
        std::vector<std::pair<std::uintptr_t, std::unique_ptr<WindowHandleBase>>> drained;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            drained.reserve(live_.size());
            for (auto& kv : live_) {
                const std::uintptr_t raw = kv.second ? kv.second->raw_native() : 0;
                if (kv.second) kv.second->set_raw_native(0);
                drained.emplace_back(raw, std::move(kv.second));
            }
            live_.clear();
            native_to_hunit_.clear();
        }
        if (destroy_natives) {
            for (auto& item : drained) {
                if (item.first != 0) {
                    const NativeHandle native = traits_type::from_raw(item.first);
                    if (is_alive_(native)) {
                        destroy_fn_(native);
                    }
                }
            }
        }
        drained.clear();
    }

    // Standard Easy Language NotifyLib 1007–1011 dispatcher.
    // Sets `handled = true` iff `code` is in [1007..1011].
    // Wire ABI parameter mapping:
    //   1007 NasCreateCwndObjectFromHwnd(dwParam1 = native, dwParam2 = 0) -> hunit_t
    //   1008 NasDeleteCwndObject        (dwParam1 = hunit,  dwParam2 = flags) -> 1/0
    //   1009 NasDetachCwndObject        (dwParam1 = hunit,  dwParam2 = 0) -> native
    //   1010 NasGetHwndOfCwndObject     (dwParam1 = hunit,  dwParam2 = 0) -> native
    //   1011 NasAttachCwndObject        (dwParam1 = native, dwParam2 = hunit) -> 1/0
    [[nodiscard]] edk::abi::notify_ret_t dispatch_notify_1007_1011(
        edk::abi::NotifyLib code,
        edk::abi::notify_param_t dwParam1,
        edk::abi::notify_param_t dwParam2,
        bool& handled,
        bool destroy_native_on_delete = true)
    {
        switch (code) {
        case edk::abi::NotifyLib::NasCreateCwndObjectFromHwnd:
            handled = true;
            return static_cast<edk::abi::notify_ret_t>(
                create_from_native(traits_type::from_raw(static_cast<std::uintptr_t>(dwParam1))));

        case edk::abi::NotifyLib::NasDeleteCwndObject: {
            handled = true;
            // dwParam2 == 0: destroy attached native widget (if enabled) + delete wrapper.
            // dwParam2 != 0 (e.g. 1 from WM_NCDESTROY or 2 after external DestroyWindow):
            // delete wrapper only without destroying the native widget.
            const bool should_destroy_native = destroy_native_on_delete && (dwParam2 == 0);
            return destroy(static_cast<edk::abi::hunit_t>(dwParam1), should_destroy_native)
                ? static_cast<edk::abi::notify_ret_t>(1u)
                : static_cast<edk::abi::notify_ret_t>(0u);
        }

        case edk::abi::NotifyLib::NasDetachCwndObject:
            handled = true;
            return static_cast<edk::abi::notify_ret_t>(
                traits_type::to_raw(detach(static_cast<edk::abi::hunit_t>(dwParam1))));

        case edk::abi::NotifyLib::NasGetHwndOfCwndObject:
            handled = true;
            return static_cast<edk::abi::notify_ret_t>(
                traits_type::to_raw(get_native(static_cast<edk::abi::hunit_t>(dwParam1))));

        case edk::abi::NotifyLib::NasAttachCwndObject:
            // E-Language 1011 wire ABI: dwParam1 = native handle (HWND), dwParam2 = wrapper (HUNIT).
            handled = true;
            return attach(
                static_cast<edk::abi::hunit_t>(dwParam2),
                traits_type::from_raw(static_cast<std::uintptr_t>(dwParam1)))
                ? static_cast<edk::abi::notify_ret_t>(1u)
                : static_cast<edk::abi::notify_ret_t>(0u);

        default:
            handled = false;
            return edk::abi::nr_ok;
        }
    }

    [[nodiscard]] std::optional<edk::abi::notify_ret_t> try_dispatch_notify_1007_1011(
        edk::abi::NotifyLib code,
        edk::abi::notify_param_t dwParam1,
        edk::abi::notify_param_t dwParam2,
        bool destroy_native_on_delete = true)
    {
        bool handled = false;
        const auto ret = dispatch_notify_1007_1011(code, dwParam1, dwParam2, handled, destroy_native_on_delete);
        if (!handled) return std::nullopt;
        return ret;
    }

private:
    mutable std::mutex mutex_;
    IsAliveFn is_alive_{};
    DestroyFn destroy_fn_{};
    std::unordered_map<edk::abi::hunit_t, std::unique_ptr<WindowHandleBase>> live_;
    std::unordered_map<std::uintptr_t, edk::abi::hunit_t> native_to_hunit_;
};

} // namespace edk::os::ui

#endif // EDK_OS_UI_HANDLE_HPP
