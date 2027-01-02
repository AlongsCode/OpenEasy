#include "library.hpp"
#include "spec_call.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace edk_lib::spec {

namespace {

struct delay_call_payload {
    std::vector<edk::abi::mdata_inf> sub_args;
    std::vector<std::unique_ptr<char[]>> owned_texts;
    std::vector<std::unique_ptr<edk::abi::byte_t[]>> owned_bins;
};

struct delay_call_entry {
    std::unique_ptr<delay_call_payload> payload;
#ifdef _WIN32
    UINT timer_id = 0u;
    DWORD callback_tid = 0u;
#endif
    bool cancelled = false;
    bool fired = false;
};

[[nodiscard]] std::shared_ptr<delay_call_entry> make_delay_entry(
    const edk::abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc < 2) {
        return nullptr;
    }
    auto payload = std::make_unique<delay_call_payload>();
    const std::size_t sub_argc = static_cast<std::size_t>(argc - 1);
    payload->sub_args.assign(args + 1, args + argc);

    // 深拷贝附加的文本与字节集参数（sub_args 下标 >= 3），防止调用方表达式临时缓冲区失效。
    for (std::size_t i = 3; i < sub_argc; ++i) {
        auto& slot = payload->sub_args[i];
        if (slot.m_dtDataType == edk::abi::sdt_text && slot.m_pText) {
            const std::size_t len = std::strlen(slot.m_pText);
            auto copy = std::make_unique<char[]>(len + 1u);
            std::memcpy(copy.get(), slot.m_pText, len + 1u);
            slot.m_pText = copy.get();
            payload->owned_texts.push_back(std::move(copy));
        } else if (slot.m_dtDataType == edk::abi::sdt_bin && slot.m_pBin) {
            std::int32_t bin_len = 0;
            std::memcpy(&bin_len, slot.m_pBin + sizeof(std::int32_t), sizeof(bin_len));
            if (bin_len >= 0) {
                const std::size_t total = 2u * sizeof(std::int32_t) + static_cast<std::size_t>(bin_len);
                auto copy = std::make_unique<edk::abi::byte_t[]>(total);
                std::memcpy(copy.get(), slot.m_pBin, total);
                slot.m_pBin = copy.get();
                payload->owned_bins.push_back(std::move(copy));
            } else {
                slot.m_pBin = nullptr;
            }
        }
    }

    auto entry = std::make_shared<delay_call_entry>();
    entry->payload = std::move(payload);
    return entry;
}

bool& tls_in_delay_callback() noexcept {
    thread_local bool flag = false;
    return flag;
}

std::atomic<bool>& delay_manager_initialized() noexcept {
    static std::atomic<bool> initialized{false};
    return initialized;
}

void shutdown_delay_timers() noexcept;

#ifndef _WIN32
struct linux_worker_slot {
    std::shared_ptr<std::atomic<bool>> done;
    std::thread worker;
};
#endif

struct delay_timer_manager {
    std::mutex mutex;
    std::condition_variable cv;
    bool shutting_down = false;
    std::size_t in_flight = 0;
#ifdef _WIN32
    std::size_t arming_count = 0;
    std::uintptr_t next_token = 1u;
    std::unordered_map<std::uintptr_t, std::shared_ptr<delay_call_entry>> entries;
#else
    std::vector<linux_worker_slot> workers;
#endif

    delay_timer_manager() noexcept {
        delay_manager_initialized().store(true, std::memory_order_release);
        edk_lib::spec::register_cleanup(&shutdown_delay_timers);
    }
};

delay_timer_manager& get_delay_manager() noexcept {
    static delay_timer_manager instance;
    return instance;
}

#ifdef _WIN32

