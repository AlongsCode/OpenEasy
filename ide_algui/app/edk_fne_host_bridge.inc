// Windows 支持库沙盒桥接客户端（NamedPipe RPC + 16MB 共享内存 BGRA32 帧缓冲，崩溃后自动重启重放）

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../fne_bridge/fne_bridge_protocol.hpp"
#include "edk/form_layout.hpp"
#include <edk/lib_package.hpp>
#include "platform/ec_platform.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <thread>
#include <unordered_map>

namespace easycore_ide {

namespace fb = easycore_ide::fne_bridge;
namespace abi = edk::abi;

namespace {

constexpr uint8_t kIdeFneHostBitness = 32;

std::wstring br_utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string br_wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

std::string br_to_lower_hex(std::string s) {
    for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
}

std::string br_sha256_file(const std::string& path_utf8) {
    char hex65[65]{};
    if (ec_sha256_file_hex(path_utf8.c_str(), hex65)) return br_to_lower_hex(std::string(hex65));
    return {};
}

bool br_read_exact(HANDLE h, void* buf, size_t n) {
    auto* p = static_cast<uint8_t*>(buf);
    size_t got = 0;
    while (got < n) {
        DWORD chunk = 0;
        if (!::ReadFile(h, p + got, static_cast<DWORD>(n - got), &chunk, nullptr) || chunk == 0)
            return false;
        got += chunk;
    }
    return true;
}

bool br_write_exact(HANDLE h, const void* buf, size_t n) {
    const auto* p = static_cast<const uint8_t*>(buf);
    size_t sent = 0;
    while (sent < n) {
        DWORD chunk = 0;
        if (!::WriteFile(h, p + sent, static_cast<DWORD>(n - sent), &chunk, nullptr) || chunk == 0)
            return false;
        sent += chunk;
    }
    return true;
}

bool br_read_lib_summary(fb::WireReader& rd, FneLibrarySummary& out, bool authorized) {
    out.file_name = rd.str();
    out.path_utf8 = rd.str();
    out.name = rd.str();
    out.guid = rd.str();
    out.explain = rd.str();
    out.major_ver = rd.i32();
    out.minor_ver = rd.i32();
    out.language = static_cast<abi::lang>(rd.u32());
    out.cmd_count = rd.i32();
    out.type_count = rd.i32();
    out.const_count = rd.i32();
    out.supports_cwnd_notify = rd.b();
    const uint32_t cat_n = rd.u32();
    out.categories.clear();
    out.categories.reserve(cat_n);
    for (uint32_t i = 0; i < cat_n && rd.ok(); ++i) out.categories.push_back(rd.str());
    const uint32_t wu_n = rd.u32();
    out.win_units.clear();
    out.win_units.reserve(wu_n);
    for (uint32_t i = 0; i < wu_n && rd.ok(); ++i) {
        FneUnitTypeInfo u;
        u.data_type = rd.u32();
        u.name = rd.str();
        u.english_name = rd.str();
        u.explain = rd.str();
        u.is_container = rd.b();
        u.is_window = rd.b();
        u.property_count = rd.i32();
        u.event_count = rd.i32();
        out.win_units.push_back(std::move(u));
    }
    if (!rd.ok()) return false;
    // 向后兼容扩展尾段：每组件 1 字节位标志（bit0=FunctionProvider，bit1=TabUnit）
    if (rd.remaining() >= wu_n) {
        for (uint32_t i = 0; i < wu_n; ++i) {
            const uint8_t fl = rd.u8();
            out.win_units[i].is_function_provider = (fl & 0x01u) != 0;
            out.win_units[i].is_tab_unit = (fl & 0x02u) != 0;
        }
    }
    out.os_mask = rd.remaining() >= 4 ? core::library_os_mask(rd.u32()) : 0u;
    if (rd.remaining() >= 8) {
        out.ext_os_mask = rd.u64();
    } else if (out.os_mask != 0u) {
        out.ext_os_mask = edk::platform::from_legacy_bits(out.os_mask);
    } else {
        out.ext_os_mask = 0ull;
    }
    out.win_unit_count = static_cast<int32_t>(out.win_units.size());
    out.loaded = true;
    out.is_com = false;
    out.binary_authorized = authorized;
    out.error.clear();
    return true;
}

bool br_read_live_units(fb::WireReader& rd, uint32_t& out_form_id, int32_t& out_w, int32_t& out_h,
                        std::vector<FneLiveUnit>& out_units) {
    out_form_id = rd.u32();
    out_w = rd.i32();
    out_h = rd.i32();
    const uint32_t n = rd.u32();
    std::vector<FneLiveUnit> parsed;
    parsed.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        FneLiveUnit u;
        u.id = rd.u32();
        u.parent_id = rd.u32();
        u.data_type = rd.u32();
        u.name = rd.str();
        u.type_name = rd.str();
        u.left = rd.i32();
        u.top = rd.i32();
        u.width = rd.i32();
        u.height = rd.i32();
        u.z_order = i;
        parsed.push_back(std::move(u));
    }
    if (!rd.ok()) return false;
    if (rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            parsed[i].z_order = rd.u32();
        }
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n)) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            parsed[i].design_visible = (rd.u8() != 0u);
        }
    }
    if (!rd.ok()) return false;
    out_units = std::move(parsed);
    return true;
}

