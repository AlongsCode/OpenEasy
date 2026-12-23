#pragma once

#include <edk.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <thread>
#include <type_traits>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <process.h>
#else
// Bionic supports pthreads but has no pthread_cancel or cancellation points.
#if !defined(__ANDROID__) && __has_include(<pthread.h>)
#include <pthread.h>
#define EDK_ETHREAD_HAS_PTHREAD_CANCEL 1
#else
#define EDK_ETHREAD_HAS_PTHREAD_CANCEL 0
#endif
#endif

namespace edk_lib::ethread {

// x86 沿用 SDT_INT 兼容旧版，x64 使用 SDT_PTR 避免句柄截断。
inline constexpr edk::abi::data_type_t kPtrSdt =
    (sizeof(void*) == 8) ? edk::abi::sdt_ptr : edk::abi::sdt_int;

inline void write_bool_result(edk::abi::mdata_inf* result, bool value) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    result->m_bool = value ? 1 : 0;
}

inline void write_ptr_result(edk::abi::mdata_inf* result, std::uintptr_t value) noexcept {
    if (!result) {
        return;
    }
    *result = {};
    result->m_uintptr = value;
}

[[nodiscard]] inline std::uintptr_t read_ptr_arg(const edk::abi::mdata_inf& arg) noexcept {
    if (arg.m_dtDataType == edk::abi::sdt_null) {
        return 0u;
    }
    if constexpr (sizeof(void*) == 8) {
        switch (arg.m_dtDataType) {
        case edk::abi::sdt_int:
        case edk::abi::sdt_uint32:
            return static_cast<std::uintptr_t>(arg.m_uint);
        case edk::abi::sdt_int_ptr:
            return static_cast<std::uintptr_t>(arg.m_intptr);
        case edk::abi::sdt_int64:
        case edk::abi::sdt_uint64:
            return static_cast<std::uintptr_t>(arg.m_uint64);
        default:
            return arg.m_uintptr;
        }
    } else {
        return arg.m_uintptr;
    }
}

[[nodiscard]] inline std::uintptr_t read_callable_addr(const edk::abi::mdata_inf& arg) noexcept {
    switch (arg.m_dtDataType) {
    case edk::abi::sdt_sub_ptr:
        return arg.m_dwSubCodeAdr;
    case edk::abi::sdt_ptr:
        return arg.m_uintptr;
    case edk::abi::sdt_int_ptr:
        return static_cast<std::uintptr_t>(arg.m_intptr);
    case edk::abi::sdt_int:
    case edk::abi::sdt_uint32:
        return static_cast<std::uintptr_t>(arg.m_uint);
    case edk::abi::sdt_int64:
    case edk::abi::sdt_uint64:
        if constexpr (sizeof(void*) == 8) {
            return static_cast<std::uintptr_t>(arg.m_uint64);
        }
        return 0u;
    default:
        return 0u;
    }
}

[[nodiscard]] inline std::uintptr_t read_thread_param(
    const edk::abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (!args || argc < 2 || args[1].m_dtDataType == edk::abi::sdt_null) {
        return 0u;
    }
    const auto& arg = args[1];
    if constexpr (sizeof(void*) == 8) {
        switch (arg.m_dtDataType) {
        case edk::abi::sdt_int:
            return static_cast<std::uintptr_t>(static_cast<std::intptr_t>(arg.m_int));
        case edk::abi::sdt_uint32:
            return static_cast<std::uintptr_t>(arg.m_uint);
        case edk::abi::sdt_int_ptr:
            return static_cast<std::uintptr_t>(arg.m_intptr);
        case edk::abi::sdt_ptr:
            return arg.m_uintptr;
        case edk::abi::sdt_int64:
        case edk::abi::sdt_uint64:
            return static_cast<std::uintptr_t>(arg.m_uint64);
        default:
            return arg.m_uintptr;
        }
    } else {
        return static_cast<std::uintptr_t>(arg.m_uint);
    }
}

