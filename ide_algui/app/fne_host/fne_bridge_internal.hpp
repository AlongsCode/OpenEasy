#pragma once

#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../edk_fne_host.hpp"
#include "../../fne_bridge/fne_bridge_protocol.hpp"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace easycore_ide {

namespace fb = easycore_ide::fne_bridge;
namespace abi = edk::abi;

namespace fne_host_detail {

constexpr uint8_t kIdeFneHostBitness = 32;

std::wstring utf8_to_wide(std::string_view s);
std::string  wide_to_utf8(std::wstring_view w);
std::string  to_lower_hex(std::string s);
std::string  sha256_file(const std::string& path_utf8);

bool read_exact(HANDLE h, void* buf, size_t n);
bool write_exact(HANDLE h, const void* buf, size_t n);

bool read_lib_summary(fb::WireReader& rd, FneLibrarySummary& out, bool authorized);
bool read_live_units(fb::WireReader& rd, uint32_t& out_form_id, int32_t& out_w, int32_t& out_h,
                     std::vector<FneLiveUnit>& out_units);
void read_tab_child_ids_trailer(fb::WireReader& rd,
                                std::vector<core::FormUnitSnapshot>& out_units);
bool read_property_list(fb::WireReader& rd, std::vector<FnePropertyItem>& out);

// 只读解析 PE 头判断 .fne 位宽（32 / 64 / 0 未知），零代码执行
uint8_t      detect_pe_bitness(const std::string& path_utf8);
std::wstring locate_bridge_exe_wide(uint8_t target_bitness);

} // namespace fne_host_detail

struct BridgedFormCache {
    uint32_t                  form_id = 0;
    std::string               title;
    int32_t                   width = 360;
    int32_t                   height = 236;
    bool                      is_demo = false;
    bool                      has_loaded_props = false;
    bool                      synced_valid = false;
    bool                      synced_show_grid = true;
    int32_t                   synced_grid_w = 8;
    int32_t                   synced_grid_h = 8;
    uint64_t                  content_revision = 1;
    uint64_t                  visual_revision = 1;
    eobjparse::sections::Form replay_form{};
    std::vector<FneLiveUnit>  units;
};

struct FneBridgeImpl {
    HANDLE   pipe = INVALID_HANDLE_VALUE;
    HANDLE   shm = nullptr;
    uint8_t* shm_base = nullptr;
    HANDLE   job = nullptr;
    HANDLE   child_proc = nullptr;
    DWORD    child_pid = 0;
    uint8_t  host_bitness = 0;
    uint32_t seq = 1;
    // A replacement host starts while the previous host still owns its pipe and mapping.
    inline static std::atomic<uint32_t> instance_seq{0};
    bool     sandboxed = false;
    bool     probe_only = false;
    bool     ui_isolated = false;
    bool     pipe_broken = false;
    DWORD    rpc_timeout_ms = 0;
    const std::atomic<bool>* cancel_flag = nullptr;
    std::atomic<bool> modal_rpc_active{false};
    uint32_t recovery_count = 0;
    uint64_t rev_seq = 1;
    uint32_t last_rendered_form_id = 0;
    uint64_t last_rendered_visual_rev = 0;
    bool     last_rendered_preview = false;
    bool     last_rendered_hide_nonvisual = false;
    bool     has_rendered_frame = false;

    std::string                                    core_path_utf8;
    std::wstring                                   staged_run_dir;
    std::wstring                                   staged_exe_path;
    std::unordered_map<uint32_t, BridgedFormCache> forms;

    ~FneBridgeImpl();

    // 有界看门狗包装：支持单库探测超时、强制取消与卡死进程强杀，避免坏 .fne 阻塞管道
    template<class F>
    bool timed_call(DWORD timeout_ms, F&& operation, std::string* error,
                    const char* timeout_msg = nullptr) {
        if (timeout_ms == 0 && !cancel_flag) return operation();
        HANDLE caller = ::OpenThread(THREAD_TERMINATE, FALSE, ::GetCurrentThreadId());
        HANDLE done = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!caller || !done) {
            if (caller) ::CloseHandle(caller);
            if (done) ::CloseHandle(done);
            if (error) *error = "无法监测沙盒请求超时";
            return false;
        }
        std::atomic<bool> expired{false};
        std::atomic<bool> cancelled{false};
        std::thread timer([&] {
            const DWORD slice = 50u;
            DWORD waited = 0;
            for (;;) {
                const DWORD wait_now = (timeout_ms > 0)
                    ? std::min<DWORD>(slice, timeout_ms > waited ? (timeout_ms - waited) : 0u)
                    : slice;
                if (::WaitForSingleObject(done, wait_now) != WAIT_TIMEOUT) return;
                waited += wait_now;
                const bool is_cancel = cancel_flag && cancel_flag->load(std::memory_order_acquire);
                const bool is_timeout = (timeout_ms > 0 && waited >= timeout_ms);
                if (!is_cancel && !is_timeout) continue;
                if (is_cancel) cancelled.store(true, std::memory_order_release);
                else expired.store(true, std::memory_order_release);
                if (child_proc) ::TerminateProcess(child_proc, is_cancel ? ERROR_CANCELLED : ERROR_TIMEOUT);
                while (::WaitForSingleObject(done, 10) == WAIT_TIMEOUT)
                    ::CancelSynchronousIo(caller);
                return;
            }
        });
        const bool ok = operation();
        ::SetEvent(done);
        timer.join();
        ::CloseHandle(done);
        ::CloseHandle(caller);
        if (cancelled.load(std::memory_order_acquire)) {
            pipe_broken = true;
            if (error) *error = "已取消支持库探测";
            return false;
        }
        if (expired.load(std::memory_order_acquire)) {
            pipe_broken = true;
            if (error) *error = timeout_msg ? timeout_msg : "沙盒探针请求超时，已终止并隔离该进程";
            return false;
        }
        return ok;
    }

    bool start_process(uint8_t target_bitness, std::string& out_error,
                       bool is_probe_only = false, DWORD timeout_ms = 0,
                       const std::atomic<bool>* cancel = nullptr);

    bool call_raw_unlocked(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                           fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                           std::string* out_err = nullptr);

    bool call_raw(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                  fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                  std::string* out_err = nullptr, DWORD override_timeout_ms = 0);

    // 跨进程模态对话框 RPC：子进程弹出 DialogBox/DoModal 时会同步向 owner_hwnd 发送
    // WM_ENABLE/WM_NCACTIVATE 等消息，必须在后台线程阻塞读管道、主线程禁用主窗并泵消息，
    // 否则与主线程同步 ReadFile 发生跨进程死锁。
    bool call_raw_modal(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                        HWND owner_hwnd,
                        fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                        std::string* out_err = nullptr);

    void shutdown(bool graceful);
};

} // namespace easycore_ide

#endif // _WIN32