// 只读解析 PE 头判断 .fne 位宽（32 / 64 / 0 未知），零代码执行
uint8_t br_detect_pe_bitness(const std::string& path_utf8) {
    if (path_utf8.empty()) return 0;
    const std::wstring wpath = br_utf8_to_wide(path_utf8);
    if (wpath.empty()) return 0;
    HANDLE h = ::CreateFileW(wpath.c_str(), GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    uint8_t dos[64]{};
    DWORD rd = 0;
    uint8_t result = 0;
    if (::ReadFile(h, dos, sizeof(dos), &rd, nullptr) && rd == sizeof(dos) &&
        dos[0] == 'M' && dos[1] == 'Z') {
        uint32_t pe_off = 0;
        std::memcpy(&pe_off, dos + 0x3C, sizeof(pe_off));
        if (pe_off >= 0x40u && pe_off < 16u * 1024u * 1024u) {
            LARGE_INTEGER pos{};
            pos.QuadPart = static_cast<LONGLONG>(pe_off);
            if (::SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) {
                uint8_t pe_hdr[6]{};
                if (::ReadFile(h, pe_hdr, sizeof(pe_hdr), &rd, nullptr) && rd == sizeof(pe_hdr) &&
                    pe_hdr[0] == 'P' && pe_hdr[1] == 'E' && pe_hdr[2] == 0 && pe_hdr[3] == 0) {
                    uint16_t machine = 0;
                    std::memcpy(&machine, pe_hdr + 4, sizeof(machine));
                    if (machine == IMAGE_FILE_MACHINE_AMD64) result = 64u;
                    else if (machine == IMAGE_FILE_MACHINE_I386) result = 32u;
                }
            }
        }
    }
    ::CloseHandle(h);
    return result;
}

std::wstring locate_bridge_exe_wide(uint8_t target_bitness) {
    namespace fs = std::filesystem;
    const bool is64 = (target_bitness == 64u);
    const wchar_t* exe_name = is64 ? L"easy_fne_host64.exe" : L"easy_fne_host32.exe";
    const wchar_t* env_name = is64 ? L"EASY_FNE_HOST64" : L"EASY_FNE_HOST32";
    const wchar_t* build_sub = is64 ? L"build-fne-host64" : L"build-fne-host32";
    const wchar_t* ide_sub = is64 ? L"build-x64" : L"build-x86";

    wchar_t exe_buf[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    const fs::path exe_dir = fs::path(exe_buf).parent_path();

    std::vector<fs::path> candidates;
    wchar_t env_buf[4096]{};
    const DWORD env_len = ::GetEnvironmentVariableW(env_name, env_buf, 4096);
    if (env_len > 0 && env_len < 4096) candidates.emplace_back(env_buf);
    candidates.push_back(exe_dir / exe_name);
    candidates.push_back(exe_dir.parent_path() / build_sub / exe_name);
    candidates.push_back(exe_dir.parent_path() / ide_sub / exe_name);
    candidates.push_back(exe_dir.parent_path() / exe_name);
    candidates.push_back(exe_dir.parent_path().parent_path() / L"ide_algui" / build_sub / exe_name);
    candidates.push_back(exe_dir.parent_path().parent_path() / L"ide_algui" / ide_sub / exe_name);

    std::error_code ec;
    for (const auto& c : candidates) {
        if (fs::is_regular_file(c, ec) && !ec) return c.wstring();
    }
    return {};
}

} // namespace

struct BridgedFormCache {
    uint32_t                       form_id = 0;
    std::string                    title;
    int32_t                        width = 360;
    int32_t                        height = 236;
    bool                           is_demo = false;
    bool                           has_loaded_props = false;
    bool                           synced_valid = false;
    bool                           synced_show_grid = true;
    int32_t                        synced_grid_w = 8;
    int32_t                        synced_grid_h = 8;
    uint64_t                       content_revision = 1;
    uint64_t                       visual_revision = 1;
    eobjparse::sections::Form      replay_form{};
    std::vector<FneLiveUnit>       units;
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

    std::string                                        core_path_utf8;
    std::wstring                                       staged_run_dir;
    std::wstring                                       staged_exe_path;
    std::unordered_map<uint32_t, BridgedFormCache>     forms;

    ~FneBridgeImpl() { shutdown(true); }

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
                       const std::atomic<bool>* cancel = nullptr) {
        shutdown(false);
        probe_only = is_probe_only;
        rpc_timeout_ms = timeout_ms;
        cancel_flag = cancel;
        ui_isolated = false;
        const uint8_t bits = (target_bitness == 64u) ? 64u : 32u;
        const std::wstring exe = locate_bridge_exe_wide(bits);
        if (exe.empty()) {
            out_error = "未找到 " + std::to_string(bits) + " 位沙盒宿主 easy_fne_host" +
                        std::to_string(bits) + ".exe";
            return false;
        }
        const DWORD pid = ::GetCurrentProcessId();
        const uint32_t inst = ++instance_seq;
        const std::wstring bits_w = (bits == 64u) ? L"64" : L"32";
        const std::wstring kind_w = is_probe_only ? L"probe" : L"host";
        const std::wstring pipe_name =
            L"\\\\.\\pipe\\easycore_fne_" + kind_w + bits_w + L"_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst);
        const std::wstring shm_name =
            L"Local\\easycore_fne_shm" + bits_w + L"_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst);

        shm = ::CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, fb::kShmMaxBytes, shm_name.c_str());
        if (!shm) {
            out_error = "创建共享内存帧缓冲失败";
            return false;
        }
        if (!is_probe_only) {
            shm_base = static_cast<uint8_t*>(::MapViewOfFile(shm, FILE_MAP_ALL_ACCESS, 0, 0, fb::kShmMaxBytes));
            if (!shm_base) {
                out_error = "映射共享内存帧缓冲失败";
                shutdown(false);
                return false;
            }
        }
        pipe = ::CreateNamedPipeW(
            pipe_name.c_str(), PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT,
            1, 262144, 262144, 5000, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            out_error = "创建 NamedPipe 失败";
            shutdown(false);
            return false;
        }

        // JobObject 沙盒限制：随宿主退出、512MB 单进程内存上限；
        // 探测沙盒严格禁止派生子进程（ACTIVE_PROCESS=1）及访问宿主剪贴板/桌面；
        // 交互设计宿主仅加载用户已授信支持库，放宽至有界上限（ACTIVE_PROCESS=8），
        // 以支持第三方支持库外部属性编辑器（如 ExuiAttributeEditor.exe）受控启动并在宿主退出时一并回收。
        sandboxed = false;
        job = ::CreateJobObjectW(nullptr, nullptr);
        if (job) {
            JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
            jeli.BasicLimitInformation.LimitFlags =
                JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                JOB_OBJECT_LIMIT_PROCESS_MEMORY;
            jeli.BasicLimitInformation.ActiveProcessLimit = is_probe_only ? 1u : 16u;
            jeli.ProcessMemoryLimit = static_cast<SIZE_T>(is_probe_only ? 512u : 1024u) * 1024u * 1024u;
            if (::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
                sandboxed = true;
            }
            if (is_probe_only) {
                JOBOBJECT_BASIC_UI_RESTRICTIONS jui{};
                jui.UIRestrictionsClass =
                    JOB_OBJECT_UILIMIT_READCLIPBOARD |
                    JOB_OBJECT_UILIMIT_WRITECLIPBOARD |
                    JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                    JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                    JOB_OBJECT_UILIMIT_DESKTOP |
                    JOB_OBJECT_UILIMIT_EXITWINDOWS |
                    JOB_OBJECT_UILIMIT_HANDLES;
                if (::SetInformationJobObject(job, JobObjectBasicUIRestrictions, &jui, sizeof(jui))) {
                    ui_isolated = true;
                }
            }
        }

        std::wstring launch_exe = exe;
        bool staged_exe_dir = false;
        if (!is_probe_only) {
            // 为交互式设计宿主准备独立临时运行目录（仅含宿主可执行文件硬链接/拷贝），
            // 使依赖 <宿主运行目录>\lib\<库名>\... 的第三方支持库插件（如 ExuiPlugin.dll ->
            // ExuiAttributeEditor.exe）可在任意支持库目录布局（libs/、libs/<pkg>/native/win32/、
            // 外置 lib/、工程目录）及只读安装目录下零污染解析伴生编辑器。
            wchar_t tmp_buf[MAX_PATH]{};
            const DWORD tmp_len = ::GetTempPathW(MAX_PATH, tmp_buf);
            if (tmp_len > 0 && tmp_len < MAX_PATH) {
                namespace fs = std::filesystem;
                const fs::path run_dir = fs::path(tmp_buf) /
                    (L"easy_fne_run_" + std::to_wstring(pid) + L"_" + std::to_wstring(inst));
                if (::CreateDirectoryW(run_dir.c_str(), nullptr) || ::GetLastError() == ERROR_ALREADY_EXISTS) {
                    const fs::path dst_exe = run_dir / fs::path(exe).filename();
                    if (::CreateHardLinkW(dst_exe.c_str(), exe.c_str(), nullptr) != FALSE ||
                        ::CopyFileW(exe.c_str(), dst_exe.c_str(), FALSE) != FALSE) {
                        staged_run_dir = run_dir.wstring();
                        staged_exe_path = dst_exe.wstring();
                        launch_exe = staged_exe_path;
                        staged_exe_dir = true;
                    } else {
                        ::RemoveDirectoryW(run_dir.c_str());
                    }
                }
            }
        }

        std::wstring cmd = L"\"" + launch_exe + L"\" --pipe \"" + pipe_name + L"\" --shm \"" + shm_name + L"\"";
        if (staged_exe_dir) {
            cmd += L" --staged-exe-dir";
        }
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        bool created = false;

        // 优先用降权 RestrictedToken（剥离管理员/高权限特权）+ CREATE_SUSPENDED 启动，
        // 在主线程恢复执行前挂入 JobObject，杜绝沙盒生效前的 TOCTOU 竞争窗口。
        HANDLE cur_tok = nullptr;
        HANDLE restricted_tok = nullptr;
        if (::OpenProcessToken(::GetCurrentProcess(),
                               TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY | TOKEN_QUERY, &cur_tok)) {
            if (::CreateRestrictedToken(cur_tok, DISABLE_MAX_PRIVILEGE, 0, nullptr, 0, nullptr, 0, nullptr,
                                        &restricted_tok)) {
                created = ::CreateProcessAsUserW(
                    restricted_tok, nullptr, cmd.data(), nullptr, nullptr, FALSE,
                    CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
                ::CloseHandle(restricted_tok);
            }
            ::CloseHandle(cur_tok);
        }
        if (!created) {
            created = ::CreateProcessW(
                nullptr, cmd.data(), nullptr, nullptr, FALSE,
                CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi) != FALSE;
        }
        if (!created) {
            out_error = "启动 " + std::to_string(bits) + " 位沙盒宿主失败 (err=" +
                        std::to_string(::GetLastError()) + ")";
            shutdown(false);
            return false;
        }
        if (job) {
            if (!::AssignProcessToJobObject(job, pi.hProcess)) {
                sandboxed = false;
            }
        }
        ::ResumeThread(pi.hThread);
        ::CloseHandle(pi.hThread);
        child_proc = pi.hProcess;
        child_pid = pi.dwProcessId;
        host_bitness = bits;

        DWORD connect_timeout = rpc_timeout_ms;
#ifdef EASY_FNE_METADATA_ONLY
        if (connect_timeout == 0) connect_timeout = 15000u;
#endif
        if (connect_timeout > 0 || cancel_flag) {
            if (!timed_call(connect_timeout, [&] {
                    return ::ConnectNamedPipe(pipe, nullptr) || ::GetLastError() == ERROR_PIPE_CONNECTED;
                }, &out_error, "等待隔离沙盒连入管道超时")) {
                if (out_error.empty()) out_error = "等待 " + std::to_string(bits) + " 位沙盒宿主连入管道失败";
                shutdown(false);
                return false;
            }
        } else {
            if (!::ConnectNamedPipe(pipe, nullptr) && ::GetLastError() != ERROR_PIPE_CONNECTED) {
                out_error = "等待 " + std::to_string(bits) + " 位沙盒设计宿主连入管道失败";
                shutdown(false);
                return false;
            }
        }
        pipe_broken = false;
        return true;
    }

    bool call_raw_unlocked(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                           fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                           std::string* out_err = nullptr) {
        pipe_broken = false;
        if (pipe == INVALID_HANDLE_VALUE) {
            pipe_broken = true;
            if (out_err) *out_err = "沙盒桥接管道未连接";
            return false;
        }
        fb::RpcRequestHeader hdr{fb::kRpcMagic, static_cast<uint32_t>(op), seq++, payload_bytes};
        if (!br_write_exact(pipe, &hdr, sizeof(hdr))) {
            pipe_broken = true;
            if (out_err) *out_err = "写入桥接请求失败（沙盒进程可能已退出）";
            return false;
        }
        if (payload_bytes > 0 && payload && !br_write_exact(pipe, payload, payload_bytes)) {
            pipe_broken = true;
            if (out_err) *out_err = "写入桥接负载失败";
            return false;
        }
        if (!br_read_exact(pipe, &rep_hdr, sizeof(rep_hdr)) || rep_hdr.magic != fb::kRpcMagic) {
            pipe_broken = true;
            if (out_err) *out_err = "读取桥接响应失败（沙盒进程可能已崩溃）";
            return false;
        }
        rep_payload.resize(rep_hdr.payload_bytes);
        if (rep_hdr.payload_bytes > 0 && !br_read_exact(pipe, rep_payload.data(), rep_hdr.payload_bytes)) {
            pipe_broken = true;
            if (out_err) *out_err = "读取桥接负载失败";
            return false;
        }
        if (rep_hdr.status != 0) {
            if (out_err) {
                out_err->assign(reinterpret_cast<const char*>(rep_payload.data()), rep_payload.size());
            }
            return false;
        }
        return true;
    }

    bool call_raw(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                  fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                  std::string* out_err = nullptr, DWORD override_timeout_ms = 0) {
        if (modal_rpc_active.load(std::memory_order_acquire)) {
            if (out_err) *out_err = "沙盒模态自定义对话框正在运行";
            return false;
        }
        DWORD eff_timeout = override_timeout_ms > 0 ? override_timeout_ms : rpc_timeout_ms;
#ifdef EASY_FNE_METADATA_ONLY
        if (eff_timeout == 0) eff_timeout = 15000u;
#endif
        if (eff_timeout > 0 || cancel_flag) {
            return timed_call(eff_timeout, [&] {
                return call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
            }, out_err);
        }
        return call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
    }

    // 跨进程模态对话框 RPC：子进程弹出 DialogBox/DoModal 时会同步向 owner_hwnd 发送
    // WM_ENABLE/WM_NCACTIVATE 等消息，必须在后台线程阻塞读管道、主线程禁用主窗并泵消息，
    // 否则与主线程同步 ReadFile 发生跨进程死锁。
    bool call_raw_modal(fb::RpcOp op, const void* payload, uint32_t payload_bytes,
                        HWND owner_hwnd,
                        fb::RpcReplyHeader& rep_hdr, std::vector<uint8_t>& rep_payload,
                        std::string* out_err = nullptr) {
        if (modal_rpc_active.exchange(true, std::memory_order_acq_rel)) {
            if (out_err) *out_err = "已有模态自定义对话框正在运行";
            return false;
        }
        const bool valid_owner = (owner_hwnd && ::IsWindow(owner_hwnd));
        if (valid_owner && ::GetCapture() == owner_hwnd) {
            ::ReleaseCapture();
        }
        const bool was_enabled = valid_owner && (::IsWindowEnabled(owner_hwnd) != FALSE);
        if (was_enabled) {
            ::EnableWindow(owner_hwnd, FALSE);
        }

        HANDLE done_evt = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        bool ok = false;
        std::thread worker([&]() {
            ok = call_raw_unlocked(op, payload, payload_bytes, rep_hdr, rep_payload, out_err);
            if (done_evt) ::SetEvent(done_evt);
        });

        if (done_evt) {
            for (;;) {
                const DWORD wait_res = ::MsgWaitForMultipleObjects(1, &done_evt, FALSE, INFINITE, QS_ALLINPUT);
                if (wait_res == WAIT_OBJECT_0) break;
                if (wait_res == WAIT_OBJECT_0 + 1) {
                    MSG msg{};
                    while (::PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                        if (msg.message == WM_QUIT) {
                            ::PostQuitMessage(static_cast<int>(msg.wParam));
                            break;
                        }
                        if (msg.message == WM_TIMER) {
                            continue;
                        }
                        ::TranslateMessage(&msg);
                        ::DispatchMessageW(&msg);
                    }
                } else {
                    break;
                }
            }
        }
        worker.join();
        if (done_evt) ::CloseHandle(done_evt);
        modal_rpc_active.store(false, std::memory_order_release);

        if (valid_owner && ::IsWindow(owner_hwnd)) {
            if (was_enabled) ::EnableWindow(owner_hwnd, TRUE);
            ::SetActiveWindow(owner_hwnd);
            ::SetForegroundWindow(owner_hwnd);
        }
        return ok;
    }

    void shutdown(bool graceful) {
        if (pipe != INVALID_HANDLE_VALUE) {
            if (graceful && !pipe_broken) {
                fb::RpcReplyHeader rh{};
                std::vector<uint8_t> rp;
                const auto* prev_cancel = cancel_flag;
                cancel_flag = nullptr;
                call_raw(fb::RpcOp::Shutdown, nullptr, 0, rh, rp, nullptr, probe_only ? 500u : 0u);
                cancel_flag = prev_cancel;
            }
            ::DisconnectNamedPipe(pipe);
            ::CloseHandle(pipe);
            pipe = INVALID_HANDLE_VALUE;
        }
        if (child_proc) {
            if (::WaitForSingleObject(child_proc, graceful ? (probe_only ? 300 : 800) : 100) != WAIT_OBJECT_0) {
                ::TerminateProcess(child_proc, 1);
            }
            ::CloseHandle(child_proc);
            child_proc = nullptr;
        }
        child_pid = 0;
        host_bitness = 0;
        if (job) {
            ::CloseHandle(job);
            job = nullptr;
        }
        if (shm_base) {
            ::UnmapViewOfFile(shm_base);
            shm_base = nullptr;
        }
        if (shm) {
            ::CloseHandle(shm);
            shm = nullptr;
        }
        if (!staged_run_dir.empty()) {
            // 仅对直接子项调用 RemoveDirectoryW 解除目录联接，绝不递归遍历联接目标目录
            const std::wstring lib_dir = staged_run_dir + L"\\lib";
            WIN32_FIND_DATAW fd{};
            HANDLE hfind = ::FindFirstFileW((lib_dir + L"\\*").c_str(), &fd);
            if (hfind != INVALID_HANDLE_VALUE) {
                do {
                    if (std::wcscmp(fd.cFileName, L".") == 0 || std::wcscmp(fd.cFileName, L"..") == 0) continue;
                    const std::wstring child = lib_dir + L"\\" + fd.cFileName;
                    if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                        ::RemoveDirectoryW(child.c_str());
                    } else {
                        ::DeleteFileW(child.c_str());
                    }
                } while (::FindNextFileW(hfind, &fd));
                ::FindClose(hfind);
            }
            ::RemoveDirectoryW(lib_dir.c_str());
            if (!staged_exe_path.empty()) {
                ::DeleteFileW(staged_exe_path.c_str());
            }
            ::RemoveDirectoryW(staged_run_dir.c_str());
            staged_run_dir.clear();
            staged_exe_path.clear();
        }
    }
};

