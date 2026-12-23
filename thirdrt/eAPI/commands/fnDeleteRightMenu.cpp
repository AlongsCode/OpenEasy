#include "../library.hpp"

#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <cwctype>
#include <shlobj.h>
#include <shlwapi.h>
#endif

// 命令 24「删除右键菜单」

namespace {

#if defined(_WIN32)

std::wstring trim_ext_w(std::wstring_view sv) {
    while (!sv.empty() && (std::iswspace(sv.front()) || sv.front() == L'\\')) {
        sv.remove_prefix(1);
    }
    while (!sv.empty() && (std::iswspace(sv.back()) || sv.back() == L'\\')) {
        sv.remove_suffix(1);
    }
    return std::wstring(sv);
}

bool ends_with_shell_ci(std::wstring_view sv) noexcept {
    constexpr std::wstring_view suffix = L"\\shell";
    if (sv.size() < suffix.size()) {
        return false;
    }
    const std::wstring_view tail = sv.substr(sv.size() - suffix.size());
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        if (std::towlower(tail[i]) != suffix[i]) {
            return false;
        }
    }
    return true;
}

std::wstring query_hkcr_default_string(const std::wstring& subKey) {
    DWORD cbData = 0;
    if (::RegGetValueW(
            HKEY_CLASSES_ROOT, subKey.c_str(), L"", RRF_RT_REG_SZ, nullptr, nullptr, &cbData) != ERROR_SUCCESS ||
        cbData < sizeof(wchar_t)) {
        return {};
    }
    const std::size_t wcharCount = (static_cast<std::size_t>(cbData) + sizeof(wchar_t) - 1) / sizeof(wchar_t);
    std::wstring buf(wcharCount, L'\0');
    DWORD bufBytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
    if (::RegGetValueW(
            HKEY_CLASSES_ROOT, subKey.c_str(), L"", RRF_RT_REG_SZ, nullptr, buf.data(), &bufBytes) != ERROR_SUCCESS) {
        return {};
    }
    buf.resize(bufBytes / sizeof(wchar_t));
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    return buf;
}

bool hkcr_key_exists(const std::wstring& subKey) noexcept {
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(HKEY_CLASSES_ROOT, subKey.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS && hKey) {
        ::RegCloseKey(hKey);
        return true;
    }
    return false;
}

std::vector<std::wstring> resolve_shell_base_candidates(std::wstring_view rawExt) {
    const std::wstring ext = trim_ext_w(rawExt);
    if (ext.empty() || ext == L"*" || ext == L".*" || ext == L"*.*" || ext == L"SAVER") {
        return { L"*\\shell" };
    }
    if (ext == L"D") {
        return { L"DesktopBackground\\shell" };
    }
    if (ext == L"URL") {
        return { L"Directory\\shell" };
    }
    if (ends_with_shell_ci(ext)) {
        return { ext };
    }
    if (ext.front() == L'.') {
        std::vector<std::wstring> out;
        const std::wstring progId = query_hkcr_default_string(ext);
        if (!progId.empty()) {
            out.push_back(progId + L"\\shell");
        }
        out.push_back(ext + L"\\shell");
        return out;
    }
    if (ext.find(L'\\') != std::wstring::npos || hkcr_key_exists(ext)) {
        return { ext + L"\\shell" };
    }
    std::vector<std::wstring> out;
    const std::wstring dotExt = L"." + ext;
    const std::wstring progId = query_hkcr_default_string(dotExt);
    if (!progId.empty()) {
        out.push_back(progId + L"\\shell");
    }
    out.push_back(ext + L"\\shell");
    return out;
}

#endif

bool fnDeleteRightMenu(std::string_view extension, std::string_view menuTitle) {
#if defined(_WIN32)
    if (menuTitle.empty()) {
        return false;
    }

    const std::wstring extW = edk::os::to_wide(extension);
    const std::wstring titleW = edk::os::to_wide(menuTitle);
    if (titleW.empty() || titleW.find(L'\\') != std::wstring::npos) {
        return false;
    }

    const std::vector<std::wstring> bases = resolve_shell_base_candidates(extW);
    bool deleted = false;

    for (const std::wstring& shellBase : bases) {
        const std::wstring verbSubKey = shellBase + L"\\" + titleW;
        const std::wstring hkcuPath = L"Software\\Classes\\" + verbSubKey;

        if (::SHDeleteKeyW(HKEY_CURRENT_USER, hkcuPath.c_str()) == ERROR_SUCCESS) {
            deleted = true;
        }
        if (::SHDeleteKeyW(HKEY_CLASSES_ROOT, verbSubKey.c_str()) == ERROR_SUCCESS) {
            deleted = true;
        }
    }

    if (deleted) {
        ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }
    return deleted;
#else
    (void)extension;
    (void)menuTitle;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 24, eapi_fnDeleteRightMenu, fnDeleteRightMenu,
    (edk::command_desc{"删除右键菜单", "DeleteRightMenu",
        "", 1, edk::cmd_state_win_only()}),
    edk::arg("扩展名"),
    edk::arg("右键菜单标题", "显示在右键菜单上的标题。"))
