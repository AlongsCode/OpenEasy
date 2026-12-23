#include "../library.hpp"

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <shellapi.h>
#elif defined(__linux__)
#include <cerrno>
#include <spawn.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
extern char** environ;
#endif

// 命令 48「撰写邮件」

namespace {

bool starts_with_mailto_icase(std::string_view sv) noexcept {
    constexpr std::string_view prefix = "mailto:";
    if (sv.size() < prefix.size()) {
        return false;
    }
    for (std::size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(sv[i])) != prefix[i]) {
            return false;
        }
    }
    return true;
}

void fnRunEmailAddr(std::string_view Email地址) {
    std::string target;
    if (starts_with_mailto_icase(Email地址)) {
        target.assign(Email地址);
    } else {
        target.reserve(7 + Email地址.size());
        target.append("mailto:");
        target.append(Email地址);
    }

#if defined(_WIN32)
    const std::wstring wideTarget = edk::os::to_wide(target);
    if (!wideTarget.empty()) {
        ::ShellExecuteW(nullptr, L"open", wideTarget.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

#elif defined(__linux__)
    char prog[] = "xdg-open";
    char* argv[] = { prog, target.data(), nullptr };
    pid_t pid = 0;
    if (::posix_spawnp(&pid, "xdg-open", nullptr, nullptr, argv, environ) == 0 && pid > 0) {
        try {
            std::thread([pid]() noexcept {
                int status = 0;
                while (::waitpid(pid, &status, 0) == -1 && errno == EINTR) {
                }
            }).detach();
        } catch (...) {
        }
    }

#else
    (void)target;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 48, eapi_fnRunEmailAddr, fnRunEmailAddr,
    (edk::command_desc{"撰写邮件", "RunEmailAddr",
        "", 2,
        edk::cmd_state_cross()}),
    edk::arg("Email地址"))