EdkFneHost::EdkFneHost() : bridge_(std::make_unique<FneBridgeImpl>()) {}
EdkFneHost::~EdkFneHost() {
    destroy_all_forms();
    if (bridge_) bridge_->shutdown(true);
}

bool EdkFneHost::is_bridged() const noexcept { return true; }
uint32_t EdkFneHost::bridge_pid() const noexcept { return bridge_ ? bridge_->child_pid : 0u; }
uint8_t EdkFneHost::bridge_bitness() const noexcept { return bridge_ ? bridge_->host_bitness : 0u; }
bool EdkFneHost::bridge_sandboxed() const noexcept { return bridge_ && bridge_->sandboxed; }
uint32_t EdkFneHost::crash_recovery_count() const noexcept { return bridge_ ? bridge_->recovery_count : 0u; }
const edk::abi::lib_info* EdkFneHost::core_lib_info() const noexcept { return nullptr; }

std::string EdkFneHost::core_stem() const {
    if (!core_.file_name.empty()) {
        const std::string stem = core::normalize_core_aware_lib_stem(core_.file_name);
        if (!stem.empty()) return stem;
    }
    return core::kCanonicalCoreLibStem;
}

bool EdkFneHost::is_property_kind_editable(edk::abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Bool:
        case abi::PropertyKind::Int:
        case abi::PropertyKind::Double:
        case abi::PropertyKind::DateTime:
        case abi::PropertyKind::PickInt:
        case abi::PropertyKind::PickSpecInt:
        case abi::PropertyKind::PickText:
        case abi::PropertyKind::EditPickText:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::Color:
        case abi::PropertyKind::ColorTrans:
        case abi::PropertyKind::FileName:
        case abi::PropertyKind::ColorBack:
            return true;
        default:
            return abi::IsUnitTextProperty(kind);
    }
}

bool EdkFneHost::is_property_kind_blob_editable(edk::abi::PropertyKind kind) noexcept {
    switch (kind) {
        case abi::PropertyKind::Pic:
        case abi::PropertyKind::Icon:
        case abi::PropertyKind::Cursor:
        case abi::PropertyKind::Music:
        case abi::PropertyKind::Font:
        case abi::PropertyKind::ImageList:
            return true;
        default:
            return false;
    }
}

bool EdkFneHost::is_win32_fne(const std::string& path_utf8) {
    return br_detect_pe_bitness(path_utf8) == kIdeFneHostBitness;
}

bool EdkFneHost::init_default_libraries(std::string& out_error) {
    namespace fs = std::filesystem;
    wchar_t exe_buf[MAX_PATH]{};
    ::GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    const fs::path exe_dir = fs::path(exe_buf).parent_path();

    std::error_code ec;
    const bool is_portable =
        (fs::exists(exe_dir / L"portable", ec) && !ec) ||
        (exe_dir.has_parent_path() && fs::exists(exe_dir.parent_path() / L"portable", ec) && !ec);

    std::vector<fs::path> candidates;
    auto push_env_dir = [&](const wchar_t* name, bool append_libs) {
        wchar_t env_buf[4096]{};
        const DWORD env_len = ::GetEnvironmentVariableW(name, env_buf, 4096);
        if (env_len > 0 && env_len < 4096) {
            fs::path p(std::wstring(env_buf, env_len));
            if (append_libs) p /= L"libs";
            candidates.push_back(std::move(p));
        }
    };
    if (is_portable) {
        candidates.push_back(exe_dir / L"libs");
        candidates.push_back(exe_dir / L"lib" / L"win32");
    } else {
        push_env_dir(L"OPENEASY_LIB_DIR", false);
        push_env_dir(L"EASY_LIB_DIR", false);
        if (!preferred_lib_dir_utf8_.empty()) {
            candidates.emplace_back(br_utf8_to_wide(preferred_lib_dir_utf8_));
        }
        candidates.push_back(exe_dir / L"libs");
        push_env_dir(L"OPENEASY_HOME", true);
        push_env_dir(L"EASYCORE_HOME", true);
        candidates.push_back(exe_dir / L"lib" / L"win32");
    }

    fs::path spec;
    if (!is_portable) {
        wchar_t core_env[4096]{};
        const DWORD clen = ::GetEnvironmentVariableW(L"EASYCORE_CORE_LIB", core_env, 4096);
        if (clen >= std::size(core_env)) {
            out_error = "EASYCORE_CORE_LIB 路径过长。";
            return false;
        }
        spec = clen ? std::wstring(core_env, clen) : br_utf8_to_wide(preferred_core_lib_utf8_);
    }
    if (!spec.empty()) {
        // Explicit directories may relocate ERT, but cannot select a different runtime.
        const auto name = spec.filename().wstring();
        if (_wcsicmp(name.c_str(), L"ert.fne") != 0 && _wcsicmp(name.c_str(), L"ert") != 0) {
            out_error = "IDE 只接受 ert.fne。请检查 EASYCORE_CORE_LIB 或支持库设置。";
            return false;
        }
        if (spec.has_parent_path()) candidates = {spec.parent_path()};
    }
    for (const auto& dir : candidates) {
        const fs::path file = edk::pkg::find_fne_in_root(dir, "ert.fne", "win32");
        if (file.empty() || !fs::is_regular_file(file, ec)) continue;
        if (!load_core_library(br_wide_to_utf8(file.wstring()), out_error)) return false;
        fs::path scan_dir = dir;
        if (!edk::pkg::is_package_libs_root(scan_dir)) {
            const fs::path file_dir = file.parent_path();
            const fs::path parent_native = file_dir.parent_path();
            if (!parent_native.empty() &&
                edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(parent_native.filename()),
                                        edk::pkg::kNativeDirName)) {
                const fs::path pkg_libs = edk::pkg::install_root_from_lib_dir(file_dir) / L"libs";
                scan_dir = edk::pkg::is_package_libs_root(pkg_libs) ? pkg_libs : file_dir;
            } else {
                scan_dir = file_dir;
            }
        }
        scan_library_directory(br_wide_to_utf8(scan_dir.wstring()));
        return true;
    }
    const fs::path expected_hint =
        edk::pkg::iequals_ascii(edk::pkg::path_to_utf8(candidates.front().filename()), edk::pkg::kLibsDirName)
            ? (candidates.front() / L"ert" / L"native" / L"win32" / L"ert.fne")
            : (candidates.front() / L"ert.fne");
    out_error = "未找到 x86 ERT 运行时。请检查 " + br_wide_to_utf8(expected_hint.wstring());
    return false;
}

bool EdkFneHost::load_core_library(const std::string& core_path_utf8, std::string& out_error) {
    if (!is_win32_fne(core_path_utf8)) {
        out_error = "Windows IDE 元数据需要 x86 核心支持库：" + core_path_utf8;
        return false;
    }
    if (!bridge_) bridge_ = std::make_unique<FneBridgeImpl>();
    if (bridge_->pipe == INVALID_HANDLE_VALUE || bridge_->host_bitness != kIdeFneHostBitness) {
        if (!bridge_->start_process(kIdeFneHostBitness, out_error)) return false;
    }
    fb::WireWriter w;
    w.str(core_path_utf8);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadCore, w.data(), w.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    FneLibrarySummary loaded{};
    if (!br_read_lib_summary(rd, loaded, true)) {
        out_error = "解码核心支持库桥接元数据失败";
        return false;
    }
    const auto stem = core::normalize_core_aware_lib_stem(core_path_utf8);
    if (!edk::runtime::matches(stem, loaded.guid)) {
        out_error = "核心库文件名与实际 GUID 不匹配：" + core_path_utf8 + " (" + loaded.guid + ")";
        bridge_.reset();
        core_ = {};
        return false;
    }
    loaded.sha256 = br_sha256_file(core_path_utf8);
    loaded.bitness = kIdeFneHostBitness;
    loaded.loaded_slot = 0u;
    core_ = std::move(loaded);
    bridge_->core_path_utf8 = core_path_utf8;
    return true;
}

void EdkFneHost::scan_library_directory(const std::string& dir_utf8) {
    namespace fs = std::filesystem;
    scanned_.clear();
    if (core_.loaded) {
        scanned_.push_back(core_);
    }
    const fs::path root(br_utf8_to_wide(dir_utf8));
    std::error_code ec;
    if (fs::is_directory(root, ec) && !ec) {
        lib_dir_utf8_ = dir_utf8;
        const auto discovered = core::discover_directory_libraries(
            dir_utf8,
            /*from_project_dir=*/false,
            /*skip_core=*/true,
            /*include_com=*/true,
            /*include_posix_exts=*/false,
            {},
            [](const std::string& p) { return EdkFneHost::is_win32_fne(p); },
            /*package_arch_subdir=*/"win32");

        for (const auto& f : discovered) {
            if (f.is_com) {
                FneLibrarySummary s;
                s.file_name = f.file_name;
                s.path_utf8 = f.path_utf8;
                s.name = br_wide_to_utf8(fs::path(br_utf8_to_wide(f.file_name)).stem().wstring());
                s.explain = "COM 包装支持库（仅列表登记，不加载本地 DLL）";
                s.is_com = true;
                s.loaded = false;
                s.binary_authorized = false;
                s.from_project_dir = false;
                scanned_.push_back(std::move(s));
                continue;
            }
            bool matched_active = false;
            for (auto& kv : active_extra_) {
                if (core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
                    kv.second.from_project_dir = false;
                    scanned_.push_back(kv.second);
                    matched_active = true;
                    break;
                }
            }
            if (matched_active) continue;
            FneLibrarySummary s;
            s.file_name = f.file_name;
            s.path_utf8 = f.path_utf8;
            s.bitness = kIdeFneHostBitness;
            s.loaded = false;
            s.binary_authorized = false;
            s.from_project_dir = false;
            scanned_.push_back(std::move(s));
        }
    }
    refresh_project_library_entries();
}

void EdkFneHost::refresh_project_library_entries() {
    scanned_.erase(
        std::remove_if(scanned_.begin(), scanned_.end(),
                       [](const FneLibrarySummary& s) { return s.from_project_dir; }),
        scanned_.end());

    std::unordered_set<std::string> lib_stems;
    for (const auto& s : scanned_) {
        if (s.from_project_dir || s.is_com) continue;
        const std::string stem = core::normalize_core_aware_lib_stem(s.file_name);
        if (!stem.empty()) lib_stems.insert(stem);
    }

    const auto proj_files = project_lib_dir_utf8_.empty()
        ? std::vector<core::DiscoveredLibFile>{}
        : core::discover_project_fallback_libraries(
              project_lib_dir_utf8_,
              lib_dir_utf8_,
              lib_stems,
              [](const std::string& p) { return EdkFneHost::is_win32_fne(p); },
              /*include_posix_exts=*/false);

    // 若已激活的工程目录回退槽位被新的 lib/ 同名库覆盖，或其磁盘文件已不再属于当前工程回退集合，立即卸载该槽位
    std::vector<uint16_t> stale_proj_slots;
    for (const auto& kv : active_extra_) {
        if (!kv.second.from_project_dir) continue;
        const std::string stem = core::normalize_core_aware_lib_stem(kv.second.file_name);
        bool still_valid = !stem.empty() && lib_stems.find(stem) == lib_stems.end();
        if (still_valid) {
            still_valid = std::any_of(proj_files.begin(), proj_files.end(),
                                      [&](const core::DiscoveredLibFile& f) {
                                          return core::are_same_fs_path(kv.second.path_utf8, f.path_utf8);
                                      });
        }
        if (!still_valid) stale_proj_slots.push_back(kv.first);
    }
    for (uint16_t slot : stale_proj_slots) {
        unload_library_slot(slot);
    }

    for (const auto& f : proj_files) {
        bool matched_active = false;
        for (auto& kv : active_extra_) {
            if (core::are_same_fs_path(kv.second.path_utf8, f.path_utf8)) {
                kv.second.from_project_dir = true;
                scanned_.push_back(kv.second);
                matched_active = true;
                break;
            }
        }
        if (matched_active) continue;
        FneLibrarySummary s;
        s.file_name = f.file_name;
        s.path_utf8 = f.path_utf8;
        s.bitness = kIdeFneHostBitness;
        s.loaded = false;
        s.binary_authorized = false;
        s.from_project_dir = true;
        scanned_.push_back(std::move(s));
    }
}

