#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <winspool.h>
#elif defined(__linux__)
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

// 命令 87「设置默认打印机」

namespace {

bool fnSetPrinterName(std::string_view 打印机名称) {
    if (打印机名称.empty()) {
        return false;
    }

#if defined(_WIN32)
    const std::wstring wide = edk::os::to_wide(打印机名称);
    if (wide.empty()) {
        return false;
    }
    return ::SetDefaultPrinterW(wide.c_str()) != FALSE;

#elif defined(__linux__)
    std::string name(打印机名称);
    char arg0[] = "lpoptions";
    char arg1[] = "-d";
    char* argv[] = { arg0, arg1, name.data(), nullptr };

    pid_t pid = 0;
    if (::posix_spawnp(&pid, "lpoptions", nullptr, nullptr, argv, environ) != 0) {
        return false;
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            return false;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 87, eapi_fnSetPrinterName, fnSetPrinterName,
    (edk::command_desc{"设置默认打印机", "SetDefaultPrinter",
        "设置系统的默认打印机。", 1,
        edk::cmd_state_cross()}),
    edk::arg("打印机名称", "要设置为默认打印机的名称。"))
