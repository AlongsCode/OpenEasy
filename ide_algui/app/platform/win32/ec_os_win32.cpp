#include "../ec_os_platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

UINT codepage_of(ec_charset charset) {
    switch (charset) {
        case EC_CHARSET_GBK:  return 936u;
        case EC_CHARSET_BIG5: return 950u;
        case EC_CHARSET_SJIS: return 932u;
        case EC_CHARSET_UTF8: return CP_UTF8;
        default:              return CP_ACP;
    }
}

std::wstring utf8_to_wide(const char* utf8, size_t len) {
    if (!utf8 || len == 0) return {};
    const int need = ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(len), nullptr, 0);
    if (need <= 0) return {};
    std::wstring w(static_cast<size_t>(need), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8, static_cast<int>(len), w.data(), need);
    return w;
}

std::wstring utf8_cstr_to_wide(const char* utf8) {
    if (!utf8 || !utf8[0]) return {};
    return utf8_to_wide(utf8, std::strlen(utf8));
}

std::string wide_to_utf8(const wchar_t* wide, size_t len) {
    if (!wide || len == 0) return {};
    const int need = ::WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(len),
                                           nullptr, 0, nullptr, nullptr);
    if (need <= 0) return {};
    std::string out(static_cast<size_t>(need), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, static_cast<int>(len), out.data(), need, nullptr, nullptr);
    return out;
}

size_t write_string_result(const std::string& src, char* out_buf, size_t out_cap) {
    if (out_buf && out_cap > src.size()) {
        if (!src.empty()) std::memcpy(out_buf, src.data(), src.size());
        out_buf[src.size()] = '\0';
    }
    return src.size();
}

// 遵循 Windows CreateProcessW / CommandLineToArgvW 转义规则构造命令行参数。
std::wstring quote_win32_arg(const std::wstring& arg) {
    const bool need_quotes = arg.empty() ||
        arg.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!need_quotes) return arg;

    std::wstring out;
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                out.append(backslashes, L'\\');
                backslashes = 0;
            }
            out.push_back(ch);
        }
    }
    if (backslashes > 0) {
        out.append(backslashes * 2, L'\\');
    }
    out.push_back(L'"');
    return out;
}

std::wstring build_command_line(const std::wstring& exe, const char* const* argv_utf8) {
    std::wstring cmd = quote_win32_arg(exe);
    if (argv_utf8) {
        for (size_t i = 0; argv_utf8[i] != nullptr; ++i) {
            cmd.push_back(L' ');
            cmd += quote_win32_arg(utf8_cstr_to_wide(argv_utf8[i]));
        }
    }
    return cmd;
}

std::string decode_console_line_to_utf8(const std::string& raw) {
    if (raw.empty()) return {};
    // easycl 输出 UTF-8；旧版 link.exe / 系统工具可能输出 CP936 GBK。
    const int valid_utf8 = ::MultiByteToWideChar(
        CP_UTF8, MB_ERR_INVALID_CHARS, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
    if (valid_utf8 > 0) return raw;
    const size_t need = ec_codec_to_utf8(raw.data(), raw.size(), EC_CHARSET_GBK, nullptr, 0);
    if (need == 0) return raw;
    std::string out(need, '\0');
    const size_t wrote = ec_codec_to_utf8(raw.data(), raw.size(), EC_CHARSET_GBK, out.data(), out.size() + 1);
    out.resize(wrote);
    return out;
}

} // namespace

extern "C" size_t ec_codec_to_utf8(const char* src, size_t src_len, ec_charset charset,
                                   char* out_buf, size_t out_cap) {
    if (!src || src_len == 0) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    if (charset == EC_CHARSET_UTF8 || charset == EC_CHARSET_ASCII) {
        if (out_buf && out_cap > src_len) {
            std::memcpy(out_buf, src, src_len);
            out_buf[src_len] = '\0';
        }
        return src_len;
    }
    const UINT cp = codepage_of(charset);
    const int wlen = ::MultiByteToWideChar(cp, 0, src, static_cast<int>(src_len), nullptr, 0);
    if (wlen <= 0) return 0;
    std::vector<wchar_t> wide(static_cast<size_t>(wlen));
    ::MultiByteToWideChar(cp, 0, src, static_cast<int>(src_len), wide.data(), wlen);
    const int ulen = ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return 0;
    if (out_buf && out_cap > static_cast<size_t>(ulen)) {
        ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wlen, out_buf, ulen, nullptr, nullptr);
        out_buf[ulen] = '\0';
    }
    return static_cast<size_t>(ulen);
}

