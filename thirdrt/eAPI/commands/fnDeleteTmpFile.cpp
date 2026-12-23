#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wininet.h>
#elif defined(__linux__)
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#endif

// 命令 26「删除临时文件」

namespace {

#if defined(_WIN32)

bool empty_directory_best_effort(const std::wstring& dirPath, bool deleteDesktopIni) {
    if (dirPath.empty()) {
        return false;
    }

    std::wstring base = dirPath;
    while (base.size() > 3 && (base.back() == L'\\' || base.back() == L'/')) {
        base.pop_back();
    }

    std::wstring pattern = base;
    if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/') {
        pattern.push_back(L'\\');
    }
    pattern.push_back(L'*');

    WIN32_FIND_DATAW fd{};
    HANDLE hFind = ::FindFirstFileW(pattern.c_str(), &fd);
    if (hFind == INVALID_HANDLE_VALUE) {
        const DWORD err = ::GetLastError();
        return err == ERROR_FILE_NOT_FOUND || err == ERROR_NO_MORE_FILES;
    }

    do {
        if (std::wcscmp(fd.cFileName, L".") == 0 || std::wcscmp(fd.cFileName, L"..") == 0) {
            continue;
        }
        if (!deleteDesktopIni && ::_wcsicmp(fd.cFileName, L"desktop.ini") == 0) {
            continue;
        }

        std::wstring child = base;
        if (!child.empty() && child.back() != L'\\' && child.back() != L'/') {
            child.push_back(L'\\');
        }
        child += fd.cFileName;

        const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        const bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

        if (!isReparse && (fd.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN)) != 0) {
            ::SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
        }

        if (isDir) {
            if (!isReparse) {
                empty_directory_best_effort(child, deleteDesktopIni);
            }
            ::RemoveDirectoryW(child.c_str());
        } else {
            ::DeleteFileW(child.c_str());
        }
    } while (::FindNextFileW(hFind, &fd));

    ::FindClose(hFind);
    return true;
}

bool delete_url_cache(bool cookiesOnly) {
    DWORD bufSize = 4096;
    std::vector<std::uint8_t> buf(bufSize);

    HANDLE hFind = ::FindFirstUrlCacheEntryW(
        nullptr, reinterpret_cast<LPINTERNET_CACHE_ENTRY_INFOW>(buf.data()), &bufSize);
    if (!hFind && ::GetLastError() == ERROR_INSUFFICIENT_BUFFER && bufSize > 0) {
        buf.resize(bufSize);
        hFind = ::FindFirstUrlCacheEntryW(
            nullptr, reinterpret_cast<LPINTERNET_CACHE_ENTRY_INFOW>(buf.data()), &bufSize);
    }
    if (!hFind) {
        return ::GetLastError() == ERROR_NO_MORE_ITEMS;
    }

    for (;;) {
        const auto* entry = reinterpret_cast<const INTERNET_CACHE_ENTRY_INFOW*>(buf.data());
        const bool isCookie = (entry->CacheEntryType & COOKIE_CACHE_ENTRY) != 0;
        if (entry->lpszSourceUrlName && (isCookie == cookiesOnly)) {
            ::DeleteUrlCacheEntryW(entry->lpszSourceUrlName);
        }

        bufSize = static_cast<DWORD>(buf.size());
        if (!::FindNextUrlCacheEntryW(
                hFind, reinterpret_cast<LPINTERNET_CACHE_ENTRY_INFOW>(buf.data()), &bufSize)) {
            const DWORD err = ::GetLastError();
            if (err == ERROR_INSUFFICIENT_BUFFER && bufSize > 0) {
                buf.resize(bufSize);
                if (!::FindNextUrlCacheEntryW(
                        hFind, reinterpret_cast<LPINTERNET_CACHE_ENTRY_INFOW>(buf.data()), &bufSize)) {
                    break;
                }
            } else {
                break;
            }
        }
    }

    ::FindCloseUrlCache(hFind);
    return true;
}

std::wstring get_known_folder_w(REFKNOWNFOLDERID fid) {
    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(fid, KF_FLAG_DEFAULT, nullptr, &raw)) || !raw) {
        return {};
    }
    std::wstring out(raw);
    ::CoTaskMemFree(raw);
    return out;
}

#elif defined(__linux__)

std::filesystem::path normalize_abs_dir(const std::filesystem::path& p) {
    if (p.empty() || !p.is_absolute()) {
        return {};
    }
    std::filesystem::path norm = p.lexically_normal();
    while (norm.has_relative_path() && (norm.filename().empty() || norm.filename() == ".")) {
        norm = norm.parent_path();
    }
    return norm;
}

std::filesystem::path get_home_dir() {
    if (const char* home = std::getenv("HOME"); home && home[0] != '\0') {
        return normalize_abs_dir(std::filesystem::path(home));
    }
    return {};
}

std::filesystem::path get_xdg_dir(const char* envVar, const char* fallbackRel) {
    if (const char* xdg = std::getenv(envVar); xdg && xdg[0] != '\0') {
        const std::filesystem::path p = normalize_abs_dir(std::filesystem::path(xdg));
        if (!p.empty()) {
            return p;
        }
    }
    const std::filesystem::path home = get_home_dir();
    if (!home.empty()) {
        return normalize_abs_dir(home / fallbackRel);
    }
    return {};
}

bool is_safe_cleanup_dir(const std::filesystem::path& dir) {
    const std::filesystem::path norm = normalize_abs_dir(dir);
    if (norm.empty() || norm == "/") {
        return false;
    }
    const std::filesystem::path home = get_home_dir();
    if (!home.empty() && norm == home) {
        return false;
    }
    return true;
}