void EdkFneHost::set_project_library_directory(const std::string& project_dir_utf8) {
    const bool dir_changed = !core::are_same_directory_path(project_lib_dir_utf8_, project_dir_utf8);
    if (dir_changed) {
        std::vector<uint16_t> proj_slots;
        for (const auto& kv : active_extra_) {
            if (kv.second.from_project_dir) proj_slots.push_back(kv.first);
        }
        for (uint16_t slot : proj_slots) {
            unload_library_slot(slot);
        }
    }
    project_lib_dir_utf8_ = project_dir_utf8;
    refresh_project_library_entries();
}

void EdkFneHost::probe_files_isolated(
    const std::vector<FneProbeRequest>& requests,
    const std::function<void(size_t index, FneProbeOutcome&& outcome)>& on_result,
    const std::atomic<bool>* cancel_flag,
    uint32_t per_lib_timeout_ms) {
    if (requests.empty()) return;
    const DWORD timeout_ms = (per_lib_timeout_ms == 0u) ? 5000u : static_cast<DWORD>(per_lib_timeout_ms);

    // 独立的一次性探针沙盒（按位宽各最多 1 个），完全独立于主 IDE 与活跃设计器 bridge_。
    // 批处理完毕析构自动销毁进程与 JobObject，不留任何句柄或文件锁。
    FneBridgeImpl probe32;
    FneBridgeImpl probe64;

    for (size_t i = 0; i < requests.size(); ++i) {
        if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) break;
        const auto& req = requests[i];
        FneProbeOutcome out{};
        if (req.path_utf8.empty()) {
            out.error = "支持库路径为空";
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        const std::string actual_sha = br_sha256_file(req.path_utf8);
        if (actual_sha.empty()) {
            out.error = "无法读取支持库文件或计算 SHA-256 指纹";
            if (on_result) on_result(i, std::move(out));
            continue;
        }
        if (!req.expected_sha256.empty()) {
            const std::string expected = br_to_lower_hex(req.expected_sha256);
            if (expected.empty() || actual_sha != expected) {
                out.error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
                if (on_result) on_result(i, std::move(out));
                continue;
            }
        }

        const uint8_t bits = br_detect_pe_bitness(req.path_utf8);
        if (bits != 32u && bits != 64u) {
            out.error = "非有效 PE 支持库文件（无法识别 x86/x64 位宽）：" + req.file_name;
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        FneBridgeImpl& worker = (bits == 64u) ? probe64 : probe32;
        if (worker.pipe == INVALID_HANDLE_VALUE || worker.pipe_broken) {
            std::string start_err;
            if (!worker.start_process(bits, start_err, /*is_probe_only=*/true, timeout_ms, cancel_flag)) {
                out.error = start_err;
                if (on_result) on_result(i, std::move(out));
                continue;
            }
        }

        fb::WireWriter w;
        w.str(req.file_name);
        w.str(req.path_utf8);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        std::string rpc_err;
        if (!worker.call_raw(fb::RpcOp::ProbeLibrary, w.data(), w.size(), rh, rp, &rpc_err)) {
            if (worker.pipe_broken) {
                // 该 .fne 导致探针崩溃或超时：立即销毁损坏探针，下一轮自动拉起全新探针继续扫描其余库
                worker.shutdown(false);
                if (cancel_flag && cancel_flag->load(std::memory_order_acquire)) break;
                if (rpc_err.empty()) {
                    rpc_err = "独立探测沙盒读取该库时异常退出，已自动隔离并回收探针";
                }
            }
            out.error = std::move(rpc_err);
            if (on_result) on_result(i, std::move(out));
            continue;
        }

        fb::WireReader rd(rp.data(), rp.size());
        FneLibrarySummary probed{};
        if (!br_read_lib_summary(rd, probed, !req.expected_sha256.empty())) {
            out.error = "解码支持库元数据失败";
            if (on_result) on_result(i, std::move(out));
            continue;
        }
        probed.sha256 = actual_sha;
        probed.bitness = bits;
        probed.loaded_slot = 0xFFFFu;
        out.ok = true;
        out.summary = std::move(probed);
        if (on_result) on_result(i, std::move(out));
    }
}

bool EdkFneHost::probe_authorized_library(size_t scanned_index, const std::string& authorized_sha256,
                                          std::string& out_error) {
    if (scanned_index >= scanned_.size()) {
        out_error = "支持库索引越界";
        return false;
    }
    auto& entry = scanned_[scanned_index];
    if (entry.is_com) {
        out_error = "COM 包装支持库不执行原生 .fne 探测";
        return false;
    }
    const std::string expected = br_to_lower_hex(authorized_sha256);
    if (expected.empty()) {
        out_error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
        return false;
    }

    FneProbeRequest req;
    req.file_name = entry.file_name;
    req.path_utf8 = entry.path_utf8;
    req.expected_sha256 = expected;

    FneProbeOutcome res{};
    probe_files_isolated(
        {std::move(req)},
        [&](size_t, FneProbeOutcome&& o) { res = std::move(o); },
        nullptr,
        5000u);

    if (!res.ok) {
        out_error = res.error.empty() ? "独立沙盒探测支持库失败" : res.error;
        entry.error = out_error;
        return false;
    }
    const bool from_proj = entry.from_project_dir;
    res.summary.loaded_slot = entry.loaded_slot;
    res.summary.from_project_dir = from_proj;
    entry = std::move(res.summary);
    return true;
}

bool EdkFneHost::load_authorized_library_slot(size_t scanned_index, uint16_t slot,
                                              const std::string& authorized_sha256,
                                              std::string& out_error) {
    if (slot == 0u) {
        out_error = "槽位 0 固定保留给核心运行时 (" + core_stem() + ")";
        return false;
    }
    if (scanned_index >= scanned_.size()) {
        out_error = "支持库索引越界";
        return false;
    }
    auto& entry = scanned_[scanned_index];
    const bool from_proj = entry.from_project_dir;
    if (entry.loaded_slot == 0u || core::is_core_lib_stem(entry.file_name) || core::is_core_lib_guid(entry.guid)) {
        out_error = "核心运行时不能作为扩展支持库重复加载";
        return false;
    }
    if (entry.is_com) {
        out_error = "COM 包装支持库暂不支持在原生槽位常驻加载";
        return false;
    }
    if (from_proj) {
        const std::string entry_stem = core::normalize_core_aware_lib_stem(entry.file_name);
        for (const auto& s : scanned_) {
            if (s.from_project_dir || s.is_com) continue;
            if (!entry_stem.empty() && core::normalize_core_aware_lib_stem(s.file_name) == entry_stem) {
                out_error = "本地 lib/ 已存在同名支持库，禁止从工程目录覆盖加载：" + entry.file_name;
                return false;
            }
        }
    }
    const std::string expected = br_to_lower_hex(authorized_sha256);
    const std::string actual = br_sha256_file(entry.path_utf8);
    if (expected.empty() || actual.empty() || actual != expected) {
        out_error = "二进制 SHA-256 校验未通过，拒绝加载未授权 .fne";
        return false;
    }
    if (!is_win32_fne(entry.path_utf8)) {
        out_error = "Windows IDE 读取元数据需要 x86 版支持库：" + entry.file_name;
        entry.error = out_error;
        return false;
    }
    if (!bridge_) bridge_ = std::make_unique<FneBridgeImpl>();
    if (bridge_->pipe == INVALID_HANDLE_VALUE && !bridge_->start_process(kIdeFneHostBitness, out_error)) return false;
    fb::WireWriter w;
    w.u32(static_cast<uint32_t>(slot));
    w.str(entry.file_name);
    w.str(entry.path_utf8);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), rh, rp, &out_error)) {
        if (bridge_->pipe_broken) {
            std::string rec_err;
            const bool recovered = recover_bridge_after_crash(rec_err);
            out_error = recovered
                ? "独立沙盒载入该库时异常退出，已自动隔离并恢复沙盒"
                : ("独立沙盒载入崩溃且恢复失败: " + rec_err);
        }
        entry.error = out_error;
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    FneLibrarySummary loaded{};
    if (!br_read_lib_summary(rd, loaded, true)) {
        out_error = "解码第三方支持库元数据失败";
        entry.error = out_error;
        return false;
    }
    if (core::is_core_lib_guid(loaded.guid)) {
        unload_library_slot(slot);
        out_error = "扩展支持库返回了核心运行时标识：" + entry.file_name;
        entry.error = out_error;
        return false;
    }
    if (from_proj && !loaded.guid.empty() && !eobjparse::library_identity::shared_guid(loaded.guid)) {
        const std::string loaded_guid_low = br_to_lower_hex(loaded.guid);
        for (const auto& s : scanned_) {
            if (s.from_project_dir || s.guid.empty()) continue;
            if (br_to_lower_hex(s.guid) == loaded_guid_low) {
                unload_library_slot(slot);
                out_error = "工程目录支持库与本地 lib/ 已有支持库 GUID 冲突，已禁止覆盖：" + entry.file_name;
                entry.error = out_error;
                return false;
            }
        }
    }
    loaded.sha256 = actual;
    loaded.bitness = kIdeFneHostBitness;
    loaded.loaded_slot = slot;
    loaded.from_project_dir = from_proj;
    for (auto& s : scanned_) {
        if (s.loaded_slot == slot) s.loaded_slot = 0xFFFFu;
    }
    entry = loaded;
    active_extra_[slot] = std::move(loaded);
    return true;
}

bool EdkFneHost::unload_library_slot(uint16_t slot) {
    if (slot == 0u) return false;
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(slot));
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::UnloadLibrarySlot, w.data(), w.size(), rh, rp, nullptr);
    }
    const uint32_t dt_hi = static_cast<uint32_t>(slot) + 1u;
    for (size_t i = live_units_.size(); i-- > 1; ) {
        if ((live_units_[i].data_type >> 16) == dt_hi) {
            live_units_.erase(live_units_.begin() + static_cast<ptrdiff_t>(i));
        }
    }
    active_extra_.erase(slot);
    for (auto& s : scanned_) {
        if (s.loaded_slot == slot) s.loaded_slot = 0xFFFFu;
    }
    return true;
}

void EdkFneHost::unload_all_extra_libraries() {
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    for (uint16_t s : slots) unload_library_slot(s);
}

std::vector<std::pair<uint16_t, FneLibrarySummary>> EdkFneHost::active_libraries() const {
    std::vector<std::pair<uint16_t, FneLibrarySummary>> out;
    if (core_.loaded) out.emplace_back(static_cast<uint16_t>(0u), core_);
    for (const auto& kv : active_extra_) out.emplace_back(kv.first, kv.second);
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return out;
}

