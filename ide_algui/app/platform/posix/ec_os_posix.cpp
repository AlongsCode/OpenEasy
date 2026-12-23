#include "../ec_os_platform.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <iconv.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

const char* iconv_name_of(ec_charset charset) {
    switch (charset) {
        case EC_CHARSET_GBK:  return "GB18030";
        case EC_CHARSET_BIG5: return "BIG5";
        case EC_CHARSET_SJIS: return "SHIFT_JIS";
        case EC_CHARSET_UTF8: return "UTF-8";
        default:              return "UTF-8";
    }
}

size_t run_iconv(const char* from, const char* to,
                 const char* src, size_t src_len,
                 char* out_buf, size_t out_cap) {
    iconv_t cd = iconv_open(to, from);
    if (cd == reinterpret_cast<iconv_t>(-1)) return 0;
    std::string tmp;
    tmp.resize(src_len * 4 + 16);
    char* in_p = const_cast<char*>(src);
    size_t in_left = src_len;
    char* out_p = tmp.data();
    size_t out_left = tmp.size();
    while (in_left > 0) {
        const size_t r = iconv(cd, &in_p, &in_left, &out_p, &out_left);
        if (r == static_cast<size_t>(-1)) {
            if (errno == E2BIG) {
                const size_t used = static_cast<size_t>(out_p - tmp.data());
                tmp.resize(tmp.size() * 2);
                out_p = tmp.data() + used;
                out_left = tmp.size() - used;
            } else {
                ++in_p;
                --in_left;
                if (out_left > 0) {
                    *out_p++ = '?';
                    --out_left;
                }
            }
        }
    }
    iconv_close(cd);
    const size_t produced = static_cast<size_t>(out_p - tmp.data());
    if (out_buf && out_cap > produced) {
        std::memcpy(out_buf, tmp.data(), produced);
        out_buf[produced] = '\0';
    }
    return produced;
}

size_t write_string_result(const std::string& src, char* out_buf, size_t out_cap) {
    if (out_buf && out_cap > src.size()) {
        if (!src.empty()) std::memcpy(out_buf, src.data(), src.size());
        out_buf[src.size()] = '\0';
    }
    return src.size();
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
    return run_iconv(iconv_name_of(charset), "UTF-8", src, src_len, out_buf, out_cap);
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
    return run_iconv("UTF-8", iconv_name_of(charset), utf8, utf8_len, out_buf, out_cap);
}

struct ec_dynlib {
    void* handle = nullptr;
};

extern "C" ec_dynlib* ec_dynlib_open(const char* path_utf8, char* err_buf, size_t err_cap) {
    if (!path_utf8 || !path_utf8[0]) return nullptr;
    void* h = dlopen(path_utf8, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        if (err_buf && err_cap > 0) {
            const char* e = dlerror();
            std::snprintf(err_buf, err_cap, "%s", e ? e : "dlopen failed");
        }
        return nullptr;
    }
    auto* lib = new ec_dynlib{};
    lib->handle = h;
    return lib;
}

extern "C" void* ec_dynlib_sym(ec_dynlib* lib, const char* symbol_name) {
    if (!lib || !lib->handle || !symbol_name) return nullptr;
    return dlsym(lib->handle, symbol_name);
}

extern "C" void ec_dynlib_close(ec_dynlib* lib) {
    if (!lib) return;
    if (lib->handle) dlclose(lib->handle);
    delete lib;
}

extern "C" size_t ec_executable_dir(char* out_buf, size_t out_cap) {
    std::string path;
#ifdef __APPLE__
    uint32_t sz = 0;
    _NSGetExecutablePath(nullptr, &sz);
    if (sz > 0) {
        path.resize(sz);
        if (_NSGetExecutablePath(path.data(), &sz) == 0) {
            path.resize(std::strlen(path.c_str()));
        } else {
            path.clear();
        }
    }
#else
    char buf[PATH_MAX]{};
    const ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) path.assign(buf, static_cast<size_t>(n));
#endif
    if (path.empty()) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) path.resize(slash);
    return write_string_result(path, out_buf, out_cap);
}

