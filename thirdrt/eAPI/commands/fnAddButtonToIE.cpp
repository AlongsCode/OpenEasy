#include "../library.hpp"

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <objbase.h>
#endif

// 命令 35「添加IE工具条按钮」

namespace {

#if defined(_WIN32)

bool set_reg_sz(HKEY hKey, const wchar_t* name, const std::wstring& val) noexcept {
    const DWORD byteLen = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
    return ::RegSetValueExW(
               hKey, name, 0, REG_SZ,
               reinterpret_cast<const BYTE*>(val.c_str()), byteLen) == ERROR_SUCCESS;
}

bool set_reg_sz(HKEY hKey, const wchar_t* name, const wchar_t* val) noexcept {
    const std::size_t len = std::char_traits<wchar_t>::length(val);
    const DWORD byteLen = static_cast<DWORD>((len + 1) * sizeof(wchar_t));
    return ::RegSetValueExW(
               hKey, name, 0, REG_SZ,
               reinterpret_cast<const BYTE*>(val), byteLen) == ERROR_SUCCESS;
}

bool write_ie_extension(
    HKEY root,
    const std::wstring& subKey,
    const std::wstring& buttonTextW,
    const std::wstring& iconW,
    const std::wstring& actionW) noexcept {
    HKEY hKey = nullptr;
    if (::RegCreateKeyExW(
            root, subKey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
            KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS || !hKey) {
        return false;
    }

    const bool ok =
        set_reg_sz(hKey, L"CLSID", L"{1FBA04EE-3024-11D2-8F1F-0000F87ABD16}") &&
        set_reg_sz(hKey, L"Default Visible", L"Yes") &&
        set_reg_sz(hKey, L"ButtonText", buttonTextW) &&
        set_reg_sz(hKey, L"Icon", iconW) &&
        set_reg_sz(hKey, L"HotIcon", iconW) &&
        set_reg_sz(hKey, L"Exec", actionW);

    ::RegCloseKey(hKey);
    return ok;
}

#endif

bool fnAddButtonToIE(
    std::string_view buttonText,
    std::string_view iconFileName,
    std::string_view action) {
#if defined(_WIN32)
    if (buttonText.empty() || action.empty()) {
        return false;
    }

    GUID guid{};
    if (FAILED(::CoCreateGuid(&guid))) {
        return false;
    }

    wchar_t guidBuf[64]{};
    const int n = ::StringFromGUID2(guid, guidBuf, static_cast<int>(std::size(guidBuf)));
    if (n <= 0) {
        return false;
    }

    const std::wstring subKey =
        std::wstring(L"Software\\Microsoft\\Internet Explorer\\Extensions\\") + guidBuf;
    const std::wstring buttonTextW = edk::os::to_wide(buttonText);
    const std::wstring iconW = edk::os::to_wide(iconFileName);
    const std::wstring actionW = edk::os::to_wide(action);
    if (buttonTextW.empty() || actionW.empty()) {
        return false;
    }

    if (write_ie_extension(HKEY_LOCAL_MACHINE, subKey, buttonTextW, iconW, actionW)) {
        return true;
    }
    return write_ie_extension(HKEY_CURRENT_USER, subKey, buttonTextW, iconW, actionW);
#else
    (void)buttonText;
    (void)iconFileName;
    (void)action;
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 35, eapi_fnAddButtonToIE, fnAddButtonToIE,
    (edk::command_desc{"添加IE工具条按钮", "AddButtonToIE",
        "向IE工具栏添加自己的按钮。", 1, edk::cmd_state_always_hidden()}),
    edk::arg("按钮文字"),
    edk::arg("图标文件名"),
    edk::arg("执行动作", "在IE中按下按钮后执行一个可执行文件或打开网页。"))