size_t EdkFneHost::find_scanned_index(std::string_view file_or_stem, std::string_view guid) const {
    const std::string target_guid = br_to_lower_hex(std::string(guid));
    const std::string target_stem = core::normalize_core_aware_lib_stem(file_or_stem);
    using edk::runtime::CoreKind;
    const auto expected = edk::runtime::from_guid(target_guid);
    const auto named = edk::runtime::from_stem(target_stem);
    if (named != CoreKind::Unknown || expected != CoreKind::Unknown) {
        if (!target_guid.empty() && !target_stem.empty() && named != expected)
            return static_cast<size_t>(-1);
        const auto kind = expected != CoreKind::Unknown ? expected : named;
        for (size_t i = 0; i < scanned_.size(); ++i) {
            const auto& candidate = scanned_[i];
            if (candidate.loaded_slot == 0u && edk::runtime::from_guid(candidate.guid) == kind) return i;
        }
        return static_cast<size_t>(-1);
    }
    const bool allow_guid = !target_guid.empty() && !eobjparse::library_identity::shared_guid(target_guid);
    auto search_pass = [&](bool want_project_dir) -> size_t {
        if (allow_guid) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (!s.guid.empty() && br_to_lower_hex(s.guid) == target_guid) return i;
            }
        }
        if (!target_stem.empty()) {
            for (size_t i = 0; i < scanned_.size(); ++i) {
                const auto& s = scanned_[i];
                if (s.from_project_dir != want_project_dir) continue;
                if (want_project_dir && (core::is_core_lib_stem(s.file_name) || core::is_core_lib_guid(s.guid))) continue;
                if (core::normalize_core_aware_lib_stem(s.file_name) == target_stem) return i;
            }
        }
        return static_cast<size_t>(-1);
    };
    // 优先级：IDE lib/ 永远高于当前工程目录回退（GUID 与短名均先检索 lib/）
    if (const size_t hit = search_pass(false); hit != static_cast<size_t>(-1)) return hit;
    return search_pass(true);
}

bool EdkFneHost::populate_library_metadata(uint16_t slot, core::SdkMetadataIndex& sdk_meta,
                                           eobjparse::text::Charset project_charset) {
    if (!bridge_ || bridge_->pipe == INVALID_HANDLE_VALUE) return false;
    if (slot == 0u && !core_.loaded) return false;
    if (slot != 0u && active_extra_.find(slot) == active_extra_.end()) return false;

    fb::WireWriter w;
    w.u32(static_cast<uint32_t>(slot));
    w.u32(project_charset == eobjparse::text::Charset::Utf8 ? 1u : 0u);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportSdkMeta, w.data(), w.size(), rh, rp, nullptr)) return false;

    fb::WireReader rd(rp.data(), rp.size());
    // 0. Library header info
    core::SdkLibraryInfo lib_info{};
    lib_info.slot = slot;
    if (slot == 0u) {
        lib_info.file_stem = core_stem();
        lib_info.file_path = core_.path_utf8;
    } else if (auto it = active_extra_.find(slot); it != active_extra_.end()) {
        lib_info.file_stem = core::normalize_core_aware_lib_stem(it->second.file_name);
        lib_info.file_path = it->second.path_utf8;
    }
    lib_info.name = rd.str();
    lib_info.guid = rd.str();
    lib_info.explain = rd.str();
    lib_info.major_ver = rd.i32();
    lib_info.minor_ver = rd.i32();
    lib_info.state = rd.u32();
    lib_info.language = rd.i32();
    lib_info.req_sys_major = rd.i32();
    lib_info.req_sys_minor = rd.i32();
    lib_info.author = rd.str();
    lib_info.zip_code = rd.str();
    lib_info.address = rd.str();
    lib_info.phone = rd.str();
    lib_info.qq_fax = rd.str();
    lib_info.email = rd.str();
    lib_info.homepage = rd.str();
    lib_info.other = rd.str();
    const uint32_t cat_n = rd.u32();
    lib_info.categories.reserve(cat_n);
    for (uint32_t i = 0; i < cat_n && rd.ok(); ++i) lib_info.categories.push_back(rd.str());

    // 1. Commands
    const uint32_t cmd_n = rd.u32();
    std::vector<core::SdkCommandMeta> cmds;
    cmds.reserve(cmd_n);
    for (uint32_t i = 0; i < cmd_n && rd.ok(); ++i) {
        core::SdkCommandMeta m;
        m.library_slot = slot;
        m.command_id = rd.u32();
        m.state = rd.u16();
        m.syntax_key = rd.u16();
        m.return_type = rd.u32();
        m.arg_count = rd.i32();
        m.category = static_cast<int16_t>(rd.i32());
        m.user_level = static_cast<int16_t>(rd.i32());
        m.hidden = rd.b();
        m.name = rd.str();
        m.english = rd.str();
        m.explain = rd.str();
        const uint32_t an = rd.u32();
        m.args.reserve(an);
        for (uint32_t j = 0; j < an && rd.ok(); ++j) {
            core::SdkArgMeta am;
            am.type = rd.u32();
            am.state = rd.u32();
            am.name = rd.str();
            am.explain = rd.str();
            am.default_token = rd.blob();
            m.args.push_back(std::move(am));
        }
        cmds.push_back(std::move(m));
    }

    // 2. Types + Properties/Elements + Events + Methods
    const uint32_t type_n = rd.u32();
    std::vector<core::SdkTypeMeta> types;
    types.reserve(type_n);
    for (uint32_t i = 0; i < type_n && rd.ok(); ++i) {
        core::SdkTypeMeta tm;
        tm.library_slot = slot;
        tm.type_id = rd.u32();
        tm.state = rd.u32();
        tm.is_enum = rd.b();
        tm.is_window_unit = rd.b();
        tm.hidden = rd.b();
        tm.name = rd.str();
        tm.english = rd.str();
        tm.explain = rd.str();
        const uint32_t pn = rd.u32();
        tm.properties.reserve(pn);
        for (uint32_t j = 0; j < pn && rd.ok(); ++j) {
            core::SdkPropertyMeta pm;
            pm.owner_type = tm.type_id;
            pm.member_id = rd.u32();
            pm.value_type = rd.u32();
            pm.prop_state = rd.u16();
            pm.prop_kind = static_cast<int16_t>(rd.i32());
            pm.is_element = rd.b();
            pm.element_state = rd.u32();
            pm.default_value = rd.i32();
            pm.default_text = rd.str();
            pm.array_spec = rd.str();
            const uint32_t pk_n = rd.u32();
            pm.pick_options.reserve(pk_n);
            for (uint32_t k = 0; k < pk_n && rd.ok(); ++k) pm.pick_options.push_back(rd.str());
            pm.name = rd.str();
            pm.english = rd.str();
            pm.explain = rd.str();
            tm.properties.push_back(std::move(pm));
        }
        const uint32_t ev_n = rd.u32();
        tm.events.reserve(ev_n);
        for (uint32_t j = 0; j < ev_n && rd.ok(); ++j) {
            core::SdkEventMeta em;
            em.state = rd.u32();
            em.return_type = rd.u32();
            em.name = rd.str();
            em.explain = rd.str();
            if (edk::runtime::is_universal_unit(tm.state)) em.decode_universal_description();
            const uint32_t ean = rd.u32();
            em.args.reserve(ean);
            for (uint32_t k = 0; k < ean && rd.ok(); ++k) {
                core::SdkEventArgMeta ea;
                ea.type = rd.u32();
                ea.by_ref = rd.b();
                ea.name = rd.str();
                ea.explain = rd.str();
                em.args.push_back(std::move(ea));
            }
            tm.events.push_back(std::move(em));
        }
        const uint32_t mn = rd.u32();
        tm.method_cmd_ids.reserve(mn);
        for (uint32_t j = 0; j < mn && rd.ok(); ++j) tm.method_cmd_ids.push_back(rd.u32());
        types.push_back(std::move(tm));
    }

    // 3. Constants
    const uint32_t const_n = rd.u32();
    std::vector<core::SdkConstMeta> consts;
    consts.reserve(const_n);
    for (uint32_t i = 0; i < const_n && rd.ok(); ++i) {
        core::SdkConstMeta cm;
        cm.library_slot = slot;
        cm.encoded_id = rd.u32();
        cm.const_type = static_cast<int16_t>(rd.i32());
        const uint32_t lo = rd.u32();
        const uint32_t hi = rd.u32();
        const uint64_t db_bits = static_cast<uint64_t>(lo) | (static_cast<uint64_t>(hi) << 32u);
        std::memcpy(&cm.num_value, &db_bits, sizeof(cm.num_value));
        cm.text_value = rd.str();
        cm.name = rd.str();
        cm.english = rd.str();
        cm.explain = rd.str();
        consts.push_back(std::move(cm));
    }
    // 4. Extension Attribute Schemas (optional trailing block for backward compatibility)
    std::vector<core::SdkAttrSchemaMeta> attr_schemas;
    if (rd.ok() && rd.remaining() >= 4u) {
        const uint32_t attr_n = rd.u32();
        if (rd.ok() && attr_n <= 512u) {
            attr_schemas.reserve(attr_n);
            for (uint32_t i = 0; i < attr_n && rd.ok(); ++i) {
                core::SdkAttrSchemaMeta sm;
                sm.library_slot = slot;
                sm.name = rd.str();
                sm.alias = rd.str();
                sm.group = rd.str();
                sm.doc = rd.str();
                sm.default_value = rd.str();
                sm.enum_options = rd.str();
                sm.namespace_name = rd.str();
                sm.target_mask = rd.u32();
                sm.value_kind = rd.u8();
                sm.origin = rd.u8();
                sm.flags = rd.u16();
                if (!sm.name.empty()) attr_schemas.push_back(std::move(sm));
            }
        }
    }
    // 5. Extended Target Platform Support Table (optional trailing block for backward compatibility)
    std::optional<edk::platform::TableSnapshot> platform_table;
    if (rd.ok() && rd.remaining() >= 1u) {
        const uint8_t present = rd.u8();
        if (rd.ok() && present == 1u && rd.remaining() >= 32u) {
            edk::platform::TableSnapshot pt;
            pt.lib_os = rd.u64();
            pt.default_cmd_os = rd.u64();
            pt.default_type_os = rd.u64();
            pt.table_flags = rd.u32();
            const uint32_t ov_n = rd.u32();
            if (rd.ok() && ov_n <= edk::platform::kMaxPlatformOverrides) {
                pt.overrides.reserve(ov_n);
                for (uint32_t i = 0; i < ov_n && rd.ok(); ++i) {
                    edk::platform::platform_override ov{};
                    ov.kind = rd.u32();
                    ov.index = rd.u32();
                    ov.mode = rd.u32();
                    ov.reserved = 0u;
                    ov.os_mask = rd.u64();
                    pt.overrides.push_back(ov);
                }
                if (rd.ok()) platform_table = std::move(pt);
            }
        }
    }
    // 6. Extension Attribute Schema Hook Metadata (optional trailing block for backward compatibility)
    if (rd.ok() && rd.remaining() >= 4u) {
        const uint32_t hook_n = rd.u32();
        if (rd.ok() && hook_n == attr_schemas.size() &&
            rd.remaining() >= static_cast<size_t>(hook_n) * 8u) {
            for (uint32_t i = 0; i < hook_n && rd.ok(); ++i) {
                attr_schemas[i].hook_cmd_slot = rd.i32();
                attr_schemas[i].hook_flags = rd.u32();
            }
        }
    }
    if (!rd.ok()) return false;
    sdk_meta.replace_library_metadata(slot, std::move(cmds), std::move(types), std::move(consts),
                                      std::move(lib_info), std::move(attr_schemas), std::move(platform_table));
    return true;
}

bool EdkFneHost::populate_sdk_metadata(core::SdkMetadataIndex& sdk_meta,
                                       eobjparse::text::Charset project_charset) {
    bool any = populate_library_metadata(0u, sdk_meta, project_charset);
    sdk_meta.clear_extra_libraries();
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    std::sort(slots.begin(), slots.end());
    for (uint16_t slot : slots) {
        any |= populate_library_metadata(slot, sdk_meta, project_charset);
    }
    return any;
}

