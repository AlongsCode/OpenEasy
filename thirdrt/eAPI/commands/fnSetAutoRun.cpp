#include "../library.hpp"

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <objbase.h>
#include <shlobj.h>
#include <shobjidl.h>
#elif defined(__linux__)
#include <cstdlib>
#include <fstream>
#endif

// 命令 25「设置自动运行」

namespace {

#if defined(_WIN32)

struct ComInitGuard {
    bool shouldUninit = false;
    bool ok = false;

    ComInitGuard() noexcept {
        const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (hr == S_OK || hr == S_FALSE) {
            shouldUninit = true;
            ok = true;
        } else if (hr == RPC_E_CHANGED_MODE) {
            shouldUninit = false;
            ok = true;
        }
    }

    ~ComInitGuard() noexcept {
        if (shouldUninit) {
            ::CoUninitialize();
        }
    }

    ComInitGuard(const ComInitGuard&) = delete;
    ComInitGuard& operator=(const ComInitGuard&) = delete;
};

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

std::string escape_desktop_exec_arg(std::string_view arg) {
    bool needsQuote = arg.empty();
    for (unsigned char c : arg) {
        if (std::isspace(c) || c == '"' || c == '\'' || c == '\\' || c == '>' || c == '<' ||
            c == '~' || c == '|' || c == '&' || c == ';' || c == '$' || c == '*' ||
            c == '?' || c == '#' || c == '(' || c == ')' || c == '`') {
            needsQuote = true;
            break;
        }
    }
    std::string out;
    out.reserve(arg.size() + 4);
    if (needsQuote) {
        out.push_back('"');
    }
    for (char c : arg) {
        if (c == '%') {
            out.append("%%");
        } else if (needsQuote && (c == '"' || c == '\\' || c == '$' || c == '`')) {
            out.push_back('\\');
            out.push_back(c);
        } else {
            out.push_back(c);
        }
    }
    if (needsQuote) {
        out.push_back('"');
    }
    return out;
}

std::string sanitize_desktop_value(std::string_view val) {
    std::string out;
    out.reserve(val.size());
    for (char c : val) {
        if (c != '\r' && c != '\n') {
            out.push_back(c);
        }
    }
    return out;
}

#endif

bool fnSetAutoRun(
    std::string_view appName,
    std::string_view exePath,
    std::optional<std::int32_t> position) {
    if (appName.empty() || exePath.empty()) {
        return false;
    }

    const std::int32_t pos = position.value_or(0);
    if (pos != 0 && pos != 1) {
        return false;
    }

#if defined(_WIN32)
    const std::wstring nameW = edk::os::to_wide(appName);
    const std::wstring pathW = edk::os::to_wide(exePath);
    if (nameW.empty() || pathW.empty()) {
        return false;
    }

    const DWORD attrs = ::GetFileAttributesW(pathW.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) {
        return false;
    }

    if (pos == 0) {
        HKEY hKey = nullptr;
        const LSTATUS openSt = ::RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, nullptr, REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr, &hKey, nullptr);
        if (openSt != ERROR_SUCCESS || !hKey) {
            return false;
        }
        const DWORD byteLen = static_cast<DWORD>((pathW.size() + 1) * sizeof(wchar_t));
        const LSTATUS setSt = ::RegSetValueExW(
            hKey, nameW.c_str(), 0, REG_SZ,
            reinterpret_cast<const BYTE*>(pathW.c_str()), byteLen);
        ::RegCloseKey(hKey);
        return setSt == ERROR_SUCCESS;
    }

    // pos == 1: Startup folder (.lnk)
    if (!is_safe_filename_w(nameW)) {
        return false;
    }

    PWSTR startupRaw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_Startup, KF_FLAG_CREATE, nullptr, &startupRaw)) || !startupRaw) {
        return false;
    }
    std::filesystem::path startupDir(startupRaw);
    ::CoTaskMemFree(startupRaw);

    std::wstring lnkFileName = nameW;
    if (!ends_with_lnk_ci(lnkFileName)) {
        lnkFileName += L".lnk";
    }
    const std::filesystem::path lnkPath = startupDir / lnkFileName;

    ComInitGuard com;
    if (!com.ok) {
        return false;
    }

    IShellLinkW* pLink = nullptr;
    if (FAILED(::CoCreateInstance(
            CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
            IID_IShellLinkW, reinterpret_cast<void**>(&pLink))) || !pLink) {
        return false;
    }

    bool ok = false;
    if (SUCCEEDED(pLink->SetPath(pathW.c_str()))) {
        pLink->SetShowCmd(SW_SHOWNORMAL);
        const std::filesystem::path workDir = std::filesystem::path(pathW).parent_path();
        if (!workDir.empty()) {
            pLink->SetWorkingDirectory(workDir.c_str());
        }
        IPersistFile* pPersist = nullptr;
        if (SUCCEEDED(pLink->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&pPersist))) && pPersist) {
            ok = SUCCEEDED(pPersist->Save(lnkPath.c_str(), TRUE));
            pPersist->Release();
        }
    }
    pLink->Release();

    if (ok) {
        ::SHChangeNotify(SHCNE_CREATE | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, lnkPath.c_str(), nullptr);
        ::SHChangeNotify(SHCNE_UPDATEDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, startupDir.c_str(), nullptr);
    }
    return ok;

#elif defined(__linux__)
    if (!is_safe_desktop_name(appName)) {
        return false;
    }

    std::error_code ec;
    const std::filesystem::path targetPath = edk::os::to_path(exePath);
    if (!std::filesystem::exists(targetPath, ec) || std::filesystem::is_directory(targetPath, ec)) {
        return false;
    }

    const std::filesystem::path autostartDir = get_autostart_dir();
    if (autostartDir.empty()) {
        return false;
    }
    std::filesystem::create_directories(autostartDir, ec);
    if (ec) {
        return false;
    }

    std::string fileName(appName);
    if (fileName.size() < 8 || fileName.compare(fileName.size() - 8, 8, ".desktop") != 0) {
        fileName += ".desktop";
    }
    const std::filesystem::path desktopPath = autostartDir / fileName;

    std::ofstream ofs(desktopPath, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) {
        return false;
    }

    const std::filesystem::path workDir = targetPath.parent_path();
    ofs << "[Desktop Entry]\n"
        << "Type=Application\n"
        << "Name=" << sanitize_desktop_value(appName) << "\n"
        << "Exec=" << escape_desktop_exec_arg(exePath) << "\n";
    if (!workDir.empty()) {
        ofs << "Path=" << sanitize_desktop_value(workDir.string()) << "\n";
    }
    ofs << "Hidden=false\n"
        << "NoDisplay=false\n"
        << "X-GNOME-Autostart-enabled=true\n";
    ofs.flush();
    return ofs.good();

#else
    (void)pos;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 25, eapi_fnSetAutoRun, fnSetAutoRun,
    (edk::command_desc{"设置自动运行", "SetAutoRun",
        "设置程序在开机时自动运行。", 1, edk::cmd_state_cross()}),
    edk::arg("程序名称", "程序名称。"),
    edk::arg("程序文件名", "要设置为自动运行的程序文件名（包含绝对路径）。"),
    edk::arg("位置", "为以下常量值之一：0、#接口常量.到注册表；1、#接口常量.到启动组。"))