inline void write_ptr_out(edk::abi::mdata_inf& arg, std::uintptr_t value) noexcept {
    if (arg.m_dtDataType == edk::abi::sdt_null) {
        return;
    }
    const auto dt = arg.m_dtDataType & ~edk::abi::dt_is_var;
    switch (dt) {
    case edk::abi::sdt_ptr:
        if (arg.m_pUintptr) {
            *arg.m_pUintptr = value;
        }
        break;
    case edk::abi::sdt_int_ptr:
        if (arg.m_pIntptr) {
            *arg.m_pIntptr = static_cast<std::intptr_t>(value);
        }
        break;
    case edk::abi::sdt_int64:
        if (arg.m_pInt64) {
            *arg.m_pInt64 = static_cast<std::int64_t>(value);
        }
        break;
    case edk::abi::sdt_uint64:
        if (arg.m_pUInt64) {
            *arg.m_pUInt64 = static_cast<std::uint64_t>(value);
        }
        break;
    case edk::abi::sdt_uint32:
        if (arg.m_pUInt) {
            *arg.m_pUInt = static_cast<std::uint32_t>(value);
        }
        break;
    case edk::abi::sdt_int:
    default:
        if (arg.m_pInt) {
            *arg.m_pInt = static_cast<std::int32_t>(value);
        }
        break;
    }
}

namespace detail {

// ============================================================================
// Critical Section (进入许可证) Registry — O(1), thread-safe, recursive
// ============================================================================

struct perm_entry {
#ifdef _WIN32
    // Keep CRITICAL_SECTION at offset 0 for legacy Win32 handle layout parity.
    CRITICAL_SECTION cs{};

    perm_entry() noexcept {
        if (!::InitializeCriticalSectionEx(&cs, 4000u, CRITICAL_SECTION_NO_DEBUG_INFO)) {
            ::InitializeCriticalSectionAndSpinCount(&cs, 4000u);
        }
    }

    ~perm_entry() noexcept {
        ::DeleteCriticalSection(&cs);
    }

    void lock() noexcept {
        ::EnterCriticalSection(&cs);
    }

    void unlock() noexcept {
        ::LeaveCriticalSection(&cs);
    }
#else
    std::recursive_mutex mtx;

    perm_entry() = default;
    ~perm_entry() noexcept = default;

    void lock() noexcept {
        try {
            mtx.lock();
        } catch (...) {
        }
    }

    void unlock() noexcept {
        mtx.unlock();
    }
#endif

    perm_entry(const perm_entry&) = delete;
    perm_entry& operator=(const perm_entry&) = delete;
};

#ifdef _WIN32
static_assert(std::is_standard_layout_v<perm_entry>,
    "perm_entry must be standard-layout so CRITICAL_SECTION stays at offset 0");
static_assert(offsetof(perm_entry, cs) == 0,
    "CRITICAL_SECTION must reside at offset 0 of perm_entry");
#endif

inline std::atomic<bool>& perm_registry_initialized() noexcept {
    static std::atomic<bool> initialized{false};
    return initialized;
}

struct perm_registry {
    std::shared_mutex mutex;
    std::unordered_map<std::uintptr_t, std::shared_ptr<perm_entry>> entries;