extern "C" size_t ec_codec_from_utf8(const char* utf8, size_t utf8_len, ec_charset charset,
                                     char* out_buf, size_t out_cap) {
    if (!utf8 || utf8_len == 0) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    if (charset == EC_CHARSET_UTF8 || charset == EC_CHARSET_ASCII) {
        if (out_buf && out_cap > utf8_len) {
            std::memcpy(out_buf, utf8, utf8_len);
            out_buf[utf8_len] = '\0';
        }
        return utf8_len;
    }
    const std::wstring wide = utf8_to_wide(utf8, utf8_len);
    if (wide.empty()) return 0;
    const UINT cp = codepage_of(charset);
    const int mlen = ::WideCharToMultiByte(cp, 0, wide.data(), static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (mlen <= 0) return 0;
    if (out_buf && out_cap > static_cast<size_t>(mlen)) {
        ::WideCharToMultiByte(cp, 0, wide.data(), static_cast<int>(wide.size()),
                              out_buf, mlen, nullptr, nullptr);
        out_buf[mlen] = '\0';
    }
    return static_cast<size_t>(mlen);
}

/* ---- 动态支持库桥 ---------------------------------------------------------- */
struct ec_dynlib {
    HMODULE mod = nullptr;
};

extern "C" ec_dynlib* ec_dynlib_open(const char* path_utf8, char* err_buf, size_t err_cap) {
    if (!path_utf8 || !path_utf8[0]) return nullptr;
    const std::wstring wpath = utf8_cstr_to_wide(path_utf8);
    HMODULE mod = ::LoadLibraryW(wpath.c_str());
    if (!mod) {
        if (err_buf && err_cap > 0) {
            std::snprintf(err_buf, err_cap, "LoadLibraryW failed (err=%lu)",
                          static_cast<unsigned long>(::GetLastError()));
        }
        return nullptr;
    }
    auto* lib = new ec_dynlib{};
    lib->mod = mod;
    return lib;
}

extern "C" void* ec_dynlib_sym(ec_dynlib* lib, const char* symbol_name) {
    if (!lib || !lib->mod || !symbol_name) return nullptr;
    return reinterpret_cast<void*>(::GetProcAddress(lib->mod, symbol_name));
}

extern "C" void ec_dynlib_close(ec_dynlib* lib) {
    if (!lib) return;
    if (lib->mod) ::FreeLibrary(lib->mod);
    delete lib;
}

/* ---- 路径与环境变量 -------------------------------------------------------- */
extern "C" size_t ec_executable_dir(char* out_buf, size_t out_cap) {
    std::wstring buf(32768, L'\0');
    const DWORD n = ::GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
    if (n == 0 || n >= buf.size()) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    buf.resize(n);
    const size_t slash = buf.find_last_of(L"\\/");
    if (slash != std::wstring::npos) buf.resize(slash);
    const std::string utf8 = wide_to_utf8(buf.data(), buf.size());
    return write_string_result(utf8, out_buf, out_cap);
}

extern "C" size_t ec_env_get(const char* name_utf8, char* out_buf, size_t out_cap) {
    if (!name_utf8 || !name_utf8[0]) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    const std::wstring wname = utf8_cstr_to_wide(name_utf8);
    const DWORD need = ::GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
    if (need == 0) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    std::wstring wval(need, L'\0');
    const DWORD got = ::GetEnvironmentVariableW(wname.c_str(), wval.data(), need);
    if (got == 0 || got >= need) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    wval.resize(got);
    const std::string utf8 = wide_to_utf8(wval.data(), wval.size());
    return write_string_result(utf8, out_buf, out_cap);
}

/* ---- 子进程执行与会话管理 -------------------------------------------------- */
namespace {

int32_t run_win32_process_capture_impl(const wchar_t* app_name,
                                       std::wstring& wcmd,
                                       const std::wstring& wcwd,
                                       const std::wstring& wstop_file,
                                       ec_process_line_fn on_line,
                                       void* user,
                                       int32_t* out_exit_code,
                                       const char* input = nullptr) {
    if (out_exit_code) *out_exit_code = -1;

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE pipe_read = nullptr;
    HANDLE pipe_write = nullptr;
    if (!::CreatePipe(&pipe_read, &pipe_write, &sa, 0)) return 0;
    ::SetHandleInformation(pipe_read, HANDLE_FLAG_INHERIT, 0);

    HANDLE child_in = INVALID_HANDLE_VALUE;
    if (input && *input) {
        const auto n = std::strlen(input);
        HANDLE writer = nullptr;
        DWORD written = 0;
        // Keep the payload smaller than the pipe buffer so no writer thread is needed.
        const bool ok = n <= 4096 && ::CreatePipe(&child_in, &writer, &sa, 8192) &&
                        ::SetHandleInformation(writer, HANDLE_FLAG_INHERIT, 0) &&
                        ::WriteFile(writer, input, static_cast<DWORD>(n), &written, nullptr) && written == n;
        if (writer) ::CloseHandle(writer);
        if (!ok) {
            if (child_in != INVALID_HANDLE_VALUE) ::CloseHandle(child_in);
            ::CloseHandle(pipe_read);
            ::CloseHandle(pipe_write);
            return 0;
        }
    } else {
        child_in = ::CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 &sa, OPEN_EXISTING, 0, nullptr);
    }

    STARTUPINFOEXW siex{};
    siex.StartupInfo.cb = sizeof(siex);
    siex.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    siex.StartupInfo.hStdInput = (child_in != INVALID_HANDLE_VALUE) ? child_in : nullptr;
    siex.StartupInfo.hStdOutput = pipe_write;
    siex.StartupInfo.hStdError = pipe_write;

    // 显式限定仅继承子进程所需的标准句柄，避免无关句柄泄漏给子进程或后台守护进程。
    std::vector<uint8_t> attr_buf;
    HANDLE inherit_list[2]{};
    DWORD inherit_count = 0;
    inherit_list[inherit_count++] = pipe_write;
    if (child_in != INVALID_HANDLE_VALUE) inherit_list[inherit_count++] = child_in;

    DWORD create_flags = CREATE_NO_WINDOW;
    SIZE_T attr_size = 0;
    ::InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
    if (attr_size > 0) {
        attr_buf.resize(attr_size);
        auto* attr_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attr_buf.data());
        if (::InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_size)) {
            if (::UpdateProcThreadAttribute(attr_list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                            inherit_list, inherit_count * sizeof(HANDLE),
                                            nullptr, nullptr)) {
                siex.lpAttributeList = attr_list;
                create_flags |= EXTENDED_STARTUPINFO_PRESENT;
            } else {
                ::DeleteProcThreadAttributeList(attr_list);
            }
        }
    }

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        app_name, wcmd.data(), nullptr, nullptr, TRUE,
        create_flags, nullptr,
        wcwd.empty() ? nullptr : wcwd.c_str(),
        &siex.StartupInfo, &pi);

    if (siex.lpAttributeList) {
        ::DeleteProcThreadAttributeList(siex.lpAttributeList);
        siex.lpAttributeList = nullptr;
    }

    ::CloseHandle(pipe_write);
    if (child_in != INVALID_HANDLE_VALUE) ::CloseHandle(child_in);

    if (!ok) {
        ::CloseHandle(pipe_read);
        return 0;
    }

    ::CloseHandle(pi.hThread);

    // 后台线程读管道，主线程仅泵 WM_PAINT 防 Windows 假死且不重入派发用户命令。
    // 若直属子进程已退出但孙进程（如 adb fork-server）仍持有管道写端，静默 200ms 后取消阻塞读取。
    HANDLE notify = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex q_mu;
    std::deque<std::string> lines;
    bool reader_done = false;
    std::atomic<uint64_t> last_read_tick{::GetTickCount64()};
    std::atomic<bool> cancel_reader{false};

    auto push_line = [&](std::string line) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) return;
        std::string utf8 = decode_console_line_to_utf8(line);
        {
            std::lock_guard<std::mutex> lk(q_mu);
            lines.push_back(std::move(utf8));
        }
        if (notify) ::SetEvent(notify);
    };

    std::thread reader_thread([&] {
        std::string pending;
        char buf[8192];
        DWORD got = 0;
        while (!cancel_reader.load(std::memory_order_acquire) &&
               ::ReadFile(pipe_read, buf, sizeof(buf), &got, nullptr) && got > 0) {
            last_read_tick.store(::GetTickCount64(), std::memory_order_release);
            pending.append(buf, got);
            size_t start = 0;
            size_t nl = 0;
            while ((nl = pending.find('\n', start)) != std::string::npos) {
                push_line(pending.substr(start, nl - start));
                start = nl + 1;
            }
            pending.erase(0, start);
        }
        push_line(std::move(pending));
        {
            std::lock_guard<std::mutex> lk(q_mu);
            reader_done = true;
        }
        if (notify) ::SetEvent(notify);
    });

    auto pump_paint = [] {
        MSG msg{};
        while (::PeekMessageW(&msg, nullptr, WM_PAINT, WM_PAINT, PM_REMOVE)) {
            ::DispatchMessageW(&msg);
        }
        (void)::PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    };

    auto drain = [&] {
        std::deque<std::string> batch;
        bool done = false;
        {
            std::lock_guard<std::mutex> lk(q_mu);
            batch.swap(lines);
            done = reader_done;
        }
        if (on_line) {
            for (const auto& s : batch) on_line(s.c_str(), user);
        }
        if (!batch.empty()) pump_paint();
        return done;
    };

    bool child_exited = false;
    ULONGLONG child_exit_tick = 0;
    bool stop_seen = false;
    ULONGLONG stop_seen_tick = 0;
    bool killed_on_stop = false;

    for (;;) {
        const bool done = drain();
        if (!child_exited && ::WaitForSingleObject(pi.hProcess, 0) == WAIT_OBJECT_0) {
            child_exited = true;
            child_exit_tick = ::GetTickCount64();
        }
        if (done && child_exited) break;

        if (!child_exited && !wstop_file.empty()) {
            const DWORD attrs = ::GetFileAttributesW(wstop_file.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES) {
                const ULONGLONG now = ::GetTickCount64();
                if (!stop_seen) {
                    stop_seen = true;
                    stop_seen_tick = now;
                } else if (!killed_on_stop && (now - stop_seen_tick) >= 3000u) {
                    // 子进程在停止信号出现 3 秒后仍未自行退出（如卡在设备检测或构建阶段），强制终止。
                    killed_on_stop = true;
                    ::TerminateProcess(pi.hProcess, 1u);
                }
            }
        }

        if (child_exited && !done) {
            DWORD avail = 0;
            const BOOL peek_ok = ::PeekNamedPipe(pipe_read, nullptr, 0, nullptr, &avail, nullptr);
            const ULONGLONG now = ::GetTickCount64();
            const ULONGLONG quiet_since = std::max<ULONGLONG>(
                child_exit_tick, static_cast<ULONGLONG>(last_read_tick.load(std::memory_order_acquire)));
            if (!peek_ok || (avail == 0 && (now >= quiet_since + 200u))) {
                cancel_reader.store(true, std::memory_order_release);
                ::CancelSynchronousIo(reinterpret_cast<HANDLE>(reader_thread.native_handle()));
            }
        }

        HANDLE target = (done || !notify) ? pi.hProcess : notify;
        (void)::MsgWaitForMultipleObjects(1, &target, FALSE, 50, QS_PAINT);
        pump_paint();
    }

    reader_thread.join();
    (void)drain();

    DWORD code = 1;
    if (::GetExitCodeProcess(pi.hProcess, &code) && out_exit_code) {
        *out_exit_code = static_cast<int32_t>(code);
    }

    if (notify) ::CloseHandle(notify);
    ::CloseHandle(pipe_read);
    ::CloseHandle(pi.hProcess);
    return 1;
}

