#include "../library.hpp"

#include <filesystem>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <objbase.h>
#include <shlobj.h>
#elif defined(__linux__)
#include <cstdlib>
#endif

// 命令 83「取消自动运行」

namespace {

#if defined(_WIN32)

bool is_safe_filename_w(std::wstring_view name) noexcept {
    if (name.empty() || name == L"." || name == L".." || name.back() == L'.' || name.back() == L' ') {
        return false;
    }
    bool hasNonDotSpace = false;
    for (wchar_t ch : name) {
        if (ch < 0x20 || ch == L'\\' || ch == L'/' || ch == L':' || ch == L'*' ||
            ch == L'?' || ch == L'"' || ch == L'<' || ch == L'>' || ch == L'|') {
            return false;
        }
        if (ch != L'.' && ch != L' ') {
            hasNonDotSpace = true;
        }
    }
    return hasNonDotSpace;
}

bool ends_with_lnk_ci(std::wstring_view name) noexcept {
    if (name.size() < 4) {
        return false;
    }
    const std::wstring_view tail = name.substr(name.size() - 4);
    return tail[0] == L'.' &&
           (tail[1] == L'l' || tail[1] == L'L') &&
           (tail[2] == L'n' || tail[2] == L'N') &&
           (tail[3] == L'k' || tail[3] == L'K');
}

#elif defined(__linux__)

bool is_safe_desktop_name(std::string_view name) noexcept {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    for (char ch : name) {
        if (ch == '/' || ch == '\0' || ch == '\r' || ch == '\n') {
            return false;
        }
    }
    return true;
}

std::filesystem::path get_autostart_dir() {
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg && xdg[0] != '\0') {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) {
            return p.lexically_normal() / "autostart";
        }
    }
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        const std::filesystem::path p(home);
        if (p.is_absolute()) {
            return p.lexically_normal() / ".config" / "autostart";
        }
    }
    return {};
}

#endif

bool fnCancelAutoRun(std::string_view appName) {
    if (appName.empty()) {
        return false;
    }

#if defined(_WIN32)
    const std::wstring nameW = edk::os::to_wide(appName);
    if (nameW.empty()) {
        return false;
    }

    bool removed = false;

    // 1. 删除 HKCU Run 注册表项
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &hKey) == ERROR_SUCCESS && hKey) {
        if (::RegDeleteValueW(hKey, nameW.c_str()) == ERROR_SUCCESS) {
            removed = true;
        }
        ::RegCloseKey(hKey);
    }

    // 2. 删除启动文件夹中的 .lnk 快捷方式
    if (is_safe_filename_w(nameW)) {
        PWSTR startupRaw = nullptr;
        if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Startup, KF_FLAG_DEFAULT, nullptr, &startupRaw)) && startupRaw) {
            std::filesystem::path startupDir(startupRaw);
            ::CoTaskMemFree(startupRaw);

            std::wstring lnkFileName = nameW;
            if (!ends_with_lnk_ci(lnkFileName)) {
                lnkFileName += L".lnk";
            }
            const std::filesystem::path lnkPath = startupDir / lnkFileName;
            if (::DeleteFileW(lnkPath.c_str())) {
                removed = true;
                ::SHChangeNotify(SHCNE_DELETE | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, lnkPath.c_str(), nullptr);
                ::SHChangeNotify(SHCNE_UPDATEDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, startupDir.c_str(), nullptr);
            }
        }
    }

    return removed;

#elif defined(__linux__)
    if (!is_safe_desktop_name(appName)) {
        return false;
    }

    const std::filesystem::path autostartDir = get_autostart_dir();
    if (autostartDir.empty()) {
        return false;
    }

    std::string fileName(appName);
    if (fileName.size() < 8 || fileName.compare(fileName.size() - 8, 8, ".desktop") != 0) {
        fileName += ".desktop";
    }
    const std::filesystem::path desktopPath = autostartDir / fileName;

    std::error_code ec;
    const bool removed = std::filesystem::remove(desktopPath, ec);
    return !ec && removed;

#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 83, eapi_fnCancelAutoRun, fnCancelAutoRun,
    (edk::command_desc{"取消自动运行", "CancelAutoRun",
        "取消程序的自动运行。", 1, edk::cmd_state_cross()}),
    edk::arg("程序名称", "程序名称。"))