    perm_registry() noexcept {
        perm_registry_initialized().store(true, std::memory_order_release);
    }
};

inline perm_registry& get_perm_registry() noexcept {
    static perm_registry instance;
    return instance;
}

// ============================================================================
// Platform Thread Execution & Lifecycle
// ============================================================================

#ifdef _WIN32

struct win_thread_pack {
    std::uintptr_t fn_addr = 0u;
    std::uintptr_t param = 0u;
};

#if defined(_M_IX86) && defined(_MSC_VER)
// ESP-safe EBP-framed x86 trampoline:
// Preserves EBX/ESI/EDI and restores ESP after `call eax` so both 0-arg (`ret`)
// and 1-arg (`ret 4`) Easy Language subroutines execute safely under /O2 and /RTC1.
__declspec(noinline) inline unsigned int invoke_win32_thread_fn(
    std::uintptr_t fn_addr, std::uintptr_t param) noexcept {
    unsigned int exit_code = 0u;
    std::uint32_t saved_esp = 0u;
    __asm {
        push ebx
        push esi
        push edi
        mov saved_esp, esp
        mov eax, fn_addr
        mov ecx, param
        push ecx
        call eax
        mov esp, saved_esp
        mov exit_code, eax
        pop edi
        pop esi
        pop ebx
    }
    return exit_code;
}
#elif defined(_M_IX86) || defined(__i386__)
__attribute__((noinline)) inline unsigned int invoke_win32_thread_fn(
    std::uintptr_t fn_addr, std::uintptr_t param) noexcept {
    std::uintptr_t fn_eax = fn_addr;
    std::uintptr_t arg_edx = param;
    __asm__ __volatile__(
        "movl %%esp, %%esi\n\t"
        "pushl %%edx\n\t"
        "call *%%eax\n\t"
        "movl %%esi, %%esp\n\t"
        : "+a"(fn_eax), "+d"(arg_edx)
        :
        : "ecx", "esi", "memory", "cc", "st");
    return static_cast<unsigned int>(fn_eax);
}
#else
// Win64 / ARM64 calling conventions are caller-cleaned: passing 1 arg in RCX/X0
// is safe for both 0-arg and 1-arg Easy Language callbacks.
inline unsigned int invoke_win32_thread_fn(
    std::uintptr_t fn_addr, std::uintptr_t param) noexcept {
    using thread_cb_t = unsigned int (*)(std::uintptr_t);
    return reinterpret_cast<thread_cb_t>(fn_addr)(param);
}
#endif

inline unsigned int __stdcall win_thread_entry(void* raw) noexcept {
    std::unique_ptr<win_thread_pack> pack(static_cast<win_thread_pack*>(raw));
    if (!pack || pack->fn_addr == 0u) {
        return 0u;
    }
    const std::uintptr_t fn_addr = pack->fn_addr;
    const std::uintptr_t param = pack->param;
    // Free heap pack before invoking user code so TerminateThread leaks nothing.
    pack.reset();
    return invoke_win32_thread_fn(fn_addr, param);
}

// Isolated C-unwind-free SEH wrapper (no C++ destructors inside -> no MSVC C2712).
// Marked noinline under MSVC so __try/__except is never inlined into callers with C++ unwind objects.
#if defined(_MSC_VER)
__declspec(noinline) inline bool close_handle_seh(HANDLE h) noexcept {
    __try {
        return ::CloseHandle(h) != FALSE;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#else
inline bool close_handle_seh(HANDLE h) noexcept {
    return ::CloseHandle(h) != FALSE;
}
#endif

#else // !_WIN32 (Linux)

struct linux_thread_state {
    std::uintptr_t fn_addr = 0u;
    std::uintptr_t param = 0u;
    bool finished = false;
    std::mutex mutex;
    std::condition_variable cv;
};

struct linux_thread_entry {
    std::jthread thread;
    std::shared_ptr<linux_thread_state> state;
    std::jthread::native_handle_type native_tid{};
};

template <typename HandleT>
[[nodiscard]] inline std::uintptr_t native_handle_to_uintptr(HandleT handle) noexcept {
    if constexpr (std::is_pointer_v<HandleT>) {
        return reinterpret_cast<std::uintptr_t>(handle);
    } else {
        return static_cast<std::uintptr_t>(handle);
    }
}

inline void mark_linux_thread_finished(void* arg) noexcept {
    auto* state = static_cast<linux_thread_state*>(arg);
    if (!state) {
        return;
    }
    bool should_notify = false;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        if (!state->finished) {
            state->finished = true;
            should_notify = true;
        }
    }
    if (should_notify) {
        state->cv.notify_all();
    }
}

#if defined(__i386__)
// 16-byte-stack-aligned Linux i386 trampoline (not noexcept so pthread_cancel
// __forced_unwind can propagate cleanly without invoking std::terminate).
// Passing __builtin_frame_address(0) as an asm input guarantees an EBP frame
// (.cfi_def_cfa_register %ebp) under -O2 so DWARF unwinding works across %esp alignment.
__attribute__((noinline)) inline void invoke_linux_thread_fn(
    std::uintptr_t fn_addr, std::uintptr_t param) {
    void* fp = __builtin_frame_address(0);
    std::uintptr_t fn_eax = fn_addr;
    std::uintptr_t arg_edx = param;
    __asm__ __volatile__(
        "movl %%esp, %%esi\n\t"
        "andl $-16, %%esp\n\t"
        "subl $12, %%esp\n\t"
        "pushl %%edx\n\t"
        "call *%%eax\n\t"
        "movl %%esi, %%esp\n\t"
        : "+a"(fn_eax), "+d"(arg_edx)
        : "r"(fp)
        : "ecx", "esi", "memory", "cc", "st");
}
#else
// x86_64 / arm64 SysV ABI is caller-cleaned (not noexcept for pthread_cancel).
inline void invoke_linux_thread_fn(std::uintptr_t fn_addr, std::uintptr_t param) {
    using thread_cb_t = std::uintptr_t (*)(std::uintptr_t);
    (void)reinterpret_cast<thread_cb_t>(fn_addr)(param);
}
#endif

// Intentionally NOT noexcept so glibc pthread_cancel (__forced_unwind) unwinds safely.
inline void linux_thread_worker(std::shared_ptr<linux_thread_state> state) {
    if (!state) {
        return;
    }
    struct finish_guard {
        linux_thread_state* st;
        ~finish_guard() noexcept {
            mark_linux_thread_finished(st);
        }
    } guard{state.get()};

    const std::uintptr_t fn_addr = state->fn_addr;
    const std::uintptr_t param = state->param;
#if EDK_ETHREAD_HAS_PTHREAD_CANCEL
    (void)::pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, nullptr);
    (void)::pthread_setcanceltype(PTHREAD_CANCEL_DEFERRED, nullptr);
    pthread_cleanup_push(&mark_linux_thread_finished, state.get());
    if (fn_addr != 0u) {
        invoke_linux_thread_fn(fn_addr, param);
    }
    pthread_cleanup_pop(1);
#else
    if (fn_addr != 0u) {
        invoke_linux_thread_fn(fn_addr, param);
    }
#endif
}

#if EDK_ETHREAD_HAS_PTHREAD_CANCEL
struct cancel_disable_guard {
    int old_state = PTHREAD_CANCEL_ENABLE;
    bool active = false;