void CALLBACK win_delay_timer_proc(
    UINT uTimerID, UINT, DWORD_PTR dwUser, DWORD_PTR, DWORD_PTR) noexcept {
    auto& mgr = get_delay_manager();
    const auto token = static_cast<std::uintptr_t>(dwUser);
    std::unique_ptr<delay_call_payload> payload;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        auto it = mgr.entries.find(token);
        if (it == mgr.entries.end() || !it->second || it->second->cancelled || it->second->fired) {
            return;
        }
        it->second->fired = true;
        it->second->timer_id = uTimerID;
        it->second->callback_tid = ::GetCurrentThreadId();
        payload = std::move(it->second->payload);
        ++mgr.in_flight;
    }

    struct in_flight_guard {
        delay_timer_manager& mgr_ref;
        std::uintptr_t tok;
        std::unique_ptr<delay_call_payload>& payload_ref;
        bool prev_flag;

        in_flight_guard(
            delay_timer_manager& m,
            std::uintptr_t t,
            std::unique_ptr<delay_call_payload>& p) noexcept
            : mgr_ref(m), tok(t), payload_ref(p), prev_flag(tls_in_delay_callback()) {
            tls_in_delay_callback() = true;
        }

        ~in_flight_guard() noexcept {
            tls_in_delay_callback() = prev_flag;
            payload_ref.reset();
            std::shared_ptr<delay_call_entry> entry_drop;
            {
                std::lock_guard<std::mutex> lock(mgr_ref.mutex);
                auto it = mgr_ref.entries.find(tok);
                if (it != mgr_ref.entries.end()) {
                    entry_drop = std::move(it->second);
                    mgr_ref.entries.erase(it);
                }
            }
            entry_drop.reset();
            {
                std::lock_guard<std::mutex> lock(mgr_ref.mutex);
                --mgr_ref.in_flight;
                if (mgr_ref.in_flight == 0u) {
                    mgr_ref.cv.notify_all();
                }
            }
        }
    } guard(mgr, token, payload);

    if (payload && !payload->sub_args.empty()) {
        (void)detail::call_function_impl(
            payload->sub_args.data(),
            static_cast<std::int32_t>(payload->sub_args.size()));
    }
}

void shutdown_delay_timers() noexcept {
    if (!delay_manager_initialized().load(std::memory_order_acquire)) {
        return;
    }
    auto& mgr = get_delay_manager();
    const DWORD self_tid = ::GetCurrentThreadId();
    std::unordered_map<std::uintptr_t, std::shared_ptr<delay_call_entry>> local_entries;
    {
        std::unique_lock<std::mutex> lock(mgr.mutex);
        mgr.shutting_down = true;
        if (!tls_in_delay_callback()) {
            mgr.cv.wait(lock, [&]() noexcept { return mgr.arming_count == 0u; });
        }
        for (auto& [tok, ent] : mgr.entries) {
            (void)tok;
            if (ent) {
                ent->cancelled = true;
            }
        }
        local_entries.swap(mgr.entries);
    }

    // 在锁外停止未触发及非当前线程的定时器，TIME_KILL_SYNCHRONOUS 保证回调已返回。
    for (auto& [tok, ent] : local_entries) {
        (void)tok;
        if (ent && ent->timer_id != 0u && ent->callback_tid != self_tid) {
            ::timeKillEvent(ent->timer_id);
        }
    }
    local_entries.clear();

    std::unique_lock<std::mutex> lock(mgr.mutex);
    if (!tls_in_delay_callback()) {
        mgr.cv.wait(lock, [&]() noexcept { return mgr.in_flight == 0u; });
    }
    mgr.shutting_down = false;
}

