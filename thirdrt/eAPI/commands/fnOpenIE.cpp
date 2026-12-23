#include "../library.hpp"

#include <cctype>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <shellapi.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
extern char** environ;
#endif

// 命令 56「打开指定网址」

namespace {

std::string_view trim_spaces(std::string_view sv) noexcept {
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.front()))) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && std::isspace(static_cast<unsigned char>(sv.back()))) {
        sv.remove_suffix(1);
    }
    return sv;
}

void fnOpenIE(std::optional<std::string_view> urlOpt) {
    if (!urlOpt.has_value()) {
        return;
    }
    const std::string_view url = trim_spaces(*urlOpt);
    if (url.empty()) {
        return;
    }

#if defined(_WIN32)
    const std::wstring urlW = edk::os::to_wide(url);
    if (urlW.empty()) {
        return;
    }
    ::ShellExecuteW(nullptr, L"open", urlW.c_str(), nullptr, nullptr, SW_SHOWNORMAL);

#elif defined(__linux__)
    std::string urlStr(url);
    char prog[] = "xdg-open";
    char* argv[] = { prog, urlStr.data(), nullptr };

    posix_spawn_file_actions_t actions{};
    const bool hasActions = (::posix_spawn_file_actions_init(&actions) == 0);
    if (hasActions) {
        ::posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
        ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
        ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    }

    pid_t pid = 0;
    const int rc = ::posix_spawnp(
        &pid, "xdg-open", hasActions ? &actions : nullptr, nullptr, argv, environ);
    if (hasActions) {
        ::posix_spawn_file_actions_destroy(&actions);
    }

    if (rc == 0 && pid > 0) {
        try {
            std::thread([pid]() noexcept {
                int status = 0;
                while (::waitpid(pid, &status, 0) == -1 && errno == EINTR) {
                }
            }).detach();
        } catch (...) {
        }
    }
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 56, eapi_fnOpenIE, fnOpenIE,
    (edk::command_desc{"打开指定网址", "OpenURL",
        "用系统默认浏览器打开指定的网址。", 3, edk::cmd_state_cross()}),
    edk::arg("网址"))