    cancel_disable_guard() noexcept {
        active = (::pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, &old_state) == 0);
    }

    ~cancel_disable_guard() noexcept {
        if (active) {
            (void)::pthread_setcancelstate(old_state, nullptr);
        }
    }

    cancel_disable_guard(const cancel_disable_guard&) = delete;
    cancel_disable_guard& operator=(const cancel_disable_guard&) = delete;
};
#endif

inline void detach_or_join_entries(
    std::unordered_map<std::uintptr_t, linux_thread_entry>& entries) noexcept {
#if EDK_ETHREAD_HAS_PTHREAD_CANCEL
    // Defer thread cancellation across pthread_join() so cleanup cannot abort
    // via __forced_unwind hitting this noexcept frame.
    cancel_disable_guard cancel_guard;
#endif
    const auto self_id = std::this_thread::get_id();
    for (auto& [handle, entry] : entries) {
        (void)handle;
        if (!entry.thread.joinable()) {
            continue;
        }
        bool is_finished = false;
        if (entry.state) {
            std::lock_guard<std::mutex> st_lock(entry.state->mutex);
            is_finished = entry.state->finished;
        }
        if (is_finished && entry.thread.get_id() != self_id) {
            try {
                entry.thread.join();
            } catch (...) {
                if (entry.thread.joinable()) {
                    try {
                        entry.thread.detach();
                    } catch (...) {
                    }
                }
            }
        } else {
            try {
                entry.thread.detach();
            } catch (...) {
            }
        }
    }
    entries.clear();
}

