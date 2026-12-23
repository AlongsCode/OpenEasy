#pragma once

#include "ec_os_platform.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ec::platform {

inline std::string sha256_hex(std::string_view data) {
    char hex[65]{};
    ec_sha256_hex(reinterpret_cast<const uint8_t*>(data.data()), data.size(), hex);
    return std::string(hex);
}

inline std::string sha256_file_hex(const std::string& path_utf8) {
    char hex[65]{};
    if (!ec_sha256_file_hex(path_utf8.c_str(), hex)) return {};
    return std::string(hex);
}

inline std::string md5_hex(std::string_view data) {
    char hex[33]{};
    ec_md5_hex(reinterpret_cast<const uint8_t*>(data.data()), data.size(), hex);
    return std::string(hex);
}

inline std::string md5_file_hex(const std::string& path_utf8) {
    char hex[33]{};
    if (!ec_md5_file_hex(path_utf8.c_str(), hex)) return {};
    return std::string(hex);
}

inline std::string executable_dir() {
    const size_t need = ec_executable_dir(nullptr, 0);
    if (need == 0) return {};
    std::string out(need, '\0');
    const size_t wrote = ec_executable_dir(out.data(), out.size() + 1);
    out.resize(wrote);
    return out;
}

inline std::string env_get(const std::string& name_utf8) {
    if (name_utf8.empty()) return {};
    const size_t need = ec_env_get(name_utf8.c_str(), nullptr, 0);
    if (need == 0) return {};
    std::string out(need, '\0');
    const size_t wrote = ec_env_get(name_utf8.c_str(), out.data(), out.size() + 1);
    out.resize(wrote);
    return out;
}

inline bool run_process_capture(const std::string& exe_utf8,
                                const std::vector<std::string>& args_utf8,
                                const std::string& cwd_utf8,
                                const std::function<void(const std::string&)>& on_line,
                                int32_t& out_exit_code,
                                const std::string& stop_file_utf8 = {},
                                const std::string& stdin_utf8 = {}) {
    if (stdin_utf8.size() > 4096 || stdin_utf8.find('\0') != std::string::npos) return false;
    std::vector<const char*> argv;
    argv.reserve(args_utf8.size() + 1);
    for (const auto& a : args_utf8) argv.push_back(a.c_str());
    argv.push_back(nullptr);

    struct Trampoline {
        const std::function<void(const std::string&)>* cb = nullptr;
    } ctx{ on_line ? &on_line : nullptr };

    ec_process_line_fn thunk = [](const char* line, void* user) {
        auto* t = static_cast<Trampoline*>(user);
        if (t && t->cb && line) (*t->cb)(std::string(line));
    };

    return ec_process_run_capture_ex(
        exe_utf8.c_str(),
        argv.data(),
        cwd_utf8.empty() ? nullptr : cwd_utf8.c_str(),
        stop_file_utf8.empty() ? nullptr : stop_file_utf8.c_str(),
        stdin_utf8.empty() ? nullptr : stdin_utf8.c_str(),
        on_line ? thunk : nullptr,
        &ctx,
        &out_exit_code) != 0;
}

inline bool run_shell_capture(const std::string& command_utf8,
                              const std::string& cwd_utf8,
                              const std::function<void(const std::string&)>& on_line,
                              int32_t& out_exit_code) {
    struct Trampoline {
        const std::function<void(const std::string&)>* cb = nullptr;
    } ctx{ on_line ? &on_line : nullptr };

    ec_process_line_fn thunk = [](const char* line, void* user) {
        auto* t = static_cast<Trampoline*>(user);
        if (t && t->cb && line) (*t->cb)(std::string(line));
    };

    return ec_process_run_shell_capture(
        command_utf8.c_str(),
        cwd_utf8.empty() ? nullptr : cwd_utf8.c_str(),
        on_line ? thunk : nullptr,
        &ctx,
        &out_exit_code) != 0;
}

} // namespace ec::platform