bool clean_dir_entries_safely(const std::filesystem::path& dir, bool requireOwned, bool skipDotAndSpecial) {
    namespace fs = std::filesystem;
    if (!is_safe_cleanup_dir(dir)) {
        return false;
    }
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        return false;
    }

    const uid_t myUid = ::geteuid();
    fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        return false;
    }

    for (; !ec && it != fs::directory_iterator{}; it.increment(ec)) {
        const fs::path p = it->path();
        const std::string name = p.filename().string();
        if (name.empty() || name == "." || name == "..") {
            continue;
        }
        if (skipDotAndSpecial && name[0] == '.') {
            continue;
        }

        struct stat st{};
        if (::lstat(p.c_str(), &st) != 0) {
            continue;
        }
        if (requireOwned && st.st_uid != myUid) {
            continue;
        }
        if (skipDotAndSpecial && (S_ISSOCK(st.st_mode) || S_ISFIFO(st.st_mode))) {
            continue;
        }

        std::error_code rmEc;
        if (S_ISDIR(st.st_mode)) {
            // 仅递归清理同属当前用户的普通子目录，不追踪符号链接
            clean_dir_entries_safely(p, requireOwned, skipDotAndSpecial);
            fs::remove(p, rmEc);
        } else {
            fs::remove(p, rmEc);
        }
    }
    return true;
}

#endif

bool fnDeleteTmpFile(std::optional<std::int32_t> tmpType) {
    const std::int32_t type = tmpType.value_or(0);

#if defined(_WIN32)
    switch (type) {
    case 0: {
        // 系统临时文件
        DWORD len = ::GetTempPathW(0, nullptr);
        if (len == 0) {
            return false;
        }
        std::wstring tempDir(len + 1, L'\0');
        DWORD written = ::GetTempPathW(static_cast<DWORD>(tempDir.size()), tempDir.data());
        if (written == 0 || written >= tempDir.size()) {
            return false;
        }
        tempDir.resize(written);
        return empty_directory_best_effort(tempDir, true);
    }
    case 1: {
        // IE 临时文件
        bool ok = delete_url_cache(false);
        const std::wstring cacheDir = get_known_folder_w(FOLDERID_InternetCache);
        if (!cacheDir.empty() && empty_directory_best_effort(cacheDir, false)) {
            ok = true;
        }
        return ok;
    }
    case 2: {
        // 回收站
        SHQUERYRBINFO rbInfo{};
        rbInfo.cbSize = sizeof(rbInfo);
        if (SUCCEEDED(::SHQueryRecycleBinW(nullptr, &rbInfo)) && rbInfo.i64NumItems == 0) {
            return true;
        }
        const HRESULT hr = ::SHEmptyRecycleBinW(
            nullptr, nullptr, SHERB_NOCONFIRMATION | SHERB_NOPROGRESSUI | SHERB_NOSOUND);
        return SUCCEEDED(hr);
    }
    case 3: {
        // Cookies（存根文件）
        bool ok = delete_url_cache(true);
        const std::wstring cookiesDir = get_known_folder_w(FOLDERID_Cookies);
        if (!cookiesDir.empty() && empty_directory_best_effort(cookiesDir, false)) {
            ok = true;
        }
        return ok;
    }
    default:
        return false;
    }

#elif defined(__linux__)
    namespace fs = std::filesystem;
    switch (type) {
    case 0: {
        // 系统临时文件：仅清理 $TMPDIR（需为绝对路径）或 /tmp 中归属当前用户的普通临时文件/目录
        fs::path tmpDir("/tmp");
        if (const char* envTmp = std::getenv("TMPDIR"); envTmp && envTmp[0] != '\0') {
            if (const fs::path candidate = normalize_abs_dir(fs::path(envTmp)); !candidate.empty()) {
                tmpDir = candidate;
            }
        }
        return clean_dir_entries_safely(tmpDir, true, true);
    }
    case 1: {
        // $XDG_CACHE_HOME 安全清理缓存文件
        const fs::path cacheDir = get_xdg_dir("XDG_CACHE_HOME", ".cache");
        if (!is_safe_cleanup_dir(cacheDir)) {
            return false;
        }
        return clean_dir_entries_safely(cacheDir, true, false);
    }
    case 2: {
        // ~/.local/share/Trash/{files,info}
        const fs::path dataDir = get_xdg_dir("XDG_DATA_HOME", ".local/share");
        if (dataDir.empty()) {
            return false;
        }
        const fs::path trashDir = normalize_abs_dir(dataDir / "Trash");
        if (!is_safe_cleanup_dir(trashDir)) {
            return false;
        }
        std::error_code ec;
        if (!fs::exists(trashDir, ec)) {
            return true;
        }
        const fs::path filesDir = trashDir / "files";
        const fs::path infoDir = trashDir / "info";
        if (fs::is_directory(filesDir, ec)) {
            clean_dir_entries_safely(filesDir, true, false);
        }
        ec.clear();
        if (fs::is_directory(infoDir, ec)) {
            clean_dir_entries_safely(infoDir, true, false);
        }
        return true;
    }
    case 3:
        // Cookies 在 Linux 上无统一系统级目录，安全返回假
        return false;
    default:
        return false;
    }

#else
    (void)type;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 26, eapi_fnDeleteTmpFile, fnDeleteTmpFile,
    (edk::command_desc{"删除临时文件", "DeleteTmpFile",
        "删除指定位置的临时文件。成功返回真；失败返回假。", 1, edk::cmd_state_cross()}),
    edk::arg("临时文件类型", "临时文件类型，可以为以下常量值之一：0、#接口常量.系统临时文件；1、#接口常量.IE临时文件；2、#接口常量.回收站；3、#接口常量.存根文件。"))