inline std::atomic<bool>& linux_thread_registry_initialized() noexcept {
    static std::atomic<bool> initialized{false};
    return initialized;
}

struct linux_thread_registry {
    std::mutex mutex;
    std::unordered_map<std::uintptr_t, linux_thread_entry> entries;

    linux_thread_registry() noexcept {
        linux_thread_registry_initialized().store(true, std::memory_order_release);
    }

    ~linux_thread_registry() noexcept {
        std::unordered_map<std::uintptr_t, linux_thread_entry> local_entries;
        {
            std::lock_guard<std::mutex> lock(mutex);
            local_entries.swap(entries);
        }
        detach_or_join_entries(local_entries);
    }
};

inline linux_thread_registry& get_linux_thread_registry() noexcept {
    static linux_thread_registry instance;
    return instance;
}

inline void cleanup_linux_threads() noexcept {
    if (!linux_thread_registry_initialized().load(std::memory_order_acquire)) {
        return;
    }
    std::unordered_map<std::uintptr_t, linux_thread_entry> local_entries;
    {
        auto& reg = get_linux_thread_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        local_entries.swap(reg.entries);
    }
    detach_or_join_entries(local_entries);
}

#endif // _WIN32

} // namespace detail

// ============================================================================
// Public Operations (Commands 0..7 & FreeLibData)
// ============================================================================

// Cmd 0: 启动线程
[[nodiscard]] inline bool create_thread(
    std::uintptr_t fn_addr,
    std::uintptr_t param,
    bool want_handle,
    std::uintptr_t& out_handle) noexcept {
    out_handle = 0u;
    if (fn_addr == 0u) {
        return false;
    }

#ifdef _WIN32
    std::unique_ptr<detail::win_thread_pack> pack;
    try {
        pack = std::make_unique<detail::win_thread_pack>(
            detail::win_thread_pack{fn_addr, param});
    } catch (...) {
        return false;
    }

    unsigned int tid = 0u;
    const std::uintptr_t raw_h = ::_beginthreadex(
        nullptr, 0u, &detail::win_thread_entry, pack.get(), 0u, &tid);
    if (raw_h == 0u || raw_h == static_cast<std::uintptr_t>(-1)) {
        return false;
    }
    (void)pack.release();

    HANDLE h = reinterpret_cast<HANDLE>(raw_h);
    if (want_handle) {
        out_handle = reinterpret_cast<std::uintptr_t>(h);
    } else {
        (void)detail::close_handle_seh(h);
    }
    return true;
#else
    std::shared_ptr<detail::linux_thread_state> state;
    try {
        state = std::make_shared<detail::linux_thread_state>();
    } catch (...) {
        return false;
    }
    state->fn_addr = fn_addr;
    state->param = param;

    std::jthread jt;
    try {
        jt = std::jthread(&detail::linux_thread_worker, state);
    } catch (...) {
        return false;
    }

    if (!want_handle) {
        try {
            jt.detach();
        } catch (...) {
            return false;
        }
        return true;
    }

    const auto native_tid = jt.native_handle();
    const std::uintptr_t handle_key = detail::native_handle_to_uintptr(native_tid);
    detail::linux_thread_entry entry{std::move(jt), std::move(state), native_tid};
    bool inserted = false;
    try {
        auto& reg = detail::get_linux_thread_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        auto [it, ok] = reg.entries.try_emplace(handle_key);
        if (ok) {
            it->second = std::move(entry);
            inserted = true;
        }
    } catch (...) {
        inserted = false;
    }
    if (!inserted) {
        if (entry.thread.joinable()) {
            try {
                entry.thread.detach();
            } catch (...) {
            }
        }
        return false;
    }

    out_handle = handle_key;
    return true;
#endif
}

