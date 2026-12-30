#include "ide_core/ide_ai_mcp.hpp"

#include <yyjson.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <thread>
#include <unordered_set>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace easycore_ide::core {

namespace {

namespace fs = std::filesystem;

using DocPtr    = std::unique_ptr<yyjson_doc, decltype(&yyjson_doc_free)>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, decltype(&yyjson_mut_doc_free)>;

std::string trim_copy(std::string_view sv) {
    size_t b = 0, e = sv.size();
    while (b < e && std::isspace(static_cast<unsigned char>(sv[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(b, e - b));
}

std::string lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

uint32_t fnv1a_32(std::string_view s) noexcept {
    uint32_t h = 2166136261u;
    for (unsigned char c : s) {
        h ^= c;
        h *= 16777619u;
    }
    return h;
}

std::string sanitize_tool_ident_part(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char c : raw) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-') {
            out.push_back(static_cast<char>(c));
        } else if (!out.empty() && out.back() != '_') {
            out.push_back('_');
        }
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    while (!out.empty() && out.front() == '_') out.erase(out.begin());
    return out;
}

std::string make_mcp_error_json(std::string_view err, std::string_view server = {}, std::string_view tool = {}) {
    MutDocPtr mdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
    if (!mdoc) return R"({"ok":false,"error":"MCP 工具调用失败"})";
    yyjson_mut_val* root = yyjson_mut_obj(mdoc.get());
    yyjson_mut_doc_set_root(mdoc.get(), root);
    yyjson_mut_obj_add_bool(mdoc.get(), root, "ok", false);
    if (!server.empty()) yyjson_mut_obj_add_strncpy(mdoc.get(), root, "server", server.data(), server.size());
    if (!tool.empty()) yyjson_mut_obj_add_strncpy(mdoc.get(), root, "tool", tool.data(), tool.size());
    yyjson_mut_obj_add_strncpy(mdoc.get(), root, "error", err.data(), err.size());
    size_t len = 0;
    char* raw = yyjson_mut_write_opts(mdoc.get(), 0, nullptr, &len, nullptr);
    if (!raw) return R"({"ok":false,"error":"MCP 工具调用失败"})";
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::string serialize_json_val(yyjson_val* v) {
    if (!v) return "{}";
    size_t len = 0;
    char* raw = yyjson_val_write_opts(v, 0, nullptr, &len, nullptr);
    if (!raw) return "{}";
    std::string out(raw, len);
    std::free(raw);
    return out;
}

std::string make_server_fingerprint(const IdeAiMcpServerConfig& cfg, std::string_view effective_cwd) {
    std::string fp;
    fp.reserve(256);
    fp += cfg.id;
    fp.push_back('\x1f');
    fp += cfg.command;
    fp.push_back('\x1f');
    for (const auto& a : cfg.args) {
        fp += a;
        fp.push_back('\x1e');
    }
    fp.push_back('\x1f');
    for (const auto& [k, v] : cfg.env) {
        fp += k;
        fp.push_back('=');
        fp += v;
        fp.push_back('\x1e');
    }
    fp.push_back('\x1f');
    fp.append(effective_cwd);
    fp.push_back('\x1f');
    fp += std::to_string(cfg.timeout_ms);
    return fp;
}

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

std::string make_mcp_namespaced_tool_name(std::string_view server_id, std::string_view raw_tool_name) {
    std::string sid = normalize_ai_mcp_server_id(server_id);
    if (sid.empty()) sid = "srv";
    std::string tname = sanitize_tool_ident_part(raw_tool_name);
    if (tname.empty()) tname = "tool";

    std::string full = "mcp__" + sid + "__" + tname;
    if (full.size() <= 64u) return full;

    char hash_buf[16]{};
    const uint32_t h = fnv1a_32(std::string(server_id) + "\x1f" + std::string(raw_tool_name));
    std::snprintf(hash_buf, sizeof(hash_buf), "_%06x", h & 0xFFFFFFu);
    full.resize(64u - 7u);
    while (!full.empty() && full.back() == '_') full.pop_back();
    full += hash_buf;
    return full;
}

struct AiMcpManager::ServerRuntime {
    IdeAiMcpServerConfig config;
    std::string          effective_cwd;
    std::string          fingerprint;

#ifdef _WIN32
    HANDLE job_handle = nullptr;
    HANDLE proc_handle = nullptr;
    HANDLE stdin_write = nullptr;
    HANDLE stdout_read = nullptr;
    HANDLE stderr_read = nullptr;
#else
    pid_t child_pid = -1;
    int   stdin_fd = -1;
    int   stdout_fd = -1;
    int   stderr_fd = -1;
#endif

    std::mutex              write_mtx;
    std::mutex              state_mtx;
    std::condition_variable cv;
    bool                    alive = false;
    bool                    reader_eof = false;
    int64_t                 next_req_id = 1;
    std::unordered_map<int64_t, std::string> responses;
    std::string             stderr_tail;

    std::thread stdout_thread;
    std::thread stderr_thread;

    std::vector<AiToolDefinition>             cached_tools;
    std::vector<std::string>                  raw_tool_names;
    std::vector<std::pair<std::string, std::string>> ns_to_raw_pairs;

    ~ServerRuntime() { stop(); }

    void append_stderr_locked(std::string_view chunk) {
        constexpr size_t kMaxStderrTail = 4096;
        stderr_tail.append(chunk.data(), chunk.size());
        if (stderr_tail.size() > kMaxStderrTail) {
            stderr_tail.erase(0, stderr_tail.size() - kMaxStderrTail);
        }
    }

    std::string get_stderr_summary() {
        std::lock_guard<std::mutex> lk(state_mtx);
        std::string s = trim_copy(stderr_tail);
        if (s.size() > 360) s = s.substr(s.size() - 360);
        return s;
    }

    bool write_all(std::string_view data) {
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

    void handle_incoming_json_message(std::string_view msg_json) {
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
    void consume_stdout_buffer(std::string& buf) {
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

    bool start(std::string& out_error) {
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

    void stop() {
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

    bool send_notification(std::string_view method, std::string_view params_json = {}) {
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

    bool send_request(std::string_view method,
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

    bool initialize_and_discover(std::atomic<bool>* cancel, std::string& out_error) {
        cached_tools.clear();
        raw_tool_names.clear();
        ns_to_raw_pairs.clear();

        if (!start(out_error)) return false;

        const int32_t init_timeout = std::clamp(config.timeout_ms, 5000, 30000);
        std::string resp_json;
        const char* init_params =
            R"({"protocolVersion":"2024-11-05","capabilities":{},"clientInfo":{"name":"EasyLens-IDE","version":"0.2"}})";
        if (!send_request("initialize", init_params, init_timeout, resp_json, out_error, cancel)) {
            stop();
            return false;
        }
        {
            DocPtr rdoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
            yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
            if (!rroot || yyjson_obj_get(rroot, "error")) {
                yyjson_val* err_obj = rroot ? yyjson_obj_get(rroot, "error") : nullptr;
                yyjson_val* msg_v = (err_obj && yyjson_is_obj(err_obj)) ? yyjson_obj_get(err_obj, "message") : nullptr;
                out_error = (msg_v && yyjson_is_str(msg_v))
                    ? std::string("MCP initialize 失败：") + yyjson_get_str(msg_v)
                    : std::string("MCP initialize 返回错误响应。");
                stop();
                return false;
            }
        }
        (void)send_notification("notifications/initialized");

        std::string cursor;
        std::unordered_set<std::string> seen_ns;
        for (int page = 0; page < 16 && cached_tools.size() < 256u; ++page) {
            std::string list_params = "{}";
            if (!cursor.empty()) {
                MutDocPtr pdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
                if (pdoc) {
                    yyjson_mut_val* pr = yyjson_mut_obj(pdoc.get());
                    yyjson_mut_doc_set_root(pdoc.get(), pr);
                    yyjson_mut_obj_add_strncpy(pdoc.get(), pr, "cursor", cursor.data(), cursor.size());
                    if (char* s = yyjson_mut_write_opts(pdoc.get(), 0, nullptr, nullptr, nullptr)) {
                        list_params = s;
                        std::free(s);
                    }
                }
            }
            if (!send_request("tools/list", list_params, init_timeout, resp_json, out_error, cancel)) {
                stop();
                return false;
            }
            DocPtr ldoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
            yyjson_val* lroot = ldoc ? yyjson_doc_get_root(ldoc.get()) : nullptr;
            if (!lroot || !yyjson_is_obj(lroot)) {
                out_error = "MCP tools/list 返回无效 JSON。";
                stop();
                return false;
            }
            if (yyjson_val* err_obj = yyjson_obj_get(lroot, "error")) {
                yyjson_val* msg_v = yyjson_is_obj(err_obj) ? yyjson_obj_get(err_obj, "message") : nullptr;
                out_error = (msg_v && yyjson_is_str(msg_v))
                    ? std::string("MCP tools/list 失败：") + yyjson_get_str(msg_v)
                    : std::string("MCP tools/list 返回错误。");
                stop();
                return false;
            }
            yyjson_val* result = yyjson_obj_get(lroot, "result");
            yyjson_val* tools_arr = (result && yyjson_is_obj(result)) ? yyjson_obj_get(result, "tools") : nullptr;
            if (tools_arr && yyjson_is_arr(tools_arr)) {
                size_t i = 0, m = 0;
                yyjson_val* item = nullptr;
                yyjson_arr_foreach(tools_arr, i, m, item) {
                    if (!yyjson_is_obj(item)) continue;
                    yyjson_val* nv = yyjson_obj_get(item, "name");
                    if (!nv || !yyjson_is_str(nv)) continue;
                    const std::string raw_name(yyjson_get_str(nv), yyjson_get_len(nv));
                    if (raw_name.empty()) continue;

                    std::string ns_name = make_mcp_namespaced_tool_name(config.id, raw_name);
                    if (!seen_ns.insert(ns_name).second) continue;

                    std::string desc;
                    if (yyjson_val* dv = yyjson_obj_get(item, "description"); dv && yyjson_is_str(dv)) {
                        desc.assign(yyjson_get_str(dv), yyjson_get_len(dv));
                    }
                    std::string schema = R"({"type":"object","properties":{}})";
                    if (yyjson_val* sv = yyjson_obj_get(item, "inputSchema"); sv && yyjson_is_obj(sv)) {
                        schema = serialize_json_val(sv);
                    }

                    AiToolDefinition def;
                    def.name = ns_name;
                    def.description = "[MCP:" + config.id + "] " + (desc.empty() ? raw_name : desc);
                    def.parameters_json = std::move(schema);
                    cached_tools.push_back(std::move(def));
                    raw_tool_names.push_back(raw_name);
                    ns_to_raw_pairs.emplace_back(std::move(ns_name), raw_name);
                }
            }
            yyjson_val* next_cur = (result && yyjson_is_obj(result)) ? yyjson_obj_get(result, "nextCursor") : nullptr;
            if (next_cur && yyjson_is_str(next_cur) && yyjson_get_len(next_cur) > 0) {
                cursor.assign(yyjson_get_str(next_cur), yyjson_get_len(next_cur));
            } else {
                break;
            }
        }
        return true;
    }

    AiToolExecutionResult call_tool(std::string_view raw_tool_name,
                                    std::string_view arguments_json,
                                    std::vector<AiImageAttachment>& out_images,
                                    std::atomic<bool>* cancel) {
        AiToolExecutionResult res;

        // 构造 tools/call params JSON
        MutDocPtr pdoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        if (!pdoc) {
            res.result_json = make_mcp_error_json("构造 MCP 工具参数失败", config.id, raw_tool_name);
            return res;
        }
        yyjson_mut_val* proot = yyjson_mut_obj(pdoc.get());
        yyjson_mut_doc_set_root(pdoc.get(), proot);
        yyjson_mut_obj_add_strncpy(pdoc.get(), proot, "name", raw_tool_name.data(), raw_tool_name.size());

        const std::string arg_trim = trim_copy(arguments_json);
        if (!arg_trim.empty()) {
            DocPtr adoc(yyjson_read(arg_trim.data(), arg_trim.size(), 0), &yyjson_doc_free);
            if (adoc && yyjson_is_obj(yyjson_doc_get_root(adoc.get()))) {
                yyjson_mut_val* aval = yyjson_val_mut_copy(pdoc.get(), yyjson_doc_get_root(adoc.get()));
                yyjson_mut_obj_add_val(pdoc.get(), proot, "arguments", aval);
            } else {
                yyjson_mut_obj_add_obj(pdoc.get(), proot, "arguments");
            }
        } else {
            yyjson_mut_obj_add_obj(pdoc.get(), proot, "arguments");
        }

        size_t plen = 0;
        char* praw = yyjson_mut_write_opts(pdoc.get(), 0, nullptr, &plen, nullptr);
        if (!praw) {
            res.result_json = make_mcp_error_json("序列化 MCP 工具参数失败", config.id, raw_tool_name);
            return res;
        }
        std::string params_str(praw, plen);
        std::free(praw);

        std::string resp_json;
        std::string req_err;
        if (!send_request("tools/call", params_str, config.timeout_ms, resp_json, req_err, cancel)) {
            res.result_json = make_mcp_error_json(req_err, config.id, raw_tool_name);
            return res;
        }

        DocPtr rdoc(yyjson_read(resp_json.data(), resp_json.size(), 0), &yyjson_doc_free);
        yyjson_val* rroot = rdoc ? yyjson_doc_get_root(rdoc.get()) : nullptr;
        if (!rroot || !yyjson_is_obj(rroot)) {
            res.result_json = make_mcp_error_json("MCP tools/call 返回无效 JSON", config.id, raw_tool_name);
            return res;
        }
        if (yyjson_val* err_obj = yyjson_obj_get(rroot, "error")) {
            yyjson_val* msg_v = yyjson_is_obj(err_obj) ? yyjson_obj_get(err_obj, "message") : nullptr;
            const std::string emsg = (msg_v && yyjson_is_str(msg_v))
                ? std::string(yyjson_get_str(msg_v), yyjson_get_len(msg_v))
                : std::string("MCP 服务端返回错误");
            res.result_json = make_mcp_error_json(emsg, config.id, raw_tool_name);
            return res;
        }

        yyjson_val* result = yyjson_obj_get(rroot, "result");
        if (!result || !yyjson_is_obj(result)) {
            res.ok = true;
            res.result_json = R"({"ok":true,"content":""})";
            return res;
        }

        bool is_error = false;
        if (yyjson_val* ie = yyjson_obj_get(result, "isError"); ie && yyjson_is_bool(ie)) {
            is_error = yyjson_get_bool(ie);
        }

        std::string text_content;
        size_t img_count = 0;
        if (yyjson_val* content_arr = yyjson_obj_get(result, "content"); content_arr && yyjson_is_arr(content_arr)) {
            size_t i = 0, m = 0;
            yyjson_val* blk = nullptr;
            yyjson_arr_foreach(content_arr, i, m, blk) {
                if (!yyjson_is_obj(blk)) continue;
                yyjson_val* tv = yyjson_obj_get(blk, "type");
                const std::string btype = (tv && yyjson_is_str(tv))
                    ? std::string(yyjson_get_str(tv), yyjson_get_len(tv))
                    : std::string{};
                if (btype == "text") {
                    if (yyjson_val* tx = yyjson_obj_get(blk, "text"); tx && yyjson_is_str(tx)) {
                        if (!text_content.empty()) text_content.push_back('\n');
                        text_content.append(yyjson_get_str(tx), yyjson_get_len(tx));
                    }
                } else if (btype == "image") {
                    yyjson_val* dv = yyjson_obj_get(blk, "data");
                    yyjson_val* mv = yyjson_obj_get(blk, "mimeType");
                    if (dv && yyjson_is_str(dv) && yyjson_get_len(dv) > 0) {
                        AiImageAttachment img;
                        img.base64_data.assign(yyjson_get_str(dv), yyjson_get_len(dv));
                        img.mime_type = (mv && yyjson_is_str(mv) && yyjson_get_len(mv) > 0)
                            ? std::string(yyjson_get_str(mv), yyjson_get_len(mv))
                            : std::string("image/png");
                        img.label = "MCP:" + config.id + "/" + std::string(raw_tool_name);
                        out_images.push_back(std::move(img));
                        ++img_count;
                    }
                } else if (btype == "resource") {
                    if (yyjson_val* rsrc = yyjson_obj_get(blk, "resource"); rsrc && yyjson_is_obj(rsrc)) {
                        if (yyjson_val* rt = yyjson_obj_get(rsrc, "text"); rt && yyjson_is_str(rt)) {
                            if (!text_content.empty()) text_content.push_back('\n');
                            text_content.append(yyjson_get_str(rt), yyjson_get_len(rt));
                        } else if (yyjson_val* ru = yyjson_obj_get(rsrc, "uri"); ru && yyjson_is_str(ru)) {
                            if (!text_content.empty()) text_content.push_back('\n');
                            text_content += "[resource: ";
                            text_content.append(yyjson_get_str(ru), yyjson_get_len(ru));
                            text_content.push_back(']');
                        }
                    }
                }
            }
        } else if (yyjson_val* structured = yyjson_obj_get(result, "structuredContent"); structured) {
            text_content = serialize_json_val(structured);
        }

        res.ok = !is_error;
        MutDocPtr odoc(yyjson_mut_doc_new(nullptr), &yyjson_mut_doc_free);
        if (!odoc) {
            res.result_json = res.ok ? R"({"ok":true})" : R"({"ok":false,"error":"MCP 工具返回错误"})";
            return res;
        }
        yyjson_mut_val* oroot = yyjson_mut_obj(odoc.get());
        yyjson_mut_doc_set_root(odoc.get(), oroot);
        yyjson_mut_obj_add_bool(odoc.get(), oroot, "ok", res.ok);
        yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "server", config.id.data(), config.id.size());
        yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "tool", raw_tool_name.data(), raw_tool_name.size());
        if (is_error) {
            const std::string err_txt = text_content.empty() ? "MCP 工具报告执行错误" : text_content;
            yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "error", err_txt.data(), err_txt.size());
        } else {
            yyjson_mut_obj_add_strncpy(odoc.get(), oroot, "content", text_content.data(), text_content.size());
        }
        if (img_count > 0) {
            yyjson_mut_obj_add_uint(odoc.get(), oroot, "imageCount", static_cast<uint64_t>(img_count));
        }
        size_t olen = 0;
        char* oraw = yyjson_mut_write_opts(odoc.get(), 0, nullptr, &olen, nullptr);
        if (oraw) {
            res.result_json.assign(oraw, olen);
            std::free(oraw);
        }
        return res;
    }
};

AiMcpManager::AiMcpManager() = default;
AiMcpManager::~AiMcpManager() { shutdown(); }

void AiMcpManager::shutdown() {
    std::unordered_map<std::string, std::shared_ptr<ServerRuntime>> to_stop;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        to_stop.swap(servers_);
        tool_routes_.clear();
    }
    for (auto& [id, rt] : to_stop) {
        if (rt) rt->stop();
    }
}

std::vector<AiToolDefinition> AiMcpManager::sync_and_list_tools(
    const std::vector<IdeAiMcpServerConfig>& servers,
    std::string_view default_cwd_utf8,
    std::atomic<bool>* cancel,
    std::vector<AiMcpServerStatus>* out_statuses) {
    if (out_statuses) out_statuses->clear();

    std::unordered_set<std::string> wanted_ids;
    std::vector<std::shared_ptr<ServerRuntime>> stale_to_stop;
    std::vector<std::pair<IdeAiMcpServerConfig, std::string>> to_start;
    std::vector<std::shared_ptr<ServerRuntime>> reused;

    {
        std::lock_guard<std::mutex> lk(mtx_);
        for (const auto& raw_cfg : servers) {
            const std::string nid = normalize_ai_mcp_server_id(raw_cfg.id);
            if (nid.empty() || trim_copy(raw_cfg.command).empty()) continue;
            if (!raw_cfg.enabled) {
                if (out_statuses) {
                    AiMcpServerStatus st;
                    st.id = nid;
                    st.command = raw_cfg.command;
                    st.enabled = false;
                    out_statuses->push_back(std::move(st));
                }
                continue;
            }
            wanted_ids.insert(nid);
            IdeAiMcpServerConfig cfg = raw_cfg;
            cfg.id = nid;
            const std::string eff_cwd = !trim_copy(cfg.cwd).empty()
                ? trim_copy(cfg.cwd)
                : trim_copy(default_cwd_utf8);
            const std::string fp = make_server_fingerprint(cfg, eff_cwd);

            auto it = servers_.find(nid);
            if (it != servers_.end() && it->second && it->second->fingerprint == fp) {
                bool still_alive = false;
                {
                    std::lock_guard<std::mutex> slk(it->second->state_mtx);
                    still_alive = it->second->alive && !it->second->reader_eof;
                }
                if (still_alive) {
                    reused.push_back(it->second);
                    continue;
                }
                stale_to_stop.push_back(it->second);
                servers_.erase(it);
            } else if (it != servers_.end()) {
                stale_to_stop.push_back(it->second);
                servers_.erase(it);
            }
            to_start.emplace_back(std::move(cfg), eff_cwd);
        }

        // 移除配置中已删除或禁用的旧服务
        for (auto it = servers_.begin(); it != servers_.end(); ) {
            if (wanted_ids.find(it->first) == wanted_ids.end()) {
                stale_to_stop.push_back(it->second);
                it = servers_.erase(it);
            } else {
                ++it;
            }
        }
    }

    // 锁外安全关闭过期子进程
    for (auto& old_rt : stale_to_stop) {
        if (old_rt) old_rt->stop();
    }

    std::vector<AiToolDefinition> all_tools;
    std::unordered_map<std::string, RouteEntry> new_routes;

    auto collect_runtime = [&](const std::shared_ptr<ServerRuntime>& rt) {
        for (const auto& def : rt->cached_tools) {
            all_tools.push_back(def);
        }
        for (const auto& [ns_name, raw_name] : rt->ns_to_raw_pairs) {
            new_routes[ns_name] = {rt->config.id, raw_name};
        }
        if (out_statuses) {
            AiMcpServerStatus st;
            st.id = rt->config.id;
            st.command = rt->config.command;
            st.enabled = true;
            st.connected = true;
            st.tool_names = rt->raw_tool_names;
            out_statuses->push_back(std::move(st));
        }
    };

    for (const auto& rt : reused) collect_runtime(rt);

    for (auto& [cfg, eff_cwd] : to_start) {
        if (cancel && cancel->load()) break;
        auto rt = std::make_shared<ServerRuntime>();
        rt->config = cfg;
        rt->effective_cwd = eff_cwd;
        rt->fingerprint = make_server_fingerprint(cfg, eff_cwd);

        std::string init_err;
        if (rt->initialize_and_discover(cancel, init_err)) {
            collect_runtime(rt);
            std::lock_guard<std::mutex> lk(mtx_);
            servers_[cfg.id] = std::move(rt);
        } else if (out_statuses) {
            AiMcpServerStatus st;
            st.id = cfg.id;
            st.command = cfg.command;
            st.enabled = true;
            st.connected = false;
            st.error = init_err;
            out_statuses->push_back(std::move(st));
        }
    }

    {
        std::lock_guard<std::mutex> lk(mtx_);
        tool_routes_ = std::move(new_routes);
    }
    return all_tools;
}

std::vector<AiMcpServerStatus> AiMcpManager::probe_servers(
    const std::vector<IdeAiMcpServerConfig>& servers,
    std::string_view default_cwd_utf8,
    std::atomic<bool>* cancel) {
    AiMcpManager temp_mgr;
    std::vector<AiMcpServerStatus> statuses;
    (void)temp_mgr.sync_and_list_tools(servers, default_cwd_utf8, cancel, &statuses);
    temp_mgr.shutdown();
    return statuses;
}

AiToolExecutionResult AiMcpManager::execute_tool(std::string_view namespaced_name,
                                                 std::string_view arguments_json,
                                                 std::vector<AiImageAttachment>& out_images,
                                                 std::atomic<bool>* cancel) {
    std::shared_ptr<ServerRuntime> rt;
    RouteEntry route;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        auto rit = tool_routes_.find(std::string(namespaced_name));
        if (rit == tool_routes_.end()) {
            AiToolExecutionResult r;
            r.result_json = make_mcp_error_json("未找到对应的外部 MCP 工具：" + std::string(namespaced_name));
            return r;
        }
        route = rit->second;
        auto sit = servers_.find(route.server_id);
        if (sit != servers_.end()) rt = sit->second;
    }

    if (!rt) {
        AiToolExecutionResult r;
        r.result_json = make_mcp_error_json("MCP 服务未运行", route.server_id, route.raw_tool_name);
        return r;
    }

    // 若子进程意外崩溃，自动尝试重启并重新握手一次
    bool need_restart = false;
    {
        std::lock_guard<std::mutex> slk(rt->state_mtx);
        need_restart = !rt->alive || rt->reader_eof;
    }
    if (need_restart) {
        std::string re_err;
        if (!rt->initialize_and_discover(cancel, re_err)) {
            AiToolExecutionResult r;
            r.result_json = make_mcp_error_json("MCP 服务断线重连失败：" + re_err,
                                                route.server_id, route.raw_tool_name);
            return r;
        }
    }

    return rt->call_tool(route.raw_tool_name, arguments_json, out_images, cancel);
}

} // namespace easycore_ide::core
