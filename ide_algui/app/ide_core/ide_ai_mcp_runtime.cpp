#include "ide_core/ide_ai_mcp_internal.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>

#ifndef _WIN32
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace easycore_ide::core {

using namespace mcp_detail;

namespace {

namespace fs = std::filesystem;

#ifdef _WIN32

std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

std::wstring quote_win32_arg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    const bool needs_quote = arg.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!needs_quote) return arg;
    std::wstring out;
    out.push_back(L'"');
    for (size_t i = 0; i < arg.size(); ) {
        size_t backslashes = 0;
        while (i < arg.size() && arg[i] == L'\\') {
            ++backslashes;
            ++i;
        }
        if (i == arg.size()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (arg[i] == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            ++i;
        } else {
            out.append(backslashes, L'\\');
            out.push_back(arg[i]);
            ++i;
        }
    }
    out.push_back(L'"');
    return out;
}

bool ends_with_ci_w(std::wstring_view s, std::wstring_view suf) noexcept {
    if (s.size() < suf.size()) return false;
    const size_t off = s.size() - suf.size();
    for (size_t i = 0; i < suf.size(); ++i) {
        const wchar_t a = s[off + i];
        const wchar_t b = suf[i];
        const wchar_t la = (a >= L'A' && a <= L'Z') ? static_cast<wchar_t>(a - L'A' + L'a') : a;
        const wchar_t lb = (b >= L'A' && b <= L'Z') ? static_cast<wchar_t>(b - L'A' + L'a') : b;
        if (la != lb) return false;
    }
    return true;
}

std::wstring search_path_with_ext(const std::wstring& cmd, const wchar_t* ext) {
    wchar_t buf[32768]{};
    const DWORD n = ::SearchPathW(nullptr, cmd.c_str(), ext, static_cast<DWORD>(std::size(buf)), buf, nullptr);
    if (n > 0 && n < std::size(buf)) {
        return std::wstring(buf, n);
    }
    return {};
}

std::wstring build_windows_command_line(const std::string& command_utf8,
                                        const std::vector<std::string>& args_utf8) {
    const std::wstring cmd_w = utf8_to_wide(command_utf8);
    std::wstring resolved = cmd_w;
    bool is_batch = ends_with_ci_w(cmd_w, L".cmd") || ends_with_ci_w(cmd_w, L".bat");

    if (!is_batch) {
        // 先检查是否直接存在或可在 PATH 中找到 .exe；若找不到再探查 .cmd / .bat（兼容 Windows npx.cmd / npm.cmd）
        std::wstring found_exe = search_path_with_ext(cmd_w, L".exe");
        if (!found_exe.empty()) {
            resolved = std::move(found_exe);
        } else {
            std::wstring found_cmd = search_path_with_ext(cmd_w, L".cmd");
            if (found_cmd.empty()) found_cmd = search_path_with_ext(cmd_w, L".bat");
            if (!found_cmd.empty()) {
                resolved = std::move(found_cmd);
                is_batch = true;
            }
        }
    }

    std::wstring inner = quote_win32_arg(resolved);
    for (const auto& a : args_utf8) {
        inner.push_back(L' ');
        inner += quote_win32_arg(utf8_to_wide(a));
    }
    if (!is_batch) {
        return inner;
    }
    // cmd.exe /d /c "..." 规则：最外层加一对双引号，确保带空格路径与带空格参数均原样传给批处理
    return L"cmd.exe /d /c \"" + inner + L"\"";
}

struct WideCaseInsensitiveLess {
    bool operator()(const std::wstring& a, const std::wstring& b) const noexcept {
        return ::_wcsicmp(a.c_str(), b.c_str()) < 0;
    }
};

std::vector<wchar_t> build_windows_env_block(const std::map<std::string, std::string>& extra_env) {
    std::map<std::wstring, std::wstring, WideCaseInsensitiveLess> env_map;
    if (LPWCH raw_env = ::GetEnvironmentStringsW()) {
        for (const wchar_t* p = raw_env; *p != L'\0'; ) {
            const size_t len = std::wcslen(p);
            const std::wstring_view entry(p, len);
            const size_t eq = entry.find(L'=');
            if (eq != std::wstring_view::npos && eq > 0) {
                env_map[std::wstring(entry.substr(0, eq))] = std::wstring(entry.substr(eq + 1));
            }
            p += len + 1;
        }
        ::FreeEnvironmentStringsW(raw_env);
    }
    for (const auto& [k, v] : extra_env) {
        const std::wstring kw = utf8_to_wide(k);
        if (!kw.empty()) {
            env_map[kw] = utf8_to_wide(v);
        }
    }
    std::vector<wchar_t> block;
    block.reserve(4096);
    for (const auto& [k, v] : env_map) {
        block.insert(block.end(), k.begin(), k.end());
        block.push_back(L'=');
        block.insert(block.end(), v.begin(), v.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    return block;
}

#endif

} // namespace

AiMcpManager::ServerRuntime::~ServerRuntime() { stop(); }

void AiMcpManager::ServerRuntime::append_stderr_locked(std::string_view chunk) {
    constexpr size_t kMaxStderrTail = 4096;
    stderr_tail.append(chunk.data(), chunk.size());
    if (stderr_tail.size() > kMaxStderrTail) {
        stderr_tail.erase(0, stderr_tail.size() - kMaxStderrTail);
    }
}

std::string AiMcpManager::ServerRuntime::get_stderr_summary() {
    std::lock_guard<std::mutex> lk(state_mtx);
    std::string s = trim_copy(stderr_tail);
    if (s.size() > 360) s = s.substr(s.size() - 360);
    return s;
}

bool AiMcpManager::ServerRuntime::write_all(std::string_view data) {
    std::lock_guard<std::mutex> lk(write_mtx);
#ifdef _WIN32
    if (!stdin_write) return false;
    size_t sent = 0;
    while (sent < data.size()) {
        DWORD written = 0;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - sent, 65536u));
        if (!::WriteFile(stdin_write, data.data() + sent, chunk, &written, nullptr) || written == 0) {
            return false;
        }
        sent += written;
    }
    return true;
#else
    if (stdin_fd < 0) return false;
    size_t sent = 0;
    while (sent < data.size()) {
        const ssize_t n = ::write(stdin_fd, data.data() + sent, data.size() - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<size_t>(n);
    }
    return true;
#endif
}

void AiMcpManager::ServerRuntime::handle_incoming_json_message(std::string_view msg_json) {
    const std::string trimmed = trim_copy(msg_json);
    if (trimmed.empty() || trimmed.front() != '{') return;
    DocPtr doc(yyjson_read(trimmed.data(), trimmed.size(), 0), &yyjson_doc_free);
    if (!doc) return;
    yyjson_val* root = yyjson_doc_get_root(doc.get());
    if (!yyjson_is_obj(root)) return;

    yyjson_val* id_v = yyjson_obj_get(root, "id");
    yyjson_val* method_v = yyjson_obj_get(root, "method");
    // 若 MCP 服务端发来 ping 请求，立刻应答空结果防止其超时断开
    if (id_v && method_v && yyjson_is_str(method_v)) {
        const std::string_view m(yyjson_get_str(method_v), yyjson_get_len(method_v));
        if (m == "ping") {
            MutDocPtr rdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
            if (rdoc) {
                yyjson_mut_val* r = yyjson_mut_obj(rdoc.get());
                yyjson_mut_doc_set_root(rdoc.get(), r);
                yyjson_mut_obj_add_str(rdoc.get(), r, "jsonrpc", "2.0");
                if (yyjson_is_int(id_v)) yyjson_mut_obj_add_sint(rdoc.get(), r, "id", yyjson_get_sint(id_v));
                else if (yyjson_is_str(id_v)) yyjson_mut_obj_add_strncpy(rdoc.get(), r, "id", yyjson_get_str(id_v), yyjson_get_len(id_v));
                yyjson_mut_obj_add_obj(rdoc.get(), r, "result");
                size_t len = 0;
                if (char* raw = yyjson_mut_write_opts(rdoc.get(), 0, nullptr, &len, nullptr)) {
                    std::string line(raw, len);
                    std::free(raw);
                    line.push_back('\n');
                    (void)write_all(line);
                }
            }
        }
        return;
    }

    if (!id_v) return; // 服务端通知消息，忽略
    int64_t id_num = -1;
    if (yyjson_is_int(id_v)) {
        id_num = yyjson_get_sint(id_v);
    } else if (yyjson_is_uint(id_v)) {
        id_num = static_cast<int64_t>(yyjson_get_uint(id_v));
    } else {
        return;
    }

    {
        std::lock_guard<std::mutex> lk(state_mtx);
        responses[id_num] = trimmed;
    }
    cv.notify_all();
}

// 兼容标准 MCP 换行分隔 JSON 与 LSP 风格 Content-Length 帧格式
void AiMcpManager::ServerRuntime::consume_stdout_buffer(std::string& buf) {
    for (;;) {
        // 跳过前导空行
        size_t start = 0;
        while (start < buf.size() && (buf[start] == '\r' || buf[start] == '\n')) ++start;
        if (start > 0) buf.erase(0, start);
        if (buf.empty()) break;

        // 检查是否以 Content-Length: 开头（大小写不敏感）
        const bool maybe_cl =
            buf.size() >= 15 &&
            lower_ascii(std::string_view(buf).substr(0, 15)) == "content-length:";
        if (maybe_cl) {
            const size_t sep = buf.find("\r\n\r\n");
            const size_t sep_lf = buf.find("\n\n");
            size_t hdr_end = std::string::npos;
            size_t sep_len = 0;
            if (sep != std::string::npos && (sep_lf == std::string::npos || sep < sep_lf)) {
                hdr_end = sep;
                sep_len = 4;
            } else if (sep_lf != std::string::npos) {
                hdr_end = sep_lf;
                sep_len = 2;
            }
            if (hdr_end == std::string::npos) break; // 等待更多字节

            const std::string hdr = buf.substr(0, hdr_end);
            size_t content_len = 0;
            bool parsed_len = false;
            size_t hpos = 0;
            while (hpos < hdr.size()) {
                size_t nl = hdr.find('\n', hpos);
                if (nl == std::string::npos) nl = hdr.size();
                std::string line = trim_copy(std::string_view(hdr).substr(hpos, nl - hpos));
                hpos = nl + 1;
                if (line.size() > 15 && lower_ascii(std::string_view(line).substr(0, 15)) == "content-length:") {
                    const std::string num_s = trim_copy(std::string_view(line).substr(15));
                    try {
                        content_len = static_cast<size_t>(std::stoull(num_s));
                        parsed_len = true;
                    } catch (...) {}
                }
            }
            if (!parsed_len || content_len > (32u * 1024u * 1024u)) {
                buf.erase(0, hdr_end + sep_len);
                continue;
            }
            const size_t total_need = hdr_end + sep_len + content_len;
            if (buf.size() < total_need) break; // 等待正文完整到达
            const std::string payload = buf.substr(hdr_end + sep_len, content_len);
            buf.erase(0, total_need);
            handle_incoming_json_message(payload);
            continue;
        }

        // 标准换行分隔 JSON-RPC
        const size_t nl = buf.find('\n');
        if (nl == std::string::npos) break;
        std::string line = buf.substr(0, nl);
        buf.erase(0, nl + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        handle_incoming_json_message(line);
    }
}

bool AiMcpManager::ServerRuntime::start(std::string& out_error) {
    stop();
    {
        std::lock_guard<std::mutex> lk(state_mtx);
        responses.clear();
        stderr_tail.clear();
        reader_eof = false;
        alive = false;
    }

#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE stdin_r = nullptr, stdin_w = nullptr;
    HANDLE stdout_r = nullptr, stdout_w = nullptr;
    HANDLE stderr_r = nullptr, stderr_w = nullptr;

    auto close_if = [](HANDLE& h) {
        if (h) { ::CloseHandle(h); h = nullptr; }
    };

    if (!::CreatePipe(&stdin_r, &stdin_w, &sa, 0) ||
        !::CreatePipe(&stdout_r, &stdout_w, &sa, 0) ||
        !::CreatePipe(&stderr_r, &stderr_w, &sa, 0)) {
        close_if(stdin_r); close_if(stdin_w);
        close_if(stdout_r); close_if(stdout_w);
        close_if(stderr_r); close_if(stderr_w);
        out_error = "创建 MCP 通信管道失败 (Win32 " + std::to_string(::GetLastError()) + ")。";
        return false;
    }
    ::SetHandleInformation(stdin_w, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(stdout_r, HANDLE_FLAG_INHERIT, 0);
    ::SetHandleInformation(stderr_r, HANDLE_FLAG_INHERIT, 0);

    std::wstring cmdline = build_windows_command_line(config.command, config.args);
    std::wstring cwd_w;
    const wchar_t* cwd_ptr = nullptr;
    if (!effective_cwd.empty()) {
        std::error_code ec;
        const fs::path cp = utf8_to_fs_path(effective_cwd);
        if (fs::is_directory(cp, ec)) {
            cwd_w = utf8_to_wide(effective_cwd);
            cwd_ptr = cwd_w.c_str();
        }
    }

    std::vector<wchar_t> env_block;
    void* env_ptr = nullptr;
    DWORD create_flags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
    if (!config.env.empty()) {
        env_block = build_windows_env_block(config.env);
        env_ptr = env_block.data();
        create_flags |= CREATE_UNICODE_ENVIRONMENT;
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = stdin_r;
    si.hStdOutput = stdout_w;
    si.hStdError = stderr_w;

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        nullptr,
        cmdline.data(),
        nullptr,
        nullptr,
        TRUE,
        create_flags,
        env_ptr,
        cwd_ptr,
        &si,
        &pi);

    close_if(stdin_r);
    close_if(stdout_w);
    close_if(stderr_w);

    if (!ok) {
        const DWORD err = ::GetLastError();
        close_if(stdin_w);
        close_if(stdout_r);
        close_if(stderr_r);
        out_error = "无法启动 MCP 进程「" + config.command + "」(Win32 " + std::to_string(err) +
                    ")，请确认命令已安装并在 PATH 中。";
        return false;
    }

    // 绑定 Job Object，确保易镜异常退出时 MCP 子进程树不残留
    HANDLE job = ::CreateJobObjectW(nullptr, nullptr);
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
        info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (::SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) &&
            ::AssignProcessToJobObject(job, pi.hProcess)) {
            job_handle = job;
        } else {
            ::CloseHandle(job);
        }
    }

    ::ResumeThread(pi.hThread);
    ::CloseHandle(pi.hThread);

    proc_handle = pi.hProcess;
    stdin_write = stdin_w;
    stdout_read = stdout_r;
    stderr_read = stderr_r;
    {
        std::lock_guard<std::mutex> lk(state_mtx);
        alive = true;
    }

    stdout_thread = std::thread([this]() {
        std::string buf;
        char tmp[8192];
        for (;;) {
            DWORD n = 0;
            const BOOL r = ::ReadFile(stdout_read, tmp, static_cast<DWORD>(sizeof(tmp)), &n, nullptr);
            if (!r || n == 0) break;
            buf.append(tmp, n);
            consume_stdout_buffer(buf);
        }
        {
            std::lock_guard<std::mutex> lk(state_mtx);
            reader_eof = true;
            alive = false;
        }
        cv.notify_all();
    });

    stderr_thread = std::thread([this]() {
        char tmp[4096];
        for (;;) {
            DWORD n = 0;
            const BOOL r = ::ReadFile(stderr_read, tmp, static_cast<DWORD>(sizeof(tmp)), &n, nullptr);
            if (!r || n == 0) break;
            std::lock_guard<std::mutex> lk(state_mtx);
            append_stderr_locked(std::string_view(tmp, n));
        }
    });
    return true;
#else
    int in_pipe[2]{-1, -1};
    int out_pipe[2]{-1, -1};
    int err_pipe[2]{-1, -1};
    if (::pipe(in_pipe) != 0 || ::pipe(out_pipe) != 0 || ::pipe(err_pipe) != 0) {
        if (in_pipe[0] >= 0) ::close(in_pipe[0]);
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        if (out_pipe[0] >= 0) ::close(out_pipe[0]);
        if (out_pipe[1] >= 0) ::close(out_pipe[1]);
        if (err_pipe[0] >= 0) ::close(err_pipe[0]);
        if (err_pipe[1] >= 0) ::close(err_pipe[1]);
        out_error = "创建 MCP POSIX 管道失败。";
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        ::close(err_pipe[0]); ::close(err_pipe[1]);
        out_error = "fork MCP 子进程失败。";
        return false;
    }
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::dup2(err_pipe[1], STDERR_FILENO);
        ::close(in_pipe[0]); ::close(in_pipe[1]);
        ::close(out_pipe[0]); ::close(out_pipe[1]);
        ::close(err_pipe[0]); ::close(err_pipe[1]);
        if (!effective_cwd.empty()) {
            (void)::chdir(effective_cwd.c_str());
        }
        for (const auto& [k, v] : config.env) {
            ::setenv(k.c_str(), v.c_str(), 1);
        }
        std::vector<char*> argv;
        argv.reserve(config.args.size() + 2);
        argv.push_back(const_cast<char*>(config.command.c_str()));
        for (const auto& a : config.args) argv.push_back(const_cast<char*>(a.c_str()));
        argv.push_back(nullptr);
        ::execvp(config.command.c_str(), argv.data());
        ::_exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    ::close(err_pipe[1]);
    child_pid = pid;
    stdin_fd = in_pipe[1];
    stdout_fd = out_pipe[0];
    stderr_fd = err_pipe[0];
    {
        std::lock_guard<std::mutex> lk(state_mtx);
        alive = true;
    }

    stdout_thread = std::thread([this]() {
        std::string buf;
        char tmp[8192];
        for (;;) {
            const ssize_t n = ::read(stdout_fd, tmp, sizeof(tmp));
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            buf.append(tmp, static_cast<size_t>(n));
            consume_stdout_buffer(buf);
        }
        {
            std::lock_guard<std::mutex> lk(state_mtx);
            reader_eof = true;
            alive = false;
        }
        cv.notify_all();
    });

    stderr_thread = std::thread([this]() {
        char tmp[4096];
        for (;;) {
            const ssize_t n = ::read(stderr_fd, tmp, sizeof(tmp));
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            std::lock_guard<std::mutex> lk(state_mtx);
            append_stderr_locked(std::string_view(tmp, static_cast<size_t>(n)));
        }
    });
    return true;
#endif
}

void AiMcpManager::ServerRuntime::stop() {
#ifdef _WIN32
    {
        std::lock_guard<std::mutex> lk(write_mtx);
        if (stdin_write) {
            ::CloseHandle(stdin_write);
            stdin_write = nullptr;
        }
    }
    if (proc_handle) {
        if (::WaitForSingleObject(proc_handle, 150) == WAIT_TIMEOUT) {
            ::TerminateProcess(proc_handle, 1);
            ::WaitForSingleObject(proc_handle, 500);
        }
        ::CloseHandle(proc_handle);
        proc_handle = nullptr;
    }
    if (job_handle) {
        ::CloseHandle(job_handle);
        job_handle = nullptr;
    }
    if (stdout_read) {
        ::CancelIoEx(stdout_read, nullptr);
        ::CloseHandle(stdout_read);
        stdout_read = nullptr;
    }
    if (stderr_read) {
        ::CancelIoEx(stderr_read, nullptr);
        ::CloseHandle(stderr_read);
        stderr_read = nullptr;
    }
#else
    {
        std::lock_guard<std::mutex> lk(write_mtx);
        if (stdin_fd >= 0) {
            ::close(stdin_fd);
            stdin_fd = -1;
        }
    }
    if (child_pid > 0) {
        ::kill(child_pid, SIGTERM);
        int status = 0;
        bool exited = false;
        for (int i = 0; i < 10; ++i) {
            if (::waitpid(child_pid, &status, WNOHANG) == child_pid) {
                exited = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }
        if (!exited) {
            ::kill(child_pid, SIGKILL);
            (void)::waitpid(child_pid, &status, 0);
        }
        child_pid = -1;
    }
    if (stdout_fd >= 0) {
        ::close(stdout_fd);
        stdout_fd = -1;
    }
    if (stderr_fd >= 0) {
        ::close(stderr_fd);
        stderr_fd = -1;
    }
#endif
    if (stdout_thread.joinable()) stdout_thread.join();
    if (stderr_thread.joinable()) stderr_thread.join();
    {
        std::lock_guard<std::mutex> lk(state_mtx);
        alive = false;
        reader_eof = true;
    }
    cv.notify_all();
}

bool AiMcpManager::ServerRuntime::send_notification(std::string_view method, std::string_view params_json) {
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return false;
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_str(mdoc.get(), root, "jsonrpc", "2.0");
    yyjson_mut_obj_add_strncpy(mdoc.get(), root, "method", method.data(), method.size());
    if (!params_json.empty()) {
        DocPtr pdoc(yyjson_read(params_json.data(), params_json.size(), 0), &yyjson_doc_free);
        if (pdoc && yyjson_doc_get_root(pdoc.get())) {
            yyjson_mut_val* pval = yyjson_val_mut_copy(mdoc.get(), yyjson_doc_get_root(pdoc.get()));
            yyjson_mut_obj_add_val(mdoc.get(), root, "params", pval);
        }
    }
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) return false;
    std::string line(raw, len);
    std::free(raw);
    line.push_back('\n');
    return write_all(line);
}

bool AiMcpManager::ServerRuntime::send_request(std::string_view method,
                  std::string_view params_json,
                  int32_t timeout_ms,
                  std::string& out_response_json,
                  std::string& out_error,
                  std::atomic<bool>* cancel) {
    out_response_json.clear();
    out_error.clear();
    if (cancel && cancel->load()) {
        out_error = "已取消 MCP 请求。";
        return false;
    }

    int64_t req_id = 0;
    {
        std::lock_guard<std::mutex> lk(state_mtx);
        if (!alive || reader_eof) {
            out_error = "MCP 子进程已退出。";
            return false;
        }
        req_id = next_req_id++;
    }

    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) {
        out_error = "构造 MCP JSON-RPC 请求失败。";
        return false;
    }
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_str(mdoc.get(), root, "jsonrpc", "2.0");
    yyjson_mut_obj_add_sint(mdoc.get(), root, "id", req_id);
    yyjson_mut_obj_add_strncpy(mdoc.get(), root, "method", method.data(), method.size());
    if (!params_json.empty()) {
        DocPtr pdoc(yyjson_read(params_json.data(), params_json.size(), 0), &yyjson_doc_free);
        if (pdoc && yyjson_doc_get_root(pdoc.get())) {
            yyjson_mut_val* pval = yyjson_val_mut_copy(mdoc.get(), yyjson_doc_get_root(pdoc.get()));
            yyjson_mut_obj_add_val(mdoc.get(), root, "params", pval);
        } else {
            yyjson_mut_obj_add_obj(mdoc.get(), root, "params");
        }
    } else {
        yyjson_mut_obj_add_obj(mdoc.get(), root, "params");
    }

    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) {
        out_error = "序列化 MCP 请求失败。";
        return false;
    }
    std::string line(raw, len);
    std::free(raw);
    line.push_back('\n');

    if (!write_all(line)) {
        out_error = "向 MCP 服务写入请求失败（管道已关闭）。";
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(std::clamp(timeout_ms, 2000, 180000));
    std::unique_lock<std::mutex> lk(state_mtx);
    for (;;) {
        if (auto it = responses.find(req_id); it != responses.end()) {
            out_response_json = std::move(it->second);
            responses.erase(it);
            return true;
        }
        if (cancel && cancel->load()) {
            out_error = "已取消 MCP 请求。";
            return false;
        }
        if (reader_eof || !alive) {
            lk.unlock();
            const std::string err_tail = get_stderr_summary();
            out_error = "MCP 服务进程意外退出" + (err_tail.empty() ? "。" : ("：" + err_tail));
            return false;
        }
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            out_error = "MCP 请求超时（" + std::to_string(timeout_ms) + "ms）。";
            return false;
        }
        const auto wait_until = std::min(deadline, now + std::chrono::milliseconds(30));
        cv.wait_until(lk, wait_until);
    }
}

} // namespace easycore_ide::core