// Cmd 1: 创建进入许可证
[[nodiscard]] inline std::uintptr_t create_critical_section() noexcept {
    std::shared_ptr<detail::perm_entry> entry;
    try {
        entry = std::make_shared<detail::perm_entry>();
    } catch (...) {
        return 0u;
    }
    const auto key = reinterpret_cast<std::uintptr_t>(entry.get());
    try {
        auto& reg = detail::get_perm_registry();
        std::unique_lock<std::shared_mutex> lock(reg.mutex);
        reg.entries.emplace(key, std::move(entry));
    } catch (...) {
        return 0u;
    }
    return key;
}

// Cmd 2: 删除进入许可证
[[nodiscard]] inline bool delete_critical_section(std::uintptr_t key) noexcept {
    if (key == 0u || !detail::perm_registry_initialized().load(std::memory_order_acquire)) {
        return false;
    }
    std::shared_ptr<detail::perm_entry> removed;
    {
        auto& reg = detail::get_perm_registry();
        std::unique_lock<std::shared_mutex> lock(reg.mutex);
        auto it = reg.entries.find(key);
        if (it == reg.entries.end()) {
            return false;
        }
        removed = std::move(it->second);
        reg.entries.erase(it);
    }
    removed.reset();
    return true;
}

// Cmd 3: 进入许可区
inline void enter_critical_section(std::uintptr_t key) noexcept {
    if (key == 0u || !detail::perm_registry_initialized().load(std::memory_order_acquire)) {
        return;
    }
    std::shared_ptr<detail::perm_entry> entry;
    {
        auto& reg = detail::get_perm_registry();
        std::shared_lock<std::shared_mutex> lock(reg.mutex);
        auto it = reg.entries.find(key);
        if (it == reg.entries.end()) {
            return;
        }
        entry = it->second;
    } // Release registry lock BEFORE blocking on entry->lock()!
    if (entry) {
        entry->lock();
    }
}

// Cmd 4: 退出许可区
inline void leave_critical_section(std::uintptr_t key) noexcept {
    if (key == 0u || !detail::perm_registry_initialized().load(std::memory_order_acquire)) {
        return;
    }
    std::shared_ptr<detail::perm_entry> entry;
    {
        auto& reg = detail::get_perm_registry();
        std::shared_lock<std::shared_mutex> lock(reg.mutex);
        auto it = reg.entries.find(key);
        if (it == reg.entries.end()) {
            return;
        }
        entry = it->second;
    } // Release registry lock BEFORE unlocking entry!
    if (entry) {
        entry->unlock();
    }
}

