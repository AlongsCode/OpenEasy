#include "../library.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <shlobj.h>
#elif defined(__linux__)
#include <cerrno>
#include <cstdlib>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

// 命令 30「删除字体」

namespace {

namespace fs = std::filesystem;

#if defined(_WIN32)

fs::path getUserFontDirWin() noexcept {
    PWSTR localAppData = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData)) ||
        !localAppData) {
        return {};
    }
    fs::path dir;
    try {
        dir = fs::path(localAppData) / L"Microsoft" / L"Windows" / L"Fonts";
    } catch (...) {
        dir.clear();
    }
    ::CoTaskMemFree(localAppData);
    return dir;
}

fs::path getSystemFontDirWin() noexcept {
    PWSTR fontsDir = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_Fonts, KF_FLAG_DEFAULT, nullptr, &fontsDir)) ||
        !fontsDir) {
        return {};
    }
    fs::path dir;
    try {
        dir = fs::path(fontsDir);
    } catch (...) {
        dir.clear();
    }
    ::CoTaskMemFree(fontsDir);
    return dir;
}

#elif defined(__linux__)

fs::path getUserFontDirLinux() noexcept {
    try {
        if (const char* xdgData = std::getenv("XDG_DATA_HOME"); xdgData && xdgData[0] != '\0') {
            return fs::path(xdgData) / "fonts";
        }
        if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
            return fs::path(home) / ".local" / "share" / "fonts";
        }
    } catch (...) {
    }
    return {};
}

bool refreshFontCacheLinux(const fs::path& fontDir) noexcept {
    std::string dirStr;
    try {
        dirStr = fontDir.string();
    } catch (...) {
        return false;
    }

    char arg0[] = "fc-cache";
    char arg1[] = "-f";
    char* argv[] = { arg0, arg1, dirStr.data(), nullptr };

    pid_t pid = 0;
    const int spawnErr = ::posix_spawnp(&pid, "fc-cache", nullptr, nullptr, argv, environ);
    if (spawnErr != 0) {
        return false;
    }

    int status = 0;
    while (::waitpid(pid, &status, 0) == -1) {
        if (errno != EINTR) {
            return false;
        }
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

#endif

bool fnRemoveFont(std::string_view 字体文件名) {
    if (字体文件名.empty()) {
        return false;
    }

    fs::path inputPath;
    try {
        inputPath = edk::os::to_path(字体文件名);
    } catch (...) {
        return false;
    }

#if defined(_WIN32)
    std::vector<fs::path> candidates;
    candidates.push_back(inputPath);

    const fs::path fileName = inputPath.filename();
    if (!fileName.empty()) {
        if (const fs::path userDir = getUserFontDirWin(); !userDir.empty()) {
            candidates.push_back(userDir / fileName);
        }
        if (const fs::path sysDir = getSystemFontDirWin(); !sysDir.empty()) {
            candidates.push_back(sysDir / fileName);
        }
    }

    bool removed = false;
    for (const auto& candidate : candidates) {
        if (::RemoveFontResourceW(candidate.c_str()) != 0) {
            removed = true;
            break;
        }
    }

    if (removed) {
        DWORD_PTR dwResult = 0;
        ::SendMessageTimeoutW(
            HWND_BROADCAST,
            WM_FONTCHANGE,
            0,
            0,
            SMTO_ABORTIFHUNG | SMTO_NORMAL,
            1000,
            &dwResult);
    }
    return removed;

#elif defined(__linux__)
    std::error_code ec;
    const fs::path fileName = inputPath.filename();
    if (fileName.empty()) {
        return false;
    }

    std::vector<fs::path> fontDirs;
    if (const fs::path userDir = getUserFontDirLinux(); !userDir.empty()) {
        fontDirs.push_back(userDir);
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        fontDirs.push_back(fs::path(home) / ".fonts");
    }

    for (const auto& dir : fontDirs) {
        const fs::path target = dir / fileName;
        if (fs::is_regular_file(target, ec)) {
            ec.clear();
            if (fs::remove(target, ec)) {
                (void)refreshFontCacheLinux(dir);
                return true;
            }
        }
        ec.clear();
    }

    if (inputPath.is_absolute() && fs::is_regular_file(inputPath, ec)) {
        ec.clear();
        const fs::path parentDir = inputPath.parent_path();
        if (fs::remove(inputPath, ec)) {
            if (!parentDir.empty()) {
                (void)refreshFontCacheLinux(parentDir);
            }
            return true;
        }
    }
    return false;

#else
    (void)inputPath;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 30, eapi_fnRemoveFont, fnRemoveFont,
    (edk::command_desc{"删除字体", "RemoveFont",
        "从Windows系统中删除一种字体资源。如删除的字体目前正由其他应用程序使用，则并不将其立即删除。成功返回真；失败返回假。", 1,
        edk::cmd_state_cross()}),
    edk::arg("字体文件名", "字体资源文件的文件名。可以是.FON，.FNT，.TTF或.FOT文件。"))
