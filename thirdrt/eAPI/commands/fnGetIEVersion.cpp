#include "../library.hpp"

#include <cstdint>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <winver.h>
#endif

// 命令 34「取IE版本号」

namespace {

#if defined(_WIN32)

std::wstring read_ie_reg_value(REGSAM extraFlags, const wchar_t* valueName) {
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(
            HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Microsoft\\Internet Explorer",
            0, KEY_READ | extraFlags, &hKey) != ERROR_SUCCESS || !hKey) {
        return {};
    }

    DWORD type = 0;
    DWORD cbData = 0;
    std::wstring result;
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &cbData) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && cbData >= sizeof(wchar_t)) {
        const std::size_t wcharCount = (static_cast<std::size_t>(cbData) + sizeof(wchar_t) - 1) / sizeof(wchar_t);
        result.resize(wcharCount, L'\0');
        DWORD bufBytes = static_cast<DWORD>(result.size() * sizeof(wchar_t));
        if (::RegQueryValueExW(
                hKey, valueName, nullptr, &type,
                reinterpret_cast<LPBYTE>(result.data()), &bufBytes) == ERROR_SUCCESS) {
            result.resize(bufBytes / sizeof(wchar_t));
            while (!result.empty() && result.back() == L'\0') {
                result.pop_back();
            }
        } else {
            result.clear();
        }
    }

    ::RegCloseKey(hKey);
    return result;
}

std::string read_mshtml_file_version() {
    DWORD dummyHandle = 0;
    const DWORD verSize = ::GetFileVersionInfoSizeW(L"mshtml.dll", &dummyHandle);
    if (verSize == 0) {
        return {};
    }
    std::vector<std::uint8_t> buf(verSize);
    if (!::GetFileVersionInfoW(L"mshtml.dll", 0, verSize, buf.data())) {
        return {};
    }
    VS_FIXEDFILEINFO* fixed = nullptr;
    UINT fixedLen = 0;
    if (!::VerQueryValueW(buf.data(), L"\\", reinterpret_cast<LPVOID*>(&fixed), &fixedLen) ||
        !fixed || fixedLen < sizeof(VS_FIXEDFILEINFO)) {
        return {};
    }
    return std::to_string(HIWORD(fixed->dwFileVersionMS)) + "." +
           std::to_string(LOWORD(fixed->dwFileVersionMS)) + "." +
           std::to_string(HIWORD(fixed->dwFileVersionLS)) + "." +
           std::to_string(LOWORD(fixed->dwFileVersionLS));
}

#endif

std::string fnGetIEVersion() {
#if defined(_WIN32)
    // 优先读取 svcVersion（IE 10/11 真实版本号），其次 Version
    for (REGSAM flags : { REGSAM{0}, REGSAM{KEY_WOW64_64KEY} }) {
        if (std::wstring ver = read_ie_reg_value(flags, L"svcVersion"); !ver.empty()) {
            return edk::os::from_wide(ver);
        }
        if (std::wstring ver = read_ie_reg_value(flags, L"Version"); !ver.empty()) {
            return edk::os::from_wide(ver);
        }
    }
    return read_mshtml_file_version();
#else
    return {};
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 34, eapi_fnGetIEVersion, fnGetIEVersion,
    (edk::command_desc{"取IE版本号", "GetIEVersion",
        "取得IE的版本号。成功返回版本号；失败返回空。", 1, edk::cmd_state_win_only()}))