uint32_t EdkFneHost::find_unit_type_by_name(const char* name_utf8) const {
    if (!name_utf8) return 0;
    for (const auto& u : core_.win_units) {
        if (u.name == name_utf8) return u.data_type;
    }
    std::vector<uint16_t> slots;
    slots.reserve(active_extra_.size());
    for (const auto& kv : active_extra_) slots.push_back(kv.first);
    std::sort(slots.begin(), slots.end());
    for (uint16_t s : slots) {
        const auto& lib = active_extra_.at(s);
        for (const auto& u : lib.win_units) {
            if (u.name == name_utf8) return u.data_type;
        }
    }
    return 0;
}

const FneUnitTypeInfo* EdkFneHost::find_unit_type_info(uint32_t data_type) const noexcept {
    for (const auto& u : core_.win_units) {
        if (u.data_type == data_type) return &u;
    }
    for (const auto& kv : active_extra_) {
        for (const auto& u : kv.second.win_units) {
            if (u.data_type == data_type) return &u;
        }
    }
    return nullptr;
}

bool EdkFneHost::is_unit_type_container(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_container && !info->is_window;
}

bool EdkFneHost::is_unit_type_function_provider(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_function_provider;
}

bool EdkFneHost::is_unit_type_tab(uint32_t data_type) const noexcept {
    const auto* info = find_unit_type_info(data_type);
    return info && info->is_tab_unit;
}

bool EdkFneHost::create_demo_form(alg_native_handle /*host_handle*/, int32_t w, int32_t h,
                                  const std::string& title_utf8, std::string& out_error) {
    if (!core_.loaded || !bridge_) {
        out_error = "核心库未就绪";
        return false;
    }
    const uint32_t fid = 0x52010001u;
    fb::WireWriter wr;
    wr.u32(fid);
    wr.i32(w);
    wr.i32(h);
    wr.str(title_utf8);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::CreateDemoForm, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码示例窗体单元失败";
        return false;
    }
    BridgedFormCache cache{};
    cache.form_id = rfid;
    cache.title = title_utf8;
    cache.width = rw;
    cache.height = rh_v;
    cache.is_demo = true;
    cache.has_loaded_props = false;
    cache.synced_valid = true;
    cache.synced_show_grid = show_grid_;
    cache.synced_grid_w = grid_w_;
    cache.synced_grid_h = grid_h_;
    const uint64_t rev = ++bridge_->rev_seq;
    cache.content_revision = rev;
    cache.visual_revision = rev;
    cache.units = units;
    bridge_->forms[rfid] = std::move(cache);
    form_id_ = rfid;
    live_units_ = std::move(units);
    return true;
}

bool EdkFneHost::load_form_from_project(alg_native_handle /*host_handle*/,
                                        const eobjparse::sections::Form& form,
                                        std::string& out_error) {
    if (!core_.loaded || !bridge_) {
        out_error = "核心库未就绪";
        return false;
    }
    const uint32_t fid = form.id ? form.id : 0x52010001u;
    fb::WireWriter wr;
    wr.u32(fid);
    wr.str(form.name);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    wr.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        wr.u32(u.id);
        wr.u32(u.parent);
        wr.u32(u.dataType);
        wr.str(u.name);
        wr.i32(u.left);
        wr.i32(u.top);
        wr.i32(u.width);
        wr.i32(u.height);
        wr.blob(u.properties.data(), u.properties.size());
        wr.str(u.tag);
        wr.b(edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Visible));
        wr.b(edk::form::HasUnitFlag(u.flags, edk::form::UnitFlag::Disabled));
        wr.blob(u.cursorData.data(), u.cursorData.size());
    }
    std::vector<std::string> top_menus;
    for (const auto& m : form.menus) {
        if (m.level == 0 && !m.caption.empty() && m.caption != "-") {
            top_menus.push_back(m.caption);
        }
    }
    wr.u32(static_cast<uint32_t>(top_menus.size()));
    for (const auto& mt : top_menus) wr.str(mt);
    // 尾段附加各组件 childIds（含选择夹 0 分页分隔符，向后兼容旧版宿主）
    wr.u32(static_cast<uint32_t>(form.units.size()));
    for (const auto& u : form.units) {
        wr.u32(static_cast<uint32_t>(u.childIds.size()));
        for (uint32_t cid : u.childIds) wr.u32(cid);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::LoadForm, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码工程设计窗体失败";
        return false;
    }
    BridgedFormCache cache{};
    cache.form_id = rfid;
    cache.title = form.name;
    cache.width = rw;
    cache.height = rh_v;
    cache.is_demo = false;
    cache.has_loaded_props = (!form.units.empty() && !form.units.front().properties.empty());
    cache.synced_valid = true;
    cache.synced_show_grid = show_grid_;
    cache.synced_grid_w = grid_w_;
    cache.synced_grid_h = grid_h_;
    const uint64_t rev = ++bridge_->rev_seq;
    cache.content_revision = rev;
    cache.visual_revision = rev;
    cache.replay_form = form;
    cache.units = units;
    bridge_->forms[rfid] = std::move(cache);
    form_id_ = rfid;
    live_units_ = std::move(units);
    return true;
}

bool EdkFneHost::set_active_form(uint32_t form_id) {
    if (!bridge_) return false;
    auto it = bridge_->forms.find(form_id);
    if (it == bridge_->forms.end()) return false;
    form_id_ = form_id;
    live_units_ = it->second.units;
    return true;
}

bool EdkFneHost::has_form(uint32_t form_id) const {
    return bridge_ && bridge_->forms.find(form_id) != bridge_->forms.end();
}

void EdkFneHost::set_grid_options(bool show_grid, int32_t grid_w, int32_t grid_h) {
    show_grid_ = show_grid;
    grid_w_ = std::clamp(grid_w, 2, 64);
    grid_h_ = std::clamp(grid_h, 2, 64);
}

bool EdkFneHost::set_form_menus(const std::vector<eobjparse::sections::FormMenu>& menus) {
    if (!bridge_ || !core_.loaded || live_units_.empty()) return false;
    std::vector<std::string> top_menus;
    for (const auto& m : menus) {
        if (m.level == 0 && !m.caption.empty() && m.caption != "-") {
            top_menus.push_back(m.caption);
        }
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(top_menus.size()));
    for (const auto& mt : top_menus) wr.str(mt);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetFormMenus, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (br_read_live_units(rd, rfid, rw, rh_v, units)) {
        live_units_ = units;
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.units = std::move(units);
            it->second.replay_form.menus = menus;
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return true;
}

void EdkFneHost::sync_form_bounds(alg_native_handle /*host_handle*/, int32_t w, int32_t h,
                                  const std::string& title_utf8) {
    if (!bridge_ || bridge_->pipe == INVALID_HANDLE_VALUE || live_units_.empty()) return;
    const int32_t eff_w = std::max<int32_t>(120, w);
    const int32_t eff_h = std::max<int32_t>(100, h);
    bool size_same = false;
    bool grid_same = false;
    bool title_same = false;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        size_same = (it->second.width == eff_w && it->second.height == eff_h);
        grid_same = (it->second.synced_show_grid == show_grid_ &&
                     it->second.synced_grid_w == grid_w_ &&
                     it->second.synced_grid_h == grid_h_);
        title_same = (title_utf8.empty() || it->second.has_loaded_props || it->second.title == title_utf8);
        if (it->second.synced_valid && size_same && grid_same && title_same) {
            return;
        }
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.i32(eff_w);
    wr.i32(eff_h);
    wr.str(title_utf8);
    wr.b(show_grid_);
    wr.i32(grid_w_);
    wr.i32(grid_h_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::SyncForm, wr.data(), wr.size(), rh, rp, nullptr)) {
        bool synced_units = false;
        if (!rp.empty()) {
            fb::WireReader rd(rp.data(), rp.size());
            uint32_t rfid = 0;
            int32_t rw = 0, rh_v = 0;
            std::vector<FneLiveUnit> units;
            if (br_read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
                live_units_ = units;
                if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                    it->second.width = eff_w;
                    it->second.height = eff_h;
                    if (!title_utf8.empty()) it->second.title = title_utf8;
                    it->second.synced_valid = true;
                    it->second.synced_show_grid = show_grid_;
                    it->second.synced_grid_w = grid_w_;
                    it->second.synced_grid_h = grid_h_;
                    if (!size_same || !grid_same || !title_same) {
                        const uint64_t rev = ++bridge_->rev_seq;
                        it->second.visual_revision = rev;
                        if (!size_same || !title_same) it->second.content_revision = rev;
                    }
                    it->second.units = std::move(units);
                }
                synced_units = true;
            }
        }
        if (!synced_units) {
            live_units_.front().width = eff_w;
            live_units_.front().height = eff_h;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = eff_w;
                it->second.height = eff_h;
                if (!title_utf8.empty()) it->second.title = title_utf8;
                it->second.synced_valid = true;
                it->second.synced_show_grid = show_grid_;
                it->second.synced_grid_w = grid_w_;
                it->second.synced_grid_h = grid_h_;
                if (!size_same || !grid_same || !title_same) {
                    const uint64_t rev = ++bridge_->rev_seq;
                    it->second.visual_revision = rev;
                    if (!size_same || !title_same) it->second.content_revision = rev;
                }
                if (!it->second.units.empty()) {
                    it->second.units.front().width = eff_w;
                    it->second.units.front().height = eff_h;
                }
            }
        }
    }
}

bool EdkFneHost::add_unit_by_type(uint32_t data_type, int32_t x, int32_t y, int32_t w, int32_t h,
                                  std::string& out_error, uint32_t parent_id) {
    if (!bridge_ || live_units_.empty()) {
        out_error = "尚未创建设计窗体";
        return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(data_type);
    wr.i32(x);
    wr.i32(y);
    wr.i32(w);
    wr.i32(h);
    wr.u32(parent_id);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::AddUnit, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码新增组件列表失败";
        return false;
    }
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::add_unit_with_data(uint32_t data_type, const std::string& preferred_name,
                                    int32_t x, int32_t y, int32_t w, int32_t h,
                                    const std::vector<uint8_t>& prop_blob,
                                    std::string& out_error, uint32_t parent_id,
                                    const UnitBaseProps* base_props) {
    if (!bridge_ || live_units_.empty()) {
        out_error = "尚未创建设计窗体";
        return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(data_type);
    wr.str(preferred_name);
    wr.i32(x);
    wr.i32(y);
    wr.i32(w);
    wr.i32(h);
    wr.blob(prop_blob.empty() ? nullptr : prop_blob.data(), prop_blob.size());
    wr.u32(parent_id);
    if (base_props) {
        wr.b(true);
        wr.str(base_props->tag);
        wr.b(base_props->visible);
        wr.b(base_props->disabled);
        wr.blob(base_props->cursor_data.empty() ? nullptr : base_props->cursor_data.data(),
                base_props->cursor_data.size());
        wr.i32(base_props->tab_page);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::AddUnitWithData, wr.data(), wr.size(), rh, rp, &out_error)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) {
        out_error = "解码克隆组件列表失败";
        return false;
    }
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::remove_unit(size_t unit_index) {
    if (!bridge_ || unit_index == 0 || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::RemoveUnit, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

size_t EdkFneHost::remove_units_batch(const std::vector<uint32_t>& unit_ids) {
    if (!bridge_ || unit_ids.empty() || live_units_.size() <= 1u) return 0u;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_ids.size()));
    for (uint32_t uid : unit_ids) wr.u32(uid);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::RemoveUnitsBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        const uint32_t removed = rd.u32();
        uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (rd.ok() && br_read_live_units(rd, rfid, rw, rh_v, units)) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.units = std::move(units);
                if (removed > 0u) {
                    const uint64_t rev = ++bridge_->rev_seq;
                    it->second.content_revision = rev;
                    it->second.visual_revision = rev;
                }
            }
            return static_cast<size_t>(removed);
        }
    }
    // 兼容旧版宿主二进制的回退路径
    size_t deleted = 0u;
    for (auto it = unit_ids.rbegin(); it != unit_ids.rend(); ++it) {
        size_t found_idx = 0u;
        for (size_t k = 1u; k < live_units_.size(); ++k) {
            if (live_units_[k].id == *it) { found_idx = k; break; }
        }
        if (found_idx > 0u && remove_unit(found_idx)) ++deleted;
    }
    return deleted;
}

