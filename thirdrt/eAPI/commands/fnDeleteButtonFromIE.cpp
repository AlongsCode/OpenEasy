#include "../library.hpp"

#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <shlwapi.h>
#endif

// 命令 36「删除IE工具条按钮」

namespace {

#if defined(_WIN32)

bool delete_ie_buttons_under_root(HKEY root, const std::wstring& targetTextW) {
    constexpr wchar_t kExtBase[] = L"Software\\Microsoft\\Internet Explorer\\Extensions";

    HKEY hExt = nullptr;
    if (::RegOpenKeyExW(
            root, kExtBase, 0, KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE, &hExt) != ERROR_SUCCESS || !hExt) {
        return false;
    }

    std::vector<std::wstring> toDelete;
    wchar_t subName[260]{};
    for (DWORD idx = 0;; ++idx) {
        DWORD nameLen = static_cast<DWORD>(std::size(subName));
        const LSTATUS enumSt = ::RegEnumKeyExW(
            hExt, idx, subName, &nameLen, nullptr, nullptr, nullptr, nullptr);
        if (enumSt == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (enumSt == ERROR_MORE_DATA) {
            continue;
        }
        if (enumSt != ERROR_SUCCESS) {
            break;
        }

        DWORD cbData = 0;
        if (::RegGetValueW(
                hExt, subName, L"ButtonText", RRF_RT_REG_SZ, nullptr, nullptr, &cbData) == ERROR_SUCCESS &&
            cbData >= sizeof(wchar_t)) {
            const std::size_t wcharCount = (static_cast<std::size_t>(cbData) + sizeof(wchar_t) - 1) / sizeof(wchar_t);
            std::wstring val(wcharCount, L'\0');
            DWORD bufBytes = static_cast<DWORD>(val.size() * sizeof(wchar_t));
            if (::RegGetValueW(
                    hExt, subName, L"ButtonText", RRF_RT_REG_SZ, nullptr, val.data(), &bufBytes) == ERROR_SUCCESS) {
                val.resize(bufBytes / sizeof(wchar_t));
                while (!val.empty() && val.back() == L'\0') {
                    val.pop_back();
                }
                if (val == targetTextW) {
                    toDelete.emplace_back(subName, nameLen);
                }
            }
        }
    }

    ::RegCloseKey(hExt);

    bool deletedAny = false;
    for (const std::wstring& subKeyName : toDelete) {
        const std::wstring fullSubKey = std::wstring(kExtBase) + L"\\" + subKeyName;
        if (::SHDeleteKeyW(root, fullSubKey.c_str()) == ERROR_SUCCESS) {
            deletedAny = true;
        }
    }
    return deletedAny;
}

#endif

bool fnDeleteButtonFromIE(std::string_view buttonText) {
#if defined(_WIN32)
    if (buttonText.empty()) {
        return false;
    }
    const std::wstring targetW = edk::os::to_wide(buttonText);
    if (targetW.empty()) {
        return false;
    }

    const bool delHklm = delete_ie_buttons_under_root(HKEY_LOCAL_MACHINE, targetW);
    const bool delHkcu = delete_ie_buttons_under_root(HKEY_CURRENT_USER, targetW);
    return delHklm || delHkcu;
#else
    (void)buttonText;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 36, eapi_fnDeleteButtonFromIE, fnDeleteButtonFromIE,
    (edk::command_desc{"删除IE工具条按钮", "DeleteButtonFromIE",
        "删除指定的IE工具栏按钮。", 1, edk::cmd_state_win_only()}),
    edk::arg("按钮文字"))