bool schedule_delay_call(
    std::int32_t delay_ms,
    std::uint32_t resolution_ms,
    const edk::abi::mdata_inf* args,
    std::int32_t argc) noexcept {
    std::shared_ptr<delay_call_entry> entry;
    try {
        entry = make_delay_entry(args, argc);
    } catch (...) {
        return false;
    }
    if (!entry) {
        return false;
    }

    auto& mgr = get_delay_manager();
    std::uintptr_t token = 0u;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        if (mgr.shutting_down) {
            return false;
        }
        do {
            token = mgr.next_token++;
            if (token == 0u) {
                token = mgr.next_token++;
            }
        } while (mgr.entries.find(token) != mgr.entries.end());

        try {
            mgr.entries.emplace(token, entry);
        } catch (...) {
            return false;
        }
        ++mgr.arming_count;
    }

    const UINT timer_id = ::timeSetEvent(
        static_cast<UINT>(delay_ms),
        static_cast<UINT>(resolution_ms),
        &win_delay_timer_proc,
        static_cast<DWORD_PTR>(token),
        TIME_ONESHOT | TIME_KILL_SYNCHRONOUS);

    bool need_kill_on_shutdown = false;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        if (timer_id == 0u) {
            mgr.entries.erase(token);
            --mgr.arming_count;
            if (mgr.arming_count == 0u) {
                mgr.cv.notify_all();
            }
            return false;
        }
        if (mgr.shutting_down || entry->cancelled) {
            mgr.entries.erase(token);
            need_kill_on_shutdown = true;
        } else {
            entry->timer_id = timer_id;
            --mgr.arming_count;
            if (mgr.arming_count == 0u) {
                mgr.cv.notify_all();
            }
            return true;
        }
    }

    if (need_kill_on_shutdown) {
        ::timeKillEvent(timer_id);
        std::lock_guard<std::mutex> lock(mgr.mutex);
        --mgr.arming_count;
        if (mgr.arming_count == 0u) {
            mgr.cv.notify_all();
        }
    }
    return false;
}

#else // Linux / POSIX

void reap_finished_linux_workers(delay_timer_manager& mgr) noexcept {
    std::vector<std::thread> to_join;
    {
        std::lock_guard<std::mutex> lock(mgr.mutex);
        const auto self_id = std::this_thread::get_id();
        std::vector<linux_worker_slot> remaining;
        remaining.reserve(mgr.workers.size());
        for (auto& slot : mgr.workers) {
            if (slot.done && slot.done->load(std::memory_order_acquire) &&
                slot.worker.joinable() && slot.worker.get_id() != self_id) {
                to_join.push_back(std::move(slot.worker));
            } else if (slot.worker.joinable()) {
                remaining.push_back(std::move(slot));
            }
        }
        mgr.workers = std::move(remaining);
    }
    for (auto& t : to_join) {
        if (t.joinable()) {
            t.join();
        }
    }
}

void shutdown_delay_timers() noexcept {
    if (!delay_manager_initialized().load(std::memory_order_acquire)) {
        return;
    }
    auto& mgr = get_delay_manager();
    const auto self_id = std::this_thread::get_id();
    for (;;) {
        std::vector<linux_worker_slot> batch;
        {
            std::lock_guard<std::mutex> lock(mgr.mutex);
            mgr.shutting_down = true;
            mgr.cv.notify_all();
            batch.swap(mgr.workers);
        }
        if (batch.empty()) {
            break;
        }
        bool joined_any = false;
        std::size_t kept_count = 0u;
        for (std::size_t i = 0u; i < batch.size(); ++i) {
            auto& slot = batch[i];
            if (slot.worker.joinable() && slot.worker.get_id() != self_id) {
                slot.worker.join();
                joined_any = true;
            } else if (slot.worker.joinable()) {
                if (kept_count != i) {
                    batch[kept_count] = std::move(slot);
                }
                ++kept_count;
            }
        }
        batch.resize(kept_count);
        if (!batch.empty()) {
            std::lock_guard<std::mutex> lock(mgr.mutex);
            if (mgr.workers.empty()) {
                mgr.workers.swap(batch);
            } else {
                try {
                    for (auto& s : batch) {
                        mgr.workers.push_back(std::move(s));
                    }
                } catch (...) {
                }
            }
        }
        if (!joined_any) {
            break;
        }
    }
    std::lock_guard<std::mutex> lock(mgr.mutex);
    mgr.shutting_down = false;
}