bool EdkFneHost::move_unit(size_t unit_index, int32_t left, int32_t top, int32_t width, int32_t height) {
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(left);
    wr.i32(top);
    wr.i32(width);
    wr.i32(height);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::MoveUnit, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::move_units_batch(const std::vector<UnitMoveSpec>& moves) {
    if (!bridge_ || moves.empty() || live_units_.empty()) return false;
    if (moves.size() == 1u) {
        const auto& m = moves.front();
        return move_unit(m.unit_index, m.left, m.top, m.width, m.height);
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(moves.size()));
    for (const auto& m : moves) {
        wr.u32(static_cast<uint32_t>(m.unit_index));
        wr.i32(m.left);
        wr.i32(m.top);
        wr.i32(m.width);
        wr.i32(m.height);
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::MoveUnitsBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (br_read_live_units(rd, rfid, rw, rh_v, units)) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.units = std::move(units);
                const uint64_t rev = ++bridge_->rev_seq;
                it->second.content_revision = rev;
                it->second.visual_revision = rev;
            }
            return true;
        }
    }
    bool any = false;
    for (const auto& m : moves) {
        if (move_unit(m.unit_index, m.left, m.top, m.width, m.height)) any = true;
    }
    return any;
}

bool EdkFneHost::set_units_zorder(const std::vector<size_t>& unit_indices, bool bring_to_front) {
    if (!bridge_ || unit_indices.empty() || live_units_.size() <= 1u) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.b(bring_to_front);
    wr.u32(static_cast<uint32_t>(unit_indices.size()));
    for (size_t idx : unit_indices) {
        wr.u32(static_cast<uint32_t>(idx));
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetUnitsZOrder, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    uint32_t rfid = 0; int32_t rw = 0, rh_v = 0;
    std::vector<FneLiveUnit> units;
    if (!br_read_live_units(rd, rfid, rw, rh_v, units)) return false;
    live_units_ = units;
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.units = std::move(units);
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

static void br_read_tab_child_ids_trailer(fb::WireReader& rd,
                                          std::vector<core::FormUnitSnapshot>& out_units) {
    if (!rd.ok() || rd.remaining() < 4u) return;
    const uint32_t tab_cnt = rd.u32();
    if (!rd.ok() || tab_cnt > out_units.size()) return;
    for (uint32_t t = 0; t < tab_cnt && rd.ok(); ++t) {
        const uint32_t uidx = rd.u32();
        const uint32_t ccnt = rd.u32();
        if (!rd.ok() || ccnt > 65536u) break;
        std::vector<uint32_t> cids;
        cids.reserve(ccnt);
        for (uint32_t k = 0; k < ccnt && rd.ok(); ++k) {
            cids.push_back(rd.u32());
        }
        if (rd.ok() && uidx < out_units.size()) {
            out_units[uidx].has_tab_child_ids = true;
            out_units[uidx].child_ids = std::move(cids);
        }
    }
}

bool EdkFneHost::export_form_snapshot(std::vector<core::FormUnitSnapshot>& out_units) const {
    out_units.clear();
    if (!bridge_ || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportSnapshot, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const uint32_t n = rd.u32();
    out_units.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        core::FormUnitSnapshot s;
        s.id = rd.u32();
        s.data_type = rd.u32();
        s.parent_id = rd.u32();
        s.name = rd.str();
        s.left = rd.i32();
        s.top = rd.i32();
        s.width = rd.i32();
        s.height = rd.i32();
        s.properties = rd.blob();
        s.tag = rd.str();
        s.visible = rd.b();
        s.disabled = rd.b();
        s.cursor_data = rd.blob();
        out_units.push_back(std::move(s));
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            out_units[i].z_order = rd.u32();
        }
        br_read_tab_child_ids_trailer(rd, out_units);
    }
    return rd.ok() && !out_units.empty();
}

bool EdkFneHost::export_dsl_snapshot(
    std::vector<core::FormUnitSnapshot>& out_units,
    std::vector<std::vector<std::pair<std::string, std::string>>>& out_props) const {
    out_units.clear();
    out_props.clear();
    if (!bridge_ || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ExportDslSnapshot, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const uint32_t n = rd.u32();
    out_units.reserve(n);
    out_props.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        core::FormUnitSnapshot s;
        s.id = rd.u32();
        s.data_type = rd.u32();
        s.parent_id = rd.u32();
        s.name = rd.str();
        s.left = rd.i32();
        s.top = rd.i32();
        s.width = rd.i32();
        s.height = rd.i32();
        s.tag = rd.str();
        s.visible = rd.b();
        s.disabled = rd.b();
        const uint32_t pcnt = rd.u32();
        std::vector<std::pair<std::string, std::string>> plist;
        plist.reserve(pcnt);
        for (uint32_t k = 0; k < pcnt && rd.ok(); ++k) {
            std::string pk = rd.str();
            std::string pv = rd.str();
            plist.emplace_back(std::move(pk), std::move(pv));
        }
        out_units.push_back(std::move(s));
        out_props.push_back(std::move(plist));
    }
    if (rd.ok() && rd.remaining() >= static_cast<size_t>(n) * 4u) {
        for (uint32_t i = 0; i < n && rd.ok(); ++i) {
            out_units[i].z_order = rd.u32();
        }
        br_read_tab_child_ids_trailer(rd, out_units);
    }
    return rd.ok() && !out_units.empty();
}

static bool br_read_property_list(fb::WireReader& rd, std::vector<FnePropertyItem>& out) {
    out.clear();
    const uint32_t n = rd.u32();
    if (!rd.ok()) return false;
    out.reserve(n);
    for (uint32_t i = 0; i < n && rd.ok(); ++i) {
        FnePropertyItem it{};
        it.index = rd.i32();
        it.kind = static_cast<abi::PropertyKind>(static_cast<int16_t>(rd.u16()));
        it.state = rd.u16();
        it.name = rd.str();
        it.description = rd.str();
        it.value_utf8 = rd.str();
        it.color_argb = rd.u32();
        const uint32_t ch_n = rd.u32();
        it.choices.reserve(ch_n);
        for (uint32_t k = 0; k < ch_n && rd.ok(); ++k) it.choices.push_back(rd.str());
        const uint32_t cv_n = rd.u32();
        it.choice_values.reserve(cv_n);
        for (uint32_t k = 0; k < cv_n && rd.ok(); ++k) it.choice_values.push_back(rd.i32());
        it.is_customize = rd.b();
        it.is_readonly = rd.b();
        it.extra_utf8 = rd.str();
        out.push_back(std::move(it));
    }
    return rd.ok();
}

bool EdkFneHost::read_unit_properties(size_t unit_index, std::vector<FnePropertyItem>& out) const {
    out.clear();
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ReadProperties, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    return br_read_property_list(rd, out);
}

bool EdkFneHost::read_units_properties_batch(const std::vector<size_t>& unit_indices,
                                             std::vector<std::vector<FnePropertyItem>>& out) const {
    out.clear();
    if (!bridge_ || live_units_.empty() || unit_indices.empty()) return false;
    for (size_t uidx : unit_indices) {
        if (uidx >= live_units_.size()) return false;
    }
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_indices.size()));
    for (size_t uidx : unit_indices) {
        wr.u32(static_cast<uint32_t>(uidx));
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (bridge_->call_raw(fb::RpcOp::ReadPropertiesBatch, wr.data(), wr.size(), rh, rp, nullptr)) {
        fb::WireReader rd(rp.data(), rp.size());
        const uint32_t n = rd.u32();
        if (rd.ok() && n == unit_indices.size()) {
            out.resize(n);
            bool all_ok = true;
            for (uint32_t i = 0; i < n; ++i) {
                if (!br_read_property_list(rd, out[i])) {
                    all_ok = false;
                    break;
                }
            }
            if (all_ok) return true;
        }
        out.clear();
    }
    // Fallback for older host binaries without ReadPropertiesBatch
    out.resize(unit_indices.size());
    for (size_t i = 0; i < unit_indices.size(); ++i) {
        if (!read_unit_properties(unit_indices[i], out[i])) {
            out.clear();
            return false;
        }
    }
    return true;
}

bool EdkFneHost::set_unit_property(size_t unit_index, int32_t prop_index,
                                   const std::string& value_utf8, uint32_t color_argb,
                                   std::string* out_tip_utf8,
                                   bool* out_recreated) {
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.str(value_utf8);
    wr.u32(color_argb);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetProperty, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const bool recreated = rd.b();
    const std::string tip = rd.str();
    if (!rd.ok()) return false;
    if (out_recreated) *out_recreated = recreated;
    if (out_tip_utf8) *out_tip_utf8 = tip;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (br_read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
                it->second.synced_valid = false;
                const uint64_t rev = ++bridge_->rev_seq;
                it->second.content_revision = rev;
                it->second.visual_revision = rev;
            }
            return true;
        }
    }
    // 宿主公共属性写回成功后同步本地缓存（-1=名称, 0=左边, 1=顶边, 2=宽度, 3=高度）
    if (prop_index < 8) {
        auto& lu = live_units_[unit_index];
        if (prop_index == -1) {
            std::string trimmed = value_utf8;
            while (!trimmed.empty() && (trimmed.front() == ' ' || trimmed.front() == '\t')) trimmed.erase(trimmed.begin());
            while (!trimmed.empty() && (trimmed.back() == ' ' || trimmed.back() == '\t')) trimmed.pop_back();
            if (!trimmed.empty()) lu.name = trimmed;
        } else if (prop_index >= 0 && prop_index <= 3) {
            char* ep = nullptr;
            const long v = std::strtol(value_utf8.c_str(), &ep, 10);
            if (ep && ep != value_utf8.c_str()) {
                if (prop_index == 0) lu.left = static_cast<int32_t>(v);
                else if (prop_index == 1) lu.top = static_cast<int32_t>(v);
                else if (prop_index == 2) lu.width = std::max<int32_t>(unit_index == 0 ? 120 : 4, static_cast<int32_t>(v));
                else if (prop_index == 3) lu.height = std::max<int32_t>(unit_index == 0 ? 100 : 4, static_cast<int32_t>(v));
            }
        }
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end() &&
            unit_index < it->second.units.size()) {
            it->second.units[unit_index] = lu;
            if (unit_index == 0) {
                it->second.width = lu.width;
                it->second.height = lu.height;
            }
        }
    }
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.synced_valid = false;
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::set_unit_property_blob(size_t unit_index, int32_t prop_index,
                                        const std::vector<uint8_t>& blob,
                                        std::string* out_tip_utf8,
                                        bool* out_recreated) {
    if (out_tip_utf8) out_tip_utf8->clear();
    if (out_recreated) *out_recreated = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.blob(blob.data(), blob.size());
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::SetPropertyBlob, wr.data(), wr.size(), rh, rp, nullptr)) return false;
    fb::WireReader rd(rp.data(), rp.size());
    const bool recreated = rd.b();
    const std::string tip = rd.str();
    if (!rd.ok()) return false;
    if (out_recreated) *out_recreated = recreated;
    if (out_tip_utf8) *out_tip_utf8 = tip;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (br_read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
        it->second.synced_valid = false;
        const uint64_t rev = ++bridge_->rev_seq;
        it->second.content_revision = rev;
        it->second.visual_revision = rev;
    }
    return true;
}