std::wstring resolve_comspec_wide() {
    wchar_t buf[32768]{};
    const DWORD n = ::GetEnvironmentVariableW(L"COMSPEC", buf, static_cast<DWORD>(std::size(buf)));
    if (n > 0 && n < std::size(buf)) {
        return std::wstring(buf, n);
    }
    const UINT sn = ::GetSystemDirectoryW(buf, static_cast<UINT>(std::size(buf)));
    if (sn > 0 && sn < std::size(buf)) {
        std::wstring s(buf, sn);
        if (!s.empty() && s.back() != L'\\' && s.back() != L'/') s.push_back(L'\\');
        s += L"cmd.exe";
        return s;
    }
    return L"cmd.exe";
}

} // namespace

extern "C" int32_t ec_process_run_capture_ex(const char* exe_utf8,
                                             const char* const* argv_utf8,
                                             const char* cwd_utf8,
                                             const char* stop_file_utf8,
                                             const char* stdin_utf8,
                                             ec_process_line_fn on_line,
                                             void* user,
                                             int32_t* out_exit_code) {
    if (out_exit_code) *out_exit_code = -1;
    if (!exe_utf8 || !exe_utf8[0]) return 0;

    const std::wstring wexe = utf8_cstr_to_wide(exe_utf8);
    std::wstring wcmd = build_command_line(wexe, argv_utf8);
    const std::wstring wcwd = (cwd_utf8 && cwd_utf8[0]) ? utf8_cstr_to_wide(cwd_utf8) : std::wstring{};
    const std::wstring wstop = (stop_file_utf8 && stop_file_utf8[0]) ? utf8_cstr_to_wide(stop_file_utf8) : std::wstring{};
    return run_win32_process_capture_impl(wexe.c_str(), wcmd, wcwd, wstop, on_line, user, out_exit_code, stdin_utf8);
}