extern "C" size_t ec_env_get(const char* name_utf8, char* out_buf, size_t out_cap) {
    if (!name_utf8 || !name_utf8[0]) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    const char* val = std::getenv(name_utf8);
    if (!val) {
        if (out_buf && out_cap > 0) out_buf[0] = '\0';
        return 0;
    }
    return write_string_result(std::string(val), out_buf, out_cap);
}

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

    int pipefd[2]{-1, -1};
    if (pipe(pipefd) != 0) return 0;

    std::vector<char*> args;
    args.push_back(const_cast<char*>(exe_utf8));
    if (argv_utf8) {
        for (size_t i = 0; argv_utf8[i] != nullptr; ++i) {
            args.push_back(const_cast<char*>(argv_utf8[i]));
        }
    }
    args.push_back(nullptr);

    auto make_cloexec_pipe = [](int fds[2]) -> bool {
#if defined(__linux__) && defined(_GNU_SOURCE)
        if (pipe2(fds, O_CLOEXEC) == 0) return true;
        if (errno != ENOSYS) return false;
#endif
        if (pipe(fds) != 0) return false;
        if (fcntl(fds[0], F_SETFD, FD_CLOEXEC) != 0 ||
            fcntl(fds[1], F_SETFD, FD_CLOEXEC) != 0) {
            close(fds[0]);
            close(fds[1]);
            fds[0] = fds[1] = -1;
            return false;
        }
        return true;
    };

    int input[2]{-1, -1};
    if (stdin_utf8 && *stdin_utf8) {
        const auto n = std::strlen(stdin_utf8);
        bool ok_in = (n <= 4096) && make_cloexec_pipe(input);
        if (ok_in && fpathconf(input[1], _PC_PIPE_BUF) < static_cast<long>(n)) {
            ok_in = false;
        }
        size_t written = 0;
        while (ok_in && written < n) {
            const ssize_t w = write(input[1], stdin_utf8 + written, n - written);
            if (w > 0) {
                written += static_cast<size_t>(w);
            } else if (w < 0 && errno == EINTR) {
                continue;
            } else {
                ok_in = false;
            }
        }
        if (!ok_in) {
            if (input[0] >= 0) close(input[0]);
            if (input[1] >= 0) close(input[1]);
            close(pipefd[0]);
            close(pipefd[1]);
            return 0;
        }
        close(input[1]);
        input[1] = -1;
    }
    const pid_t pid = fork();
    if (pid != 0 && input[0] >= 0) close(input[0]);
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return 0;
    }
    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        dup2(pipefd[1], STDERR_FILENO);
        close(pipefd[1]);
        const int in = input[0] >= 0 ? input[0] : open("/dev/null", O_RDONLY);
        if (in < 0 || (in != STDIN_FILENO && dup2(in, STDIN_FILENO) < 0)) _exit(127);
        if (in != STDIN_FILENO) close(in);
        else (void)fcntl(STDIN_FILENO, F_SETFD, 0);
        if (cwd_utf8 && cwd_utf8[0]) {
            if (chdir(cwd_utf8) != 0) _exit(127);
        }
        execv(exe_utf8, args.data());
        _exit(127);
    }

    close(pipefd[1]);
    const int old_fl = fcntl(pipefd[0], F_GETFL, 0);
    if (old_fl >= 0) (void)fcntl(pipefd[0], F_SETFL, old_fl | O_NONBLOCK);

    using Clock = std::chrono::steady_clock;
    std::string pending;
    char buf[4096];
    bool reaped = false;
    int status = 0;
    bool eof = false;
    auto last_read = Clock::now();
    auto exit_at = last_read;
    bool stop_seen = false;
    bool term_sent = false;
    bool kill_sent = false;
    auto stop_at = last_read;

    auto flush_lines = [&](bool final_flush) {
        size_t start = 0;
        size_t nl = 0;
        while ((nl = pending.find('\n', start)) != std::string::npos) {
            std::string line = pending.substr(start, nl - start);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty() && on_line) on_line(line.c_str(), user);
            start = nl + 1;
        }
        pending.erase(0, start);
        if (final_flush && !pending.empty()) {
            if (pending.back() == '\r') pending.pop_back();
            if (!pending.empty() && on_line) on_line(pending.c_str(), user);
            pending.clear();
        }
    };

    for (;;) {
        if (!reaped) {
            const pid_t r = waitpid(pid, &status, WNOHANG);
            if (r == pid) {
                reaped = true;
                exit_at = Clock::now();
            }
        }
        if (!reaped && stop_file_utf8 && stop_file_utf8[0]) {
            struct stat st{};
            if (stat(stop_file_utf8, &st) == 0) {
                const auto now = Clock::now();
                if (!stop_seen) {
                    stop_seen = true;
                    stop_at = now;
                } else if (!term_sent && now - stop_at >= std::chrono::milliseconds(3000)) {
                    term_sent = true;
                    kill(pid, SIGTERM);
                } else if (!kill_sent && now - stop_at >= std::chrono::milliseconds(4000)) {
                    kill_sent = true;
                    kill(pid, SIGKILL);
                }
            }
        }
        if (!eof) {
            struct pollfd pfd{pipefd[0], POLLIN, 0};
            (void)poll(&pfd, 1, 50);
            for (;;) {
                const ssize_t got = read(pipefd[0], buf, sizeof(buf));
                if (got > 0) {
                    last_read = Clock::now();
                    pending.append(buf, static_cast<size_t>(got));
                    flush_lines(false);
                } else if (got == 0) {
                    eof = true;
                    break;
                } else {
                    if (errno == EINTR) continue;
                    if (errno != EAGAIN && errno != EWOULDBLOCK) eof = true;
                    break;
                }
            }
        } else if (!reaped) {
            usleep(20000);
        }
        if (reaped && (eof || Clock::now() - std::max(exit_at, last_read) >= std::chrono::milliseconds(200))) {
            break;
        }
    }
    flush_lines(true);
    close(pipefd[0]);

    if (!reaped) {
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
    if (out_exit_code) {
        if (WIFEXITED(status)) *out_exit_code = WEXITSTATUS(status);
        else if (WIFSIGNALED(status)) *out_exit_code = 128 + WTERMSIG(status);
        else *out_exit_code = 1;
    }
    return 1;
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
    const char* argv[3] = {"-c", command_utf8, nullptr};
    return ec_process_run_capture("/bin/sh", argv, cwd_utf8, on_line, user, out_exit_code);
}

