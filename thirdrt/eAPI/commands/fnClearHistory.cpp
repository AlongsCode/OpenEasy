#include "../library.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <objbase.h>
#include <sddl.h>
#include <shlguid.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <urlhist.h>
#endif

// 命令 27「清除历史记录」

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

bool delete_reg_key_ok(HKEY root, const wchar_t* subKey) noexcept {
    const LSTATUS st = ::SHDeleteKeyW(root, subKey);
    return st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND || st == ERROR_PATH_NOT_FOUND;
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

bool empty_directory_best_effort(const std::wstring& dirPath) {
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
        if (std::wcscmp(fd.cFileName, L".") == 0 ||
            std::wcscmp(fd.cFileName, L"..") == 0 ||
            ::_wcsicmp(fd.cFileName, L"desktop.ini") == 0) {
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
                empty_directory_best_effort(child);
            }
            ::RemoveDirectoryW(child.c_str());
        } else {
            ::DeleteFileW(child.c_str());
        }
    } while (::FindNextFileW(hFind, &fd));

    ::FindClose(hFind);
    return true;
}

std::wstring get_current_user_sid_string() {
    HANDLE hToken = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &hToken) || !hToken) {
        return {};
    }

    DWORD needed = 0;
    ::GetTokenInformation(hToken, TokenUser, nullptr, 0, &needed);
    if (needed == 0) {
        ::CloseHandle(hToken);
        return {};
    }

    std::vector<std::uint8_t> buf(needed);
    std::wstring sidStr;
    if (::GetTokenInformation(hToken, TokenUser, buf.data(), needed, &needed)) {
        const auto* tokenUser = reinterpret_cast<const TOKEN_USER*>(buf.data());
        LPWSTR rawSid = nullptr;
        if (tokenUser && tokenUser->User.Sid && ::ConvertSidToStringSidW(tokenUser->User.Sid, &rawSid) && rawSid) {
            sidStr = rawSid;
            ::LocalFree(rawSid);
        }
    }

    ::CloseHandle(hToken);
    return sidStr;
}

bool clear_form_autocomplete() {
    // IE7+ 表单自动完成存储在 IntelliForms\Storage1
    const bool okModern = delete_reg_key_ok(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Internet Explorer\\IntelliForms\\Storage1");

    // 兼容旧版 Protected Storage 键（若存在则尝试删除）
    const std::wstring sidStr = get_current_user_sid_string();
    if (!sidStr.empty()) {
        const std::wstring pstoreKey =
            L"Software\\Microsoft\\Protected Storage System Provider\\" + sidStr +
            L"\\Data\\e161255a-37c3-11d2-bcaa-00c04fd929db";
        ::SHDeleteKeyW(HKEY_CURRENT_USER, pstoreKey.c_str());
    }

    return okModern;
}

bool clear_url_history() {
    bool ok = false;

    // 1. 通过 COM IUrlHistoryStg2::ClearHistory 清除 IE 浏览网址历史
    ComInitGuard com;
    if (com.ok) {
        IUrlHistoryStg2* pUrlHistory = nullptr;
        if (SUCCEEDED(::CoCreateInstance(
                CLSID_CUrlHistory, nullptr, CLSCTX_INPROC_SERVER,
                IID_IUrlHistoryStg2, reinterpret_cast<void**>(&pUrlHistory))) && pUrlHistory) {
            if (SUCCEEDED(pUrlHistory->ClearHistory())) {
                ok = true;
            }
            pUrlHistory->Release();
        }
    }

    // 2. 清理 History 文件夹
    const std::wstring histDir = get_known_folder_w(FOLDERID_History);
    if (!histDir.empty() && empty_directory_best_effort(histDir)) {
        ok = true;
    }

    return ok;
}

#endif

bool fnClearHistory(std::optional<std::int32_t> historyType) {
#if defined(_WIN32)
    const std::int32_t type = historyType.value_or(0);
    switch (type) {
    case 0:
        // 浏览器历史地址记录
        ::SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Internet Explorer\\TypedURLsTime");
        return delete_reg_key_ok(HKEY_CURRENT_USER, L"Software\\Microsoft\\Internet Explorer\\TypedURLs");

    case 1:
        // 表单自动完成历史记录
        return clear_form_autocomplete();

    case 2:
        // 自动密码历史记录
        ::SHDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Internet Explorer\\IntelliForms\\Storage2");
        return delete_reg_key_ok(HKEY_CURRENT_USER, L"Software\\Microsoft\\Internet Explorer\\IntelliForms");

    case 3: {
        // 收藏夹
        const std::wstring favDir = get_known_folder_w(FOLDERID_Favorites);
        return !favDir.empty() && empty_directory_best_effort(favDir);
    }

    case 4:
        // 自动拨号历史记录
        return delete_reg_key_ok(HKEY_CURRENT_USER, L"Software\\Microsoft\\RAS Autodial\\Addresses");

    case 5:
        // 运行中的自动匹配历史记录
        return delete_reg_key_ok(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RunMRU");

    case 6: {
        // 打开文档历史记录
        ::SHAddToRecentDocs(SHARD_PIDL, nullptr);
        const std::wstring recentDir = get_known_folder_w(FOLDERID_Recent);
        bool dirOk = recentDir.empty() || empty_directory_best_effort(recentDir);
        const bool regOk = delete_reg_key_ok(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\RecentDocs");
        return dirOk && regOk;
    }

    case 7: {
        // 网络连接历史记录
        const std::wstring netHoodDir = get_known_folder_w(FOLDERID_NetHood);
        return !netHoodDir.empty() && empty_directory_best_effort(netHoodDir);
    }

    case 8: {
        // 远程登录历史记录
        constexpr wchar_t kTelnetKey[] = L"Software\\Microsoft\\Telnet";
        for (int i = 1; i <= 8; ++i) {
            const std::wstring idx = std::to_wstring(i);
            ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, (L"Machine" + idx).c_str());
            ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, (L"Service" + idx).c_str());
            ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, (L"TermType" + idx).c_str());
        }
        ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, L"LastMachine");
        ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, L"LastService");
        ::SHDeleteValueW(HKEY_CURRENT_USER, kTelnetKey, L"LastTermType");
        return true;
    }

    case 9:
        // 浏览网址历史记录
        return clear_url_history();

    default:
        return false;
    }
#else
    (void)historyType;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 27, eapi_fnClearHistory, fnClearHistory,
    (edk::command_desc{"清除历史记录", "ClearHistory",
        "清除指定类型的历史记录。成功返回真；失败返回假。", 1, edk::cmd_state_win_only()}),
    edk::arg("历史记录类型", "历史记录类型，可以为以下常量值之一：0、#接口常量.浏览器历史地址记录；1、#接口常量.表单自动完成历史记录；2、#接口常量.自动密码历史记录；3、#接口常量.收藏夹；4、#接口常量.自动拨号历史记录；5、#接口常量.运行中的自动匹配历史记录；6、#接口常量.打开文档历史记录；7、#接口常量.网络连接历史记录；8、#接口常量.远程登录历史记录；9、#接口常量.浏览网址历史记录。"))