extern "C" int32_t ec_process_run_capture(const char* exe_utf8,
                                          const char* const* argv_utf8,
                                          const char* cwd_utf8,
                                          ec_process_line_fn on_line,
                                          void* user,
                                          int32_t* out_exit_code) {
    return ec_process_run_capture_ex(exe_utf8, argv_utf8, cwd_utf8, nullptr, nullptr, on_line, user, out_exit_code);
}

extern "C" int32_t ec_process_run_shell_capture(const char* command_utf8,
                                                const char* cwd_utf8,
                                                ec_process_line_fn on_line,
                                                void* user,
                                                int32_t* out_exit_code) {
    if (out_exit_code) *out_exit_code = -1;
    if (!command_utf8 || !command_utf8[0]) return 0;

    const std::wstring comspec = resolve_comspec_wide();
    const std::wstring body = utf8_cstr_to_wide(command_utf8);
    if (body.empty()) return 0;
    // cmd.exe /d /s /c "<command>"：/s 保证稳定剥离最外层一对引号并原样保留内部引号与含空格路径。
    std::wstring wcmd = quote_win32_arg(comspec) + L" /d /s /c \"" + body + L"\"";
    const std::wstring wcwd = (cwd_utf8 && cwd_utf8[0]) ? utf8_cstr_to_wide(cwd_utf8) : std::wstring{};
    return run_win32_process_capture_impl(comspec.c_str(), wcmd, wcwd, {}, on_line, user, out_exit_code);
}