struct ec_proc {
    pid_t pid = -1;
    bool  reaped = false;
};

extern "C" ec_proc* ec_process_spawn(const char* exe_utf8,
                                     const char* const* argv_utf8,
                                     const char* cwd_utf8,
                                     int32_t new_console) {
    (void)new_console;
    if (!exe_utf8 || !exe_utf8[0]) return nullptr;

    std::vector<char*> args;
    args.push_back(const_cast<char*>(exe_utf8));
    if (argv_utf8) {
        for (size_t i = 0; argv_utf8[i] != nullptr; ++i) {
            args.push_back(const_cast<char*>(argv_utf8[i]));
        }
    }
    args.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) return nullptr;
    if (pid == 0) {
        if (cwd_utf8 && cwd_utf8[0]) {
            if (chdir(cwd_utf8) != 0) _exit(127);
        }
        execv(exe_utf8, args.data());
        _exit(127);
    }
    auto* p = new ec_proc{};
    p->pid = pid;
    return p;
}

extern "C" int32_t ec_process_is_alive(ec_proc* proc) {
    if (!proc || proc->pid <= 0 || proc->reaped) return 0;
    int status = 0;
    const pid_t r = waitpid(proc->pid, &status, WNOHANG);
    if (r == 0) return 1;
    proc->reaped = true;
    return 0;
}

extern "C" int32_t ec_process_terminate(ec_proc* proc) {
    if (!proc || proc->pid <= 0 || proc->reaped) return 1;
    kill(proc->pid, SIGTERM);
    int status = 0;
    if (waitpid(proc->pid, &status, WNOHANG) == 0) {
        usleep(150000);
        if (waitpid(proc->pid, &status, WNOHANG) == 0) {
            kill(proc->pid, SIGKILL);
            waitpid(proc->pid, &status, 0);
        }
    }
    proc->reaped = true;
    return 1;
}

extern "C" void ec_process_close(ec_proc* proc) {
    if (!proc) return;
    if (proc->pid > 0 && !proc->reaped) {
        int status = 0;
        (void)waitpid(proc->pid, &status, WNOHANG);
    }
    delete proc;
}

extern "C" int32_t ec_open_in_file_manager(const char* path_utf8) {
    if (!path_utf8 || !path_utf8[0]) return 0;
    struct stat st{};
    if (stat(path_utf8, &st) != 0) return 0;
    std::string target(path_utf8);
    if (!S_ISDIR(st.st_mode)) {
        const size_t slash = target.find_last_of('/');
        target = (slash == std::string::npos) ? std::string(".") : (slash == 0 ? std::string("/") : target.substr(0, slash));
    }
    const pid_t pid = fork();
    if (pid < 0) return 0;
    if (pid == 0) {
        const pid_t grand = fork();
        if (grand == 0) {
            const int devnull = open("/dev/null", O_RDWR);
            if (devnull >= 0) {
                dup2(devnull, STDIN_FILENO);
                dup2(devnull, STDOUT_FILENO);
                dup2(devnull, STDERR_FILENO);
                close(devnull);
            }
            execlp("xdg-open", "xdg-open", target.c_str(), static_cast<char*>(nullptr));
            _exit(127);
        }
        _exit(0);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return 1;
}