bool schedule_delay_call(
    std::int32_t delay_ms,
    std::uint32_t,
    const edk::abi::mdata_inf* args,
    std::int32_t argc) noexcept {
    std::shared_ptr<delay_call_entry> entry;
    std::shared_ptr<std::atomic<bool>> done;
    try {
        entry = make_delay_entry(args, argc);
        done = std::make_shared<std::atomic<bool>>(false);
    } catch (...) {
        return false;
    }
    if (!entry) {
        return false;
    }

    auto& mgr = get_delay_manager();
    reap_finished_linux_workers(mgr);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(delay_ms);
    std::lock_guard<std::mutex> lock(mgr.mutex);
    if (mgr.shutting_down) {
        return false;
    }
    try {
        mgr.workers.reserve(mgr.workers.size() + 1u);
        std::thread worker([entry = std::move(entry), done, deadline]() mutable noexcept {
            auto& m = get_delay_manager();
            std::unique_ptr<delay_call_payload> payload;
            {
                std::unique_lock<std::mutex> lk(m.mutex);
                m.cv.wait_until(lk, deadline, [&]() noexcept { return m.shutting_down; });
                if (!m.shutting_down && entry && !entry->cancelled) {
                    payload = std::move(entry->payload);
                    ++m.in_flight;
                }
            }

            if (payload) {
                struct in_flight_guard {
                    delay_timer_manager& mgr_ref;
                    std::unique_ptr<delay_call_payload>& payload_ref;
                    bool prev_flag;
                    in_flight_guard(
                        delay_timer_manager& mr,
                        std::unique_ptr<delay_call_payload>& pr) noexcept
                        : mgr_ref(mr), payload_ref(pr), prev_flag(tls_in_delay_callback()) {
                        tls_in_delay_callback() = true;
                    }
                    ~in_flight_guard() noexcept {
                        tls_in_delay_callback() = prev_flag;
                        payload_ref.reset();
                        std::lock_guard<std::mutex> lk(mgr_ref.mutex);
                        --mgr_ref.in_flight;
                        if (mgr_ref.in_flight == 0u) {
                            mgr_ref.cv.notify_all();
                        }
                    }
                } fguard(m, payload);

                if (!payload->sub_args.empty()) {
                    (void)detail::call_function_impl(
                        payload->sub_args.data(),
                        static_cast<std::int32_t>(payload->sub_args.size()));
                }
            }

            entry.reset();
            done->store(true, std::memory_order_release);
        });
        mgr.workers.push_back(linux_worker_slot{std::move(done), std::move(worker)});
        return true;
    } catch (...) {
        return false;
    }
}

#endif // _WIN32 vs Linux

} // namespace

void execute_wait(std::int32_t wait_ms) noexcept {
    if (wait_ms <= 0) {
        return;
    }
    const auto deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    for (;;) {
        edk::host::notify(edk::abi::NotifySys::NrsDoEvents, 0u, 0u);

        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            break;
        }

#ifdef _WIN32
        const auto remaining_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
        const DWORD slice_ms = (remaining_ms <= 0)
            ? 1u
            : static_cast<DWORD>((std::min)(remaining_ms, decltype(remaining_ms){10}));

        const DWORD rc = ::MsgWaitForMultipleObjects(0u, nullptr, FALSE, slice_ms, QS_ALLINPUT);
        if (rc == WAIT_OBJECT_0) {
            edk::host::notify(edk::abi::NotifySys::NrsDoEvents, 0u, 0u);
            if (HIWORD(::GetQueueStatus(QS_ALLINPUT)) != 0u) {
                ::Sleep(1u);
            }
        }
#else
        const auto remaining = deadline - now;
        const auto slice = (remaining < std::chrono::milliseconds(10))
            ? remaining
            : std::chrono::milliseconds(10);
        std::this_thread::sleep_for(slice);
#endif
    }
}

void execute_delay_call_function(
    edk::abi::mdata_inf* result,
    std::int32_t argc,
    edk::abi::mdata_inf* args,
    std::uint32_t resolution_ms) noexcept {
    if (result) {
        *result = {};
    }
    if (!args || argc < 2) {
        return;
    }

    const std::int32_t delay_ms = args[0].m_int;
    if (delay_ms <= 0) {
        (void)detail::call_function_impl(args + 1, argc - 1);
        if (result) {
            result->m_bool = 1;
        }
        return;
    }

    const bool ok = schedule_delay_call(delay_ms, resolution_ms, args, argc);
    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
}

} // namespace edk_lib::spec
