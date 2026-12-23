#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <cwchar>
#include <windows.h>
#elif defined(__linux__)
#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char** environ;
#endif

// 命令 65「设置桌面墙纸」

namespace {

#if defined(__linux__)
bool spawn_and_wait(const char* prog, const std::vector<std::string>& args) noexcept {
    try {
        std::vector<std::string> owned;
        owned.reserve(args.size() + 1u);
        owned.emplace_back(prog);
        for (const auto& a : args) {
            owned.push_back(a);
        }
        std::vector<char*> argv;
        argv.reserve(owned.size() + 1u);
        for (auto& s : owned) {
            argv.push_back(s.data());
        }
        argv.push_back(nullptr);

        posix_spawn_file_actions_t actions;
        bool hasActions = (::posix_spawn_file_actions_init(&actions) == 0);
        if (hasActions) {
            ::posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
            ::posix_spawn_file_actions_addopen(&actions, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
        }

        pid_t pid = 0;
        const int rc = ::posix_spawnp(
            &pid, prog, hasActions ? &actions : nullptr, nullptr, argv.data(), environ);
        if (hasActions) {
            ::posix_spawn_file_actions_destroy(&actions);
        }
        if (rc != 0) {
            return false;
        }

        int status = 0;
        while (::waitpid(pid, &status, 0) == -1) {
            if (errno != EINTR) {
                return false;
            }
        }
        return WIFEXITED(status) && WEXITSTATUS(status) == 0;
    } catch (...) {
        return false;
    }
}

std::string path_to_file_uri(std::string_view absPath) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string uri = "file://";
    uri.reserve(7u + absPath.size() * 2u);
    for (unsigned char ch : absPath) {
        const bool safe =
            (ch >= 'A' && ch <= 'Z') ||
            (ch >= 'a' && ch <= 'z') ||
            (ch >= '0' && ch <= '9') ||
            ch == '/' || ch == '-' || ch == '_' || ch == '.' || ch == '~';
        if (safe) {
            uri.push_back(static_cast<char>(ch));
        } else {
            uri.push_back('%');
            uri.push_back(kHex[(ch >> 4) & 0x0Fu]);
            uri.push_back(kHex[ch & 0x0Fu]);
        }
    }
    return uri;
}
#endif

bool fnSetDeskWallPaper([[maybe_unused]] std::string_view 文件名,
                        [[maybe_unused]] std::optional<std::int32_t> 样式) {
    const std::int32_t rawStyle = 样式.value_or(0);
    const std::int32_t style = (rawStyle >= 0 && rawStyle <= 2) ? rawStyle : 0;

#if defined(_WIN32)
    if (文件名.empty()) {
        wchar_t emptyPath[] = L"";
        return ::SystemParametersInfoW(
            SPI_SETDESKWALLPAPER, 0, emptyPath, SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != 0;
    }

    std::error_code ec;
    std::filesystem::path filePath = edk::os::to_path(文件名);
    if (!std::filesystem::is_regular_file(filePath, ec)) {
        return false;
    }
    std::filesystem::path absPath = std::filesystem::absolute(filePath, ec);
    if (ec || absPath.empty()) {
        absPath = filePath;
    }
    absPath.make_preferred();

    const wchar_t* wallpaperStyle = L"0";
    const wchar_t* tileWallpaper = L"0";
    if (style == 1) {
        wallpaperStyle = L"0";
        tileWallpaper = L"1";
    } else if (style == 2) {
        wallpaperStyle = L"2";
        tileWallpaper = L"0";
    }

    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", 0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS) {
        const DWORD styleBytes = static_cast<DWORD>((std::wcslen(wallpaperStyle) + 1u) * sizeof(wchar_t));
        const DWORD tileBytes = static_cast<DWORD>((std::wcslen(tileWallpaper) + 1u) * sizeof(wchar_t));
        ::RegSetValueExW(hKey, L"WallpaperStyle", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(wallpaperStyle), styleBytes);
        ::RegSetValueExW(hKey, L"TileWallpaper", 0, REG_SZ,
            reinterpret_cast<const BYTE*>(tileWallpaper), tileBytes);
        ::RegCloseKey(hKey);
    }

    std::wstring wpath = absPath.wstring();
    return ::SystemParametersInfoW(
        SPI_SETDESKWALLPAPER, 0, wpath.data(), SPIF_UPDATEINIFILE | SPIF_SENDCHANGE) != 0;

#elif defined(__linux__)
    if (文件名.empty()) {
        const bool ok1 = spawn_and_wait("gsettings",
            {"set", "org.gnome.desktop.background", "picture-uri", ""});
        (void)spawn_and_wait("gsettings",
            {"set", "org.gnome.desktop.background", "picture-uri-dark", ""});
        const bool ok2 = spawn_and_wait("gsettings",
            {"set", "org.gnome.desktop.background", "picture-options", "none"});
        return ok1 || ok2;
    }

    std::error_code ec;
    std::filesystem::path filePath = edk::os::to_path(文件名);
    if (!std::filesystem::is_regular_file(filePath, ec)) {
        return false;
    }
    std::filesystem::path absPath = std::filesystem::absolute(filePath, ec);
    if (ec || absPath.empty()) {
        absPath = filePath;
    }
    absPath.make_preferred();

    const std::string absStr = absPath.string();
    const std::string uri = path_to_file_uri(absStr);

    const char* gsettingsOpt = "centered";
    const char* fehOpt = "--bg-center";
    if (style == 1) {
        gsettingsOpt = "wallpaper";
        fehOpt = "--bg-tile";
    } else if (style == 2) {
        gsettingsOpt = "stretched";
        fehOpt = "--bg-scale";
    }

    (void)spawn_and_wait("gsettings",
        {"set", "org.gnome.desktop.background", "picture-options", gsettingsOpt});
    if (spawn_and_wait("gsettings",
            {"set", "org.gnome.desktop.background", "picture-uri", uri})) {
        (void)spawn_and_wait("gsettings",
            {"set", "org.gnome.desktop.background", "picture-uri-dark", uri});
        return true;
    }

    return spawn_and_wait("feh", {fehOpt, absStr});

#else
    (void)style;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 65, eapi_fnSetDeskWallPaper, fnSetDeskWallPaper,
    (edk::command_desc{"设置桌面墙纸", "SetDeskWallPaper",
        "成功返回真；失败返回假。", 3, edk::cmd_state_cross()}),
    edk::arg("文件名", "墙纸文件名（bmp格式）。将文件名置为空可以取消墙纸。"),
    edk::arg("样式", "墙纸样式，可以为以下常量值之一：0、#接口常量.居中；1、#接口常量.平铺；2、#接口常量.拉伸。"))
