#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <cwctype>
#include <shlobj.h>
#endif

// 命令 23「添加右键菜单」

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

std::wstring resolve_shell_base_key(std::wstring_view rawExt) {
    const std::wstring ext = trim_ext_w(rawExt);
    if (ext.empty() || ext == L"*" || ext == L".*" || ext == L"*.*" || ext == L"SAVER") {
        return L"*\\shell";
    }
    if (ext == L"D") {
        return L"DesktopBackground\\shell";
    }
    if (ext == L"URL") {
        return L"Directory\\shell";
    }
    if (ends_with_shell_ci(ext)) {
        return ext;
    }
    if (ext.front() == L'.') {
        const std::wstring progId = query_hkcr_default_string(ext);
        if (!progId.empty()) {
            return progId + L"\\shell";
        }
        return ext + L"\\shell";
    }
    if (ext.find(L'\\') != std::wstring::npos || hkcr_key_exists(ext)) {
        return ext + L"\\shell";
    }
    const std::wstring dotExt = L"." + ext;
    const std::wstring progId = query_hkcr_default_string(dotExt);
    if (!progId.empty()) {
        return progId + L"\\shell";
    }
    return ext + L"\\shell";
}

bool set_reg_default_sz(HKEY root, const std::wstring& subKey, const std::wstring& value) noexcept {
    HKEY hKey = nullptr;
    const LSTATUS st = ::RegCreateKeyExW(
        root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
        KEY_SET_VALUE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS || !hKey) {
        return false;
    }
    const DWORD byteLen = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    const LSTATUS setSt = ::RegSetValueExW(
        hKey, nullptr, 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value.c_str()), byteLen);
    ::RegCloseKey(hKey);
    return setSt == ERROR_SUCCESS;
}

bool write_right_menu(
    HKEY root,
    const std::wstring& prefix,
    const std::wstring& verbSubKey,
    const std::wstring& titleW,
    const std::wstring& cmdW) {
    const std::wstring fullVerb = prefix + verbSubKey;
    const std::wstring fullCmd = fullVerb + L"\\command";
    return set_reg_default_sz(root, fullVerb, titleW) &&
           set_reg_default_sz(root, fullCmd, cmdW);
}

#endif

bool fnAddRightMenu(
    std::string_view extension,
    std::string_view menuTitle,
    std::string_view commandLine) {
#if defined(_WIN32)
    if (menuTitle.empty() || commandLine.empty()) {
        return false;
    }

    const std::wstring extW = edk::os::to_wide(extension);
    const std::wstring titleW = edk::os::to_wide(menuTitle);
    const std::wstring cmdW = edk::os::to_wide(commandLine);
    if (titleW.empty() || cmdW.empty() || titleW.find(L'\\') != std::wstring::npos) {
        return false;
    }

    const std::wstring shellBase = resolve_shell_base_key(extW);
    const std::wstring verbSubKey = shellBase + L"\\" + titleW;

    bool ok = write_right_menu(HKEY_CLASSES_ROOT, L"", verbSubKey, titleW, cmdW);
    if (!ok) {
        ok = write_right_menu(HKEY_CURRENT_USER, L"Software\\Classes\\", verbSubKey, titleW, cmdW);
    }
    if (ok) {
        ::SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    }
    return ok;
#else
    (void)extension;
    (void)menuTitle;
    (void)commandLine;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 23, eapi_fnAddRightMenu, fnAddRightMenu,
    (edk::command_desc{"添加右键菜单", "AddRightMenu",
        "", 1, edk::cmd_state_win_only()}),
    edk::arg("扩展名"),
    edk::arg("右键菜单标题", "显示在右键菜单上的标题。"),
    edk::arg("命令行"))