bool EdkFneHost::invoke_customize_dialog(size_t unit_index, int32_t prop_index, bool& out_modified,
                                         uintptr_t owner_hwnd) {
    out_modified = false;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    if (bridge_->child_pid != 0) {
        ::AllowSetForegroundWindow(bridge_->child_pid);
    }
    // 第三方支持库可能派生独立外部属性编辑器进程（如 ExuiAttributeEditor.exe），允许其平滑置前
    ::AllowSetForegroundWindow(ASFW_ANY);
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(prop_index);
    wr.u64(static_cast<uint64_t>(owner_hwnd));
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    HWND owner = reinterpret_cast<HWND>(owner_hwnd);
    if (!bridge_->call_raw_modal(fb::RpcOp::InvokeCustomize, wr.data(), wr.size(), owner, rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool ok = rd.b();
    const bool mod = rd.b();
    if (!rd.ok()) return false;
    out_modified = mod;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (br_read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (mod) {
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return ok;
}

bool EdkFneHost::click_tab_header(size_t unit_index, int32_t local_x, int32_t local_y,
                                  bool& out_hit_header, bool& out_switched,
                                  int32_t* out_tab_index) {
    out_hit_header = false;
    out_switched = false;
    if (out_tab_index) *out_tab_index = -1;
    if (!bridge_ || unit_index >= live_units_.size()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    wr.u32(static_cast<uint32_t>(unit_index));
    wr.i32(local_x);
    wr.i32(local_y);
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ClickTabHeader, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool hit_header = rd.b();
    const bool switched = rd.b();
    const int32_t tab_index = rd.i32();
    if (!rd.ok()) return false;
    out_hit_header = hit_header;
    out_switched = switched;
    if (out_tab_index) *out_tab_index = tab_index;
    if (rd.remaining() > 0) {
        uint32_t rfid = 0;
        int32_t rw = 0, rh_v = 0;
        std::vector<FneLiveUnit> units;
        if (br_read_live_units(rd, rfid, rw, rh_v, units) && !units.empty()) {
            live_units_ = units;
            if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
                it->second.width = rw;
                it->second.height = rh_v;
                it->second.units = std::move(units);
            }
        }
    }
    if (switched) {
        if (auto it = bridge_->forms.find(form_id_); it != bridge_->forms.end()) {
            it->second.synced_valid = false;
            const uint64_t rev = ++bridge_->rev_seq;
            it->second.content_revision = rev;
            it->second.visual_revision = rev;
        }
    }
    return true;
}

bool EdkFneHost::convert_unit_properties(uint32_t data_type, eobjparse::bytes& in_out_props, bool to_gbk) {
    if (!bridge_ || in_out_props.empty()) return false;
    fb::WireWriter wr;
    wr.u32(data_type);
    wr.b(to_gbk);
    wr.blob(in_out_props.data(), in_out_props.size());
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::ConvertUnitProperties, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    const bool converted = rd.b();
    const std::vector<uint8_t> out = rd.blob();
    if (!rd.ok() || !converted || out.empty()) return false;
    in_out_props.assign(out.data(), out.size());
    return true;
}

size_t EdkFneHost::convert_project_win32_properties(eobjparse::Project& project, bool to_gbk) {
    if (!bridge_ || project.resource.forms.empty()) return 0;
    size_t count = 0;
    for (auto& form : project.resource.forms) {
        bool form_changed = false;
        for (auto& unit : form.units) {
            if (unit.properties.empty()) continue;
            if (convert_unit_properties(unit.dataType, unit.properties, to_gbk)) {
                unit.rawPayload.clear();
                form_changed = true;
                ++count;
            }
        }
        if (form_changed) form.rawUnitTable.clear();
    }
    return count;
}

uint64_t EdkFneHost::active_form_content_revision() const noexcept {
    if (!bridge_) return 0;
    const auto it = bridge_->forms.find(form_id_);
    return it != bridge_->forms.end() ? it->second.content_revision : 0;
}

uint64_t EdkFneHost::active_form_visual_revision() const noexcept {
    if (!bridge_) return 0;
    const auto it = bridge_->forms.find(form_id_);
    return it != bridge_->forms.end() ? it->second.visual_revision : 0;
}

bool EdkFneHost::is_rendered_frame_fresh(alg_image current_image, bool preview,
                                         bool hide_nonvisual) const noexcept {
    if (!bridge_ || !current_image || !bridge_->has_rendered_frame) return false;
    return bridge_->last_rendered_form_id == form_id_ &&
           bridge_->last_rendered_visual_rev == active_form_visual_revision() &&
           bridge_->last_rendered_preview == preview &&
           bridge_->last_rendered_hide_nonvisual == hide_nonvisual;
}

#ifndef EASY_FNE_METADATA_ONLY
bool EdkFneHost::render_active_form(alg_engine engine, alg_image& in_out_image, bool preview,
                                    bool hide_nonvisual) {
    if (!engine || !bridge_ || !bridge_->shm_base || live_units_.empty()) return false;
    fb::WireWriter wr;
    wr.u32(form_id_);
    if (preview || hide_nonvisual || designer_notify_window_) {
        wr.b(preview);
        if (!preview) {
            wr.u64(designer_notify_window_);
            if (hide_nonvisual) wr.b(true);
        }
    }
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    if (!bridge_->call_raw(fb::RpcOp::RenderForm, wr.data(), wr.size(), rh, rp, nullptr)) {
        return false;
    }
    fb::WireReader rd(rp.data(), rp.size());
    (void)rd.u32(); // generation
    const uint32_t w = rd.u32();
    const uint32_t h = rd.u32();
    const uint32_t stride = rd.u32();
    (void)rd.u32(); // render_us
    if (!rd.ok() || w == 0 || h == 0 || stride < w * 4u ||
        fb::kShmPixelOffset + static_cast<size_t>(stride) * h > fb::kShmMaxBytes) {
        return false;
    }
    if (rd.remaining() >= 16) {
        form_client_x_ = rd.i32();
        form_client_y_ = rd.i32();
        form_client_w_ = rd.i32();
        form_client_h_ = rd.i32();
    } else {
        form_client_x_ = 8;
        form_client_y_ = 31;
        form_client_w_ = std::max<int32_t>(0, static_cast<int32_t>(w) - 16);
        form_client_h_ = std::max<int32_t>(0, static_cast<int32_t>(h) - 39);
    }
    const alg_image next_img = alg_image_create_bgra(
        engine, static_cast<int32_t>(w), static_cast<int32_t>(h),
        bridge_->shm_base + fb::kShmPixelOffset, static_cast<int32_t>(stride));
    if (!next_img) return false;
    if (in_out_image) alg_image_destroy(in_out_image);
    in_out_image = next_img;
    bridge_->last_rendered_form_id = form_id_;
    bridge_->last_rendered_visual_rev = active_form_visual_revision();
    bridge_->last_rendered_preview = preview;
    bridge_->last_rendered_hide_nonvisual = hide_nonvisual;
    bridge_->has_rendered_frame = true;
    return true;
}
#endif

bool EdkFneHost::recover_bridge_after_crash(std::string& out_error) {
    if (!bridge_ || bridge_->core_path_utf8.empty()) {
        out_error = "桥接未初始化";
        return false;
    }
    const std::string core_saved = bridge_->core_path_utf8;
    const auto saved_extras = active_extra_;
    const auto saved_forms = bridge_->forms;
    const uint32_t saved_active = form_id_;
    bridge_->shutdown(false);
    bridge_->forms.clear();
    bridge_->has_rendered_frame = false;
    if (!load_core_library(core_saved, out_error)) return false;
    for (const auto& kv : saved_extras) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(kv.first));
        w.str(kv.second.file_name);
        w.str(kv.second.path_utf8);
        fb::RpcReplyHeader exh{};
        std::vector<uint8_t> exp;
        bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), exh, exp, nullptr);
    }
    alg_native_handle dummy{};
    for (const auto& kv : saved_forms) {
        if (kv.second.is_demo) {
            std::string ferr;
            (void)create_demo_form(dummy, kv.second.width, kv.second.height, kv.second.title, ferr);
        } else if (!kv.second.replay_form.units.empty()) {
            std::string ferr;
            (void)load_form_from_project(dummy, kv.second.replay_form, ferr);
        }
    }
    if (has_form(saved_active)) (void)set_active_form(saved_active);
    ++bridge_->recovery_count;
    return true;
}

bool EdkFneHost::simulate_bridge_crash_and_recover(std::string& out_error) {
    if (!bridge_ || !core_.loaded) {
        out_error = "桥接未初始化";
        return false;
    }
    // 1. 导出崩溃前当前所有打开窗体的实时快照（用于无损回放）
    std::vector<std::pair<uint32_t, eobjparse::sections::Form>> replay_list;
    const uint32_t saved_active = form_id_;
    for (auto& kv : bridge_->forms) {
        form_id_ = kv.first;
        live_units_ = kv.second.units;
        std::vector<core::FormUnitSnapshot> snaps;
        if (export_form_snapshot(snaps) && !snaps.empty()) {
            eobjparse::sections::Form f{};
            f.id = kv.first;
            f.name = kv.second.title;
            for (const auto& s : snaps) {
                eobjparse::sections::FormUnit fu{};
                fu.id = s.id;
                fu.dataType = s.data_type;
                fu.parent = s.parent_id;
                fu.name = s.name;
                fu.left = s.left;
                fu.top = s.top;
                fu.width = s.width;
                fu.height = s.height;
                fu.tag = s.tag;
                fu.flags = (s.visible ? static_cast<uint32_t>(edk::form::UnitFlag::Visible) : 0u) |
                           (s.disabled ? static_cast<uint32_t>(edk::form::UnitFlag::Disabled) : 0u);
                if (!s.cursor_data.empty()) fu.cursorData.assign(s.cursor_data.data(), s.cursor_data.size());
                if (!s.properties.empty()) fu.properties.assign(s.properties.data(), s.properties.size());
                if (s.has_tab_child_ids) {
                    for (uint32_t cid : s.child_ids) fu.childIds.push_back(cid);
                }
                f.units.push_back(std::move(fu));
            }
            replay_list.emplace_back(kv.first, std::move(f));
        }
    }
    form_id_ = saved_active;

    // 2. 向独立沙盒进程下发真实空指针崩溃（0xC0000005）
    fb::RpcReplyHeader rh{};
    std::vector<uint8_t> rp;
    const bool unexpectedly_ok = bridge_->call_raw(fb::RpcOp::SimulateCrash, nullptr, 0, rh, rp, nullptr);
    if (unexpectedly_ok) {
        out_error = "预期沙盒子进程崩溃但未触发";
        return false;
    }

    // 3. 自动重启独立沙盒进程 + 重载核心库与全部已加载扩展支持库 + 无损重放全部设计窗体
    const std::string core_saved = bridge_->core_path_utf8;
    const auto saved_extras = active_extra_;
    bridge_->shutdown(false);
    bridge_->forms.clear();
    bridge_->has_rendered_frame = false;
    if (!load_core_library(core_saved, out_error)) return false;
    for (const auto& kv : saved_extras) {
        fb::WireWriter w;
        w.u32(static_cast<uint32_t>(kv.first));
        w.str(kv.second.file_name);
        w.str(kv.second.path_utf8);
        fb::RpcReplyHeader exh{};
        std::vector<uint8_t> exp;
        bridge_->call_raw(fb::RpcOp::LoadLibrarySlot, w.data(), w.size(), exh, exp, nullptr);
    }
    alg_native_handle dummy{};
    for (const auto& item : replay_list) {
        if (!load_form_from_project(dummy, item.second, out_error)) return false;
    }
    set_active_form(saved_active);
    ++bridge_->recovery_count;
    return true;
}

void EdkFneHost::destroy_form() {
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE && !live_units_.empty()) {
        fb::WireWriter wr;
        wr.u32(form_id_);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::DestroyForm, wr.data(), wr.size(), rh, rp, nullptr);
        bridge_->forms.erase(form_id_);
    }
    if (bridge_ && bridge_->last_rendered_form_id == form_id_) {
        bridge_->has_rendered_frame = false;
    }
    live_units_.clear();
}

void EdkFneHost::destroy_all_forms() {
    if (bridge_ && bridge_->pipe != INVALID_HANDLE_VALUE) {
        fb::WireWriter wr;
        wr.u32(0u);
        fb::RpcReplyHeader rh{};
        std::vector<uint8_t> rp;
        bridge_->call_raw(fb::RpcOp::DestroyForm, wr.data(), wr.size(), rh, rp, nullptr);
        bridge_->forms.clear();
    }
    if (bridge_) bridge_->has_rendered_frame = false;
    live_units_.clear();
}

bool EdkFneHost::recreate_live_unit(size_t) { return false; }

} // namespace easycore_ide