// Cmd 5: 等待线程
// Matches original Windows EThread.fne:
//   - timeout omitted or < 0 -> infinite wait
//   - timeout >= 0 (including 0) -> wait up to timeout ms
//   - returns true on both completion and timeout; returns false on invalid handle (WAIT_FAILED).
// Intentionally NOT noexcept on Linux so pthread_cancel (__forced_unwind) during cv.wait/wait_for
// unwinds cleanly back to linux_thread_worker instead of calling std::terminate().
[[nodiscard]] inline bool wait_thread(
    std::uintptr_t handle_val, std::int32_t timeout_ms, bool has_timeout) {
    if (handle_val == 0u) {
        return false;
    }
#ifdef _WIN32
    const DWORD wait_ms = (has_timeout && timeout_ms >= 0)
        ? static_cast<DWORD>(timeout_ms)
        : INFINITE;
    const DWORD r = ::WaitForSingleObject(reinterpret_cast<HANDLE>(handle_val), wait_ms);
    return r != WAIT_FAILED;
#else
    if (!detail::linux_thread_registry_initialized().load(std::memory_order_acquire)) {
        return false;
    }
    std::shared_ptr<detail::linux_thread_state> state;
    {
        auto& reg = detail::get_linux_thread_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        auto it = reg.entries.find(handle_val);
        if (it == reg.entries.end() || !it->second.state) {
            return false;
        }
        state = it->second.state;
    } // Release registry lock BEFORE waiting on condition_variable!

    std::unique_lock<std::mutex> st_lock(state->mutex);
    if (has_timeout && timeout_ms >= 0) {
        (void)state->cv.wait_for(
            st_lock,
            std::chrono::milliseconds(timeout_ms),
            [&state]() noexcept { return state->finished; });
    } else {
        state->cv.wait(
            st_lock,
            [&state]() noexcept { return state->finished; });
    }
    // Keep registry entry alive until CloseThreadHandle; match Win32 (WAIT_OBJECT_0 & WAIT_TIMEOUT -> true).
    return true;
#endif
}

// Cmd 6: 强制结束线程
[[nodiscard]] inline bool terminate_thread(std::uintptr_t handle_val) noexcept {
    if (handle_val == 0u) {
        return false;
    }
#ifdef _WIN32
    return ::TerminateThread(
               reinterpret_cast<HANDLE>(handle_val),
               static_cast<DWORD>(-1)) != FALSE;
#else
    if (!detail::linux_thread_registry_initialized().load(std::memory_order_acquire)) {
        return false;
    }
    auto& reg = detail::get_linux_thread_registry();
    std::lock_guard<std::mutex> lock(reg.mutex);
    auto it = reg.entries.find(handle_val);
    if (it == reg.entries.end()) {
        return false;
    }
#if EDK_ETHREAD_HAS_PTHREAD_CANCEL
    return ::pthread_cancel(it->second.native_tid) == 0;
#else
    return false;
#endif
#endif
}

// Cmd 7: 关闭线程句柄
[[nodiscard]] inline bool close_thread_handle(std::uintptr_t handle_val) noexcept {
    if (handle_val == 0u) {
        return false;
    }
#ifdef _WIN32
    return detail::close_handle_seh(reinterpret_cast<HANDLE>(handle_val));
#else
    if (!detail::linux_thread_registry_initialized().load(std::memory_order_acquire)) {
        return false;
    }
    detail::linux_thread_entry extracted;
    {
        auto& reg = detail::get_linux_thread_registry();
        std::lock_guard<std::mutex> lock(reg.mutex);
        auto it = reg.entries.find(handle_val);
        if (it == reg.entries.end()) {
            return false;
        }
        extracted = std::move(it->second);
        reg.entries.erase(it);
    }
    // Detach outside registry lock so CloseThreadHandle never blocks.
    if (extracted.thread.joinable()) {
        try {
            extracted.thread.detach();
        } catch (...) {
            return false;
        }
    }
    return true;
#endif
}

// NotifyLib::FreeLibData cleanup hook
inline void cleanup_all() noexcept {
#ifndef _WIN32
    detail::cleanup_linux_threads();
#endif
    if (!detail::perm_registry_initialized().load(std::memory_order_acquire)) {
        return;
    }
    std::unordered_map<std::uintptr_t, std::shared_ptr<detail::perm_entry>> local_entries;
    {
        auto& reg = detail::get_perm_registry();
        std::unique_lock<std::shared_mutex> lock(reg.mutex);
        local_entries.swap(reg.entries);
    }
    local_entries.clear();
}

} // namespace edk_lib::ethread

#ifdef EDK_ETHREAD_HAS_PTHREAD_CANCEL
#undef EDK_ETHREAD_HAS_PTHREAD_CANCEL
#endif