struct ec_proc {
    HANDLE process = nullptr;
};

extern "C" ec_proc* ec_process_spawn(const char* exe_utf8,
                                     const char* const* argv_utf8,
                                     const char* cwd_utf8,
                                     int32_t new_console) {
    if (!exe_utf8 || !exe_utf8[0]) return nullptr;
    const std::wstring wexe = utf8_cstr_to_wide(exe_utf8);
    std::wstring wcmd = build_command_line(wexe, argv_utf8);
    const std::wstring wcwd = (cwd_utf8 && cwd_utf8[0]) ? utf8_cstr_to_wide(cwd_utf8) : std::wstring{};

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const DWORD flags = new_console ? CREATE_NEW_CONSOLE : 0u;
    if (!::CreateProcessW(wexe.c_str(), wcmd.data(), nullptr, nullptr, FALSE, flags, nullptr,
                          wcwd.empty() ? nullptr : wcwd.c_str(), &si, &pi)) {
        return nullptr;
    }
    ::CloseHandle(pi.hThread);
    auto* p = new ec_proc{};
    p->process = pi.hProcess;
    return p;
}

extern "C" int32_t ec_process_is_alive(ec_proc* proc) {
    if (!proc || !proc->process) return 0;
    return ::WaitForSingleObject(proc->process, 0) == WAIT_TIMEOUT ? 1 : 0;
}

extern "C" int32_t ec_process_terminate(ec_proc* proc) {
    if (!proc || !proc->process) return 0;
    if (::WaitForSingleObject(proc->process, 0) != WAIT_TIMEOUT) return 1;
    if (!::TerminateProcess(proc->process, 1u)) return 0;
    ::WaitForSingleObject(proc->process, 2000);
    return 1;
}

extern "C" void ec_process_close(ec_proc* proc) {
    if (!proc) return;
    if (proc->process) ::CloseHandle(proc->process);
    delete proc;
}

extern "C" int32_t ec_open_in_file_manager(const char* path_utf8) {
    if (!path_utf8 || !path_utf8[0]) return 0;
    std::wstring wpath = utf8_cstr_to_wide(path_utf8);
    if (wpath.empty()) return 0;
    for (wchar_t& ch : wpath) {
        if (ch == L'/') ch = L'\\';
    }
    const DWORD attrs = ::GetFileAttributesW(wpath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) return 0;

    std::wstring cmd;
    if ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        cmd = L"explorer.exe \"" + wpath + L"\"";
    } else {
        cmd = L"explorer.exe /select,\"" + wpath + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!::CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0u, nullptr, nullptr, &si, &pi)) {
        return 0;
    }
    ::CloseHandle(pi.hThread);
    ::CloseHandle(pi.hProcess);
    return 1;
}
