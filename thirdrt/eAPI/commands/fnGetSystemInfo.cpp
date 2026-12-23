#include "../library.hpp"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>

#if defined(__linux__)
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <ctime>
#include <fstream>
#include <langinfo.h>
#include <locale.h>
#include <pwd.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <vector>
#endif

// 命令 14「取系统信息」

namespace {

struct SysInfoData {
    std::string  osName;
    std::string  version;
    std::int32_t buildNumber = 0;
    std::string  servicePack;
    std::string  curUserName;
    std::string  windowsFolder;
    std::string  sysFolder;
    std::int32_t codePage = 0;
    std::string  localLanguage;
    std::int32_t countryCode = 0;
    std::string  country;
    std::string  currency;
    std::string  dateFormat;
    std::string  timeFormat;
    std::string  timeZone;
};

#if defined(_WIN32)

[[nodiscard]] std::string read_reg_string(
    HKEY root, const wchar_t* subKey, const wchar_t* valueName) {
    HKEY hKey = nullptr;
    if (::RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
        if (::RegOpenKeyExW(root, subKey, 0, KEY_QUERY_VALUE, &hKey) != ERROR_SUCCESS) {
            return {};
        }
    }

    DWORD type = 0;
    DWORD byteSize = 0;
    std::string result;
    if (::RegQueryValueExW(hKey, valueName, nullptr, &type, nullptr, &byteSize) == ERROR_SUCCESS &&
        (type == REG_SZ || type == REG_EXPAND_SZ) && byteSize >= sizeof(wchar_t)) {
        std::wstring buf(byteSize / sizeof(wchar_t) + 1, L'\0');
        DWORD actualBytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
        if (::RegQueryValueExW(
                hKey, valueName, nullptr, &type,
                reinterpret_cast<LPBYTE>(buf.data()), &actualBytes) == ERROR_SUCCESS) {
            const std::size_t chars = actualBytes / sizeof(wchar_t);
            std::wstring_view wsv(buf.data(), chars);
            while (!wsv.empty() && wsv.back() == L'\0') {
                wsv.remove_suffix(1);
            }
            result = edk::os::from_wide(wsv);
        }
    }
    ::RegCloseKey(hKey);
    return result;
}

[[nodiscard]] std::string query_locale_str(LCTYPE lcType) {
    const int needed = ::GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, lcType, nullptr, 0);
    if (needed <= 0) {
        return {};
    }
    std::wstring buf(static_cast<std::size_t>(needed), L'\0');
    const int written = ::GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, lcType, buf.data(), needed);
    if (written <= 0) {
        return {};
    }
    std::wstring_view wsv(buf.data(), static_cast<std::size_t>(written));
    while (!wsv.empty() && wsv.back() == L'\0') {
        wsv.remove_suffix(1);
    }
    return edk::os::from_wide(wsv);
}

[[nodiscard]] std::string fallback_win_os_name(const OSVERSIONINFOEXW& osvi) {
    if (osvi.dwMajorVersion == 10) {
        if (osvi.wProductType == VER_NT_WORKSTATION) {
            return osvi.dwBuildNumber >= 22000 ? "Microsoft Windows 11" : "Microsoft Windows 10";
        }
        if (osvi.dwBuildNumber >= 26100) {
            return "Microsoft Windows Server 2025";
        }
        if (osvi.dwBuildNumber >= 20348) {
            return "Microsoft Windows Server 2022";
        }
        if (osvi.dwBuildNumber >= 17763) {
            return "Microsoft Windows Server 2019";
        }
        return "Microsoft Windows Server 2016";
    }
    if (osvi.dwMajorVersion == 6) {
        switch (osvi.dwMinorVersion) {
        case 3: return osvi.wProductType == VER_NT_WORKSTATION ? "Microsoft Windows 8.1" : "Microsoft Windows Server 2012 R2";
        case 2: return osvi.wProductType == VER_NT_WORKSTATION ? "Microsoft Windows 8" : "Microsoft Windows Server 2012";
        case 1: return osvi.wProductType == VER_NT_WORKSTATION ? "Microsoft Windows 7" : "Microsoft Windows Server 2008 R2";
        case 0: return osvi.wProductType == VER_NT_WORKSTATION ? "Microsoft Windows Vista" : "Microsoft Windows Server 2008";
        default: break;
        }
    }
    if (osvi.dwMajorVersion == 5) {
        switch (osvi.dwMinorVersion) {
        case 2: return "Microsoft Windows Server 2003";
        case 1: return "Microsoft Windows XP";
        case 0: return "Microsoft Windows 2000";
        default: break;
        }
    }
    return "Microsoft Windows";
}

void fetch_system_info(SysInfoData& out) {
    OSVERSIONINFOEXW osvi{};
    osvi.dwOSVersionInfoSize = sizeof(osvi);
    bool gotVer = false;

    if (HMODULE hNtdll = ::GetModuleHandleW(L"ntdll.dll")) {
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
        const auto fn = reinterpret_cast<RtlGetVersionFn>(
            ::GetProcAddress(hNtdll, "RtlGetVersion"));
        if (fn && fn(&osvi) == 0) {
            gotVer = true;
        }
    }

    constexpr const wchar_t* kCvKey = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::string productName = read_reg_string(HKEY_LOCAL_MACHINE, kCvKey, L"ProductName");
    if (!productName.empty()) {
        // Windows 11 keeps "Windows 10 ..." in registry ProductName; normalize for build >= 22000.
        if (gotVer && osvi.dwMajorVersion == 10 && osvi.dwBuildNumber >= 22000 &&
            osvi.wProductType == VER_NT_WORKSTATION) {
            const auto pos = productName.find("Windows 10");
            if (pos != std::string::npos) {
                productName.replace(pos, 10, "Windows 11");
            }
        }
        if (productName.starts_with("Windows ")) {
            productName.insert(0, "Microsoft ");
        }
        out.osName = std::move(productName);
    } else if (gotVer) {
        out.osName = fallback_win_os_name(osvi);
    }

    if (gotVer) {
        out.version = std::to_string(osvi.dwMajorVersion) + "." + std::to_string(osvi.dwMinorVersion);
        out.buildNumber = static_cast<std::int32_t>(osvi.dwBuildNumber);
        if (osvi.szCSDVersion[0] != L'\0') {
            out.servicePack = edk::os::from_wide(osvi.szCSDVersion);
        }
    }
    if (out.servicePack.empty()) {
        out.servicePack = read_reg_string(HKEY_LOCAL_MACHINE, kCvKey, L"CSDVersion");
    }

    // Current user name
    DWORD userLen = 256;
    std::wstring userBuf(userLen, L'\0');
    BOOL gotUser = ::GetUserNameW(userBuf.data(), &userLen);
    if (!gotUser && ::GetLastError() == ERROR_INSUFFICIENT_BUFFER && userLen > 0) {
        userBuf.resize(userLen);
        gotUser = ::GetUserNameW(userBuf.data(), &userLen);
    }
    if (gotUser && userLen > 1) {
        out.curUserName = edk::os::from_wide(std::wstring_view(userBuf.data(), userLen - 1));
    }

    // Windows directory
    const UINT winDirNeed = ::GetWindowsDirectoryW(nullptr, 0);
    if (winDirNeed > 0) {
        std::wstring buf(winDirNeed, L'\0');
        const UINT written = ::GetWindowsDirectoryW(buf.data(), winDirNeed);
        if (written > 0 && written < winDirNeed) {
            out.windowsFolder = edk::os::from_wide(std::wstring_view(buf.data(), written));
        }
    }

    // System directory
    const UINT sysDirNeed = ::GetSystemDirectoryW(nullptr, 0);
    if (sysDirNeed > 0) {
        std::wstring buf(sysDirNeed, L'\0');
        const UINT written = ::GetSystemDirectoryW(buf.data(), sysDirNeed);
        if (written > 0 && written < sysDirNeed) {
            out.sysFolder = edk::os::from_wide(std::wstring_view(buf.data(), written));
        }
    }

    out.codePage = static_cast<std::int32_t>(::GetACP());

    out.localLanguage = query_locale_str(LOCALE_SLOCALIZEDDISPLAYNAME);
    if (out.localLanguage.empty()) {
        out.localLanguage = query_locale_str(LOCALE_SLOCALIZEDLANGUAGENAME);
    }

    const std::string countryCodeStr = query_locale_str(LOCALE_ICOUNTRY);
    if (!countryCodeStr.empty()) {
        out.countryCode = static_cast<std::int32_t>(std::strtol(countryCodeStr.c_str(), nullptr, 10));
    }

    out.country = query_locale_str(LOCALE_SLOCALIZEDCOUNTRYNAME);
    out.currency = query_locale_str(LOCALE_SCURRENCY);
    out.dateFormat = query_locale_str(LOCALE_SLONGDATE);
    if (out.dateFormat.empty()) {
        out.dateFormat = query_locale_str(LOCALE_SSHORTDATE);
    }
    out.timeFormat = query_locale_str(LOCALE_STIMEFORMAT);

    TIME_ZONE_INFORMATION tzi{};
    const DWORD tzResult = ::GetTimeZoneInformation(&tzi);
    if (tzResult != TIME_ZONE_ID_INVALID) {
        if (tzi.StandardName[0] != L'\0') {
            out.timeZone = edk::os::from_wide(tzi.StandardName);
        } else if (tzi.DaylightName[0] != L'\0') {
            out.timeZone = edk::os::from_wide(tzi.DaylightName);
        }
    }
}

#elif defined(__linux__)

[[nodiscard]] std::string trim_copy(std::string_view sv) {
    const auto first = sv.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) {
        return {};
    }
    const auto last = sv.find_last_not_of(" \t\r\n");
    return std::string(sv.substr(first, last - first + 1));
}

[[nodiscard]] std::string strip_quotes(std::string_view sv) {
    if (sv.size() >= 2 &&
        ((sv.front() == '"' && sv.back() == '"') || (sv.front() == '\'' && sv.back() == '\''))) {
        sv.remove_prefix(1);
        sv.remove_suffix(1);
    }
    return std::string(sv);
}

[[nodiscard]] std::int32_t country_dial_code(std::string_view iso2) noexcept {
    struct Entry { const char* code; std::int32_t dial; };
    static constexpr Entry kTable[] = {
        {"CN", 86}, {"US", 1},  {"CA", 1},  {"GB", 44}, {"UK", 44},
        {"JP", 81}, {"KR", 82}, {"DE", 49}, {"FR", 33}, {"RU", 7},
        {"TW", 886}, {"HK", 852}, {"MO", 853}, {"SG", 65}, {"AU", 61},
        {"NZ", 64}, {"IN", 91}, {"BR", 55}, {"IT", 39}, {"ES", 34},
        {"NL", 31}, {"SE", 46}, {"CH", 41}, {"PL", 48}, {"MX", 52},
    };
    for (const auto& e : kTable) {
        if (iso2 == e.code) {
            return e.dial;
        }
    }
    return 0;
}

[[nodiscard]] std::int32_t codeset_to_codepage(std::string_view cs) {
    std::string upper;
    upper.reserve(cs.size());
    for (unsigned char ch : cs) {
        upper.push_back(static_cast<char>(std::toupper(ch)));
    }
    if (upper == "UTF-8" || upper == "UTF8") return 65001;
    if (upper == "GB18030") return 54936;
    if (upper == "GBK" || upper == "GB2312" || upper == "CP936") return 936;
    if (upper == "BIG5") return 950;
    if (upper == "SHIFT_JIS" || upper == "SJIS") return 932;
    if (upper == "EUC-KR") return 949;
    if (upper == "ISO-8859-1" || upper == "LATIN1") return 1252;
    return 65001;
}

[[nodiscard]] std::string detect_linux_timezone() {
    {
        std::ifstream ifs("/etc/timezone");
        std::string line;
        if (ifs && std::getline(ifs, line)) {
            std::string trimmed = trim_copy(line);
            if (!trimmed.empty()) {
                return trimmed;
            }
        }
    }
    char linkBuf[512]{};
    const ssize_t n = ::readlink("/etc/localtime", linkBuf, sizeof(linkBuf) - 1);
    if (n > 0) {
        linkBuf[n] = '\0';
        const std::string_view sv(linkBuf, static_cast<std::size_t>(n));
        constexpr std::string_view kMarker = "zoneinfo/";
        const auto pos = sv.find(kMarker);
        if (pos != std::string_view::npos) {
            return std::string(sv.substr(pos + kMarker.size()));
        }
    }
    ::tzset();
    if (tzname[0] && tzname[0][0] != '\0') {
        return tzname[0];
    }
    return "UTC";
}

void fetch_system_info(SysInfoData& out) {
    // Parse /etc/os-release (or /usr/lib/os-release)
    std::string prettyName;
    std::string distName;
    std::string distVer;
    std::string codename;
    for (const char* path : {"/etc/os-release", "/usr/lib/os-release"}) {
        std::ifstream ifs(path);
        if (!ifs) {
            continue;
        }
        std::string line;
        while (std::getline(ifs, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos) {
                continue;
            }
            const std::string key = trim_copy(std::string_view(line).substr(0, eq));
            const std::string val = strip_quotes(trim_copy(std::string_view(line).substr(eq + 1)));
            if (key == "PRETTY_NAME") prettyName = val;
            else if (key == "NAME") distName = val;
            else if (key == "VERSION") distVer = val;
            else if (key == "VERSION_CODENAME") codename = val;
        }
        break;
    }

    utsname uts{};
    if (::uname(&uts) == 0) {
        out.version = uts.release;
        if (prettyName.empty()) {
            out.osName = distName.empty() ? std::string(uts.sysname)
                                          : (distVer.empty() ? distName : (distName + " " + distVer));
        } else {
            out.osName = prettyName;
        }
        // Extract numeric build/release token (after '-' if present, else 3rd dot segment)
        const std::string_view rel(uts.release);
        const auto dash = rel.find('-');
        if (dash != std::string_view::npos && dash + 1 < rel.size()) {
            out.buildNumber = static_cast<std::int32_t>(std::strtol(uts.release + dash + 1, nullptr, 10));
        } else {
            const auto dot1 = rel.find('.');
            const auto dot2 = (dot1 != std::string_view::npos) ? rel.find('.', dot1 + 1) : std::string_view::npos;
            if (dot2 != std::string_view::npos && dot2 + 1 < rel.size()) {
                out.buildNumber = static_cast<std::int32_t>(std::strtol(uts.release + dot2 + 1, nullptr, 10));
            }
        }
    } else if (!prettyName.empty()) {
        out.osName = prettyName;
    } else {
        out.osName = "Linux";
    }
    out.servicePack = codename;

    // Current user name
    {
        passwd pwd{};
        passwd* res = nullptr;
        std::vector<char> buf(1024);
        while (::getpwuid_r(::geteuid(), &pwd, buf.data(), buf.size(), &res) == ERANGE) {
            if (buf.size() >= 65536) {
                break;
            }
            buf.resize(buf.size() * 2);
        }
        if (res && res->pw_name) {
            out.curUserName = res->pw_name;
        } else if (const char* u = std::getenv("USER"); u && *u) {
            out.curUserName = u;
        } else if (const char* l = std::getenv("LOGNAME"); l && *l) {
            out.curUserName = l;
        }
    }

    out.windowsFolder = "/";
    out.sysFolder = "/usr";

    // Locale (thread-safe via newlocale/nl_langinfo_l)
    const char* envLang = std::getenv("LC_ALL");
    if (!envLang || !*envLang) envLang = std::getenv("LC_MESSAGES");
    if (!envLang || !*envLang) envLang = std::getenv("LANG");
    out.localLanguage = (envLang && *envLang) ? std::string(envLang) : std::string("C");

    // Extract country tag from e.g. zh_CN.UTF-8 -> CN
    {
        std::string_view lv(out.localLanguage);
        const auto dot = lv.find('.');
        if (dot != std::string_view::npos) lv = lv.substr(0, dot);
        const auto at = lv.find('@');
        if (at != std::string_view::npos) lv = lv.substr(0, at);
        const auto us = lv.find('_');
        if (us != std::string_view::npos && us + 1 < lv.size()) {
            std::string cc(lv.substr(us + 1));
            std::transform(cc.begin(), cc.end(), cc.begin(),
                           [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            out.country = cc;
            out.countryCode = country_dial_code(cc);
        }
    }

    locale_t loc = ::newlocale(LC_ALL_MASK, "", static_cast<locale_t>(0));
    if (loc != static_cast<locale_t>(0)) {
        if (const char* cs = ::nl_langinfo_l(CODESET, loc); cs && *cs) {
            out.codePage = codeset_to_codepage(cs);
        }
        if (const char* cur = ::nl_langinfo_l(CRNCYSTR, loc); cur && *cur) {
            std::string_view cv(cur);
            if (!cv.empty() && (cv.front() == '-' || cv.front() == '+' || cv.front() == '.')) {
                cv.remove_prefix(1);
            }
            out.currency = std::string(cv);
        }
        if (const char* df = ::nl_langinfo_l(D_FMT, loc); df && *df) {
            out.dateFormat = df;
        }
        if (const char* tf = ::nl_langinfo_l(T_FMT, loc); tf && *tf) {
            out.timeFormat = tf;
        }
        ::freelocale(loc);
    }
    if (out.codePage == 0) {
        out.codePage = 65001;
    }

    out.timeZone = detect_linux_timezone();
}

#else

void fetch_system_info(SysInfoData&) {}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        *result = {};
    }
    auto* out = edk::get_compound_param<eapi::SystemInfo>(args, argc, 0);
    if (!out) {
        return;
    }

    SysInfoData data{};
    fetch_system_info(data);

    edk::set_text_field(out->OsName, data.osName);
    edk::set_text_field(out->Version, data.version);
    out->BuildNumber = data.buildNumber;
    edk::set_text_field(out->ServicePack, data.servicePack);
    edk::set_text_field(out->CurUserName, data.curUserName);
    edk::set_text_field(out->WindowsFolder, data.windowsFolder);
    edk::set_text_field(out->SysFolder, data.sysFolder);
    out->CodePage = data.codePage;
    edk::set_text_field(out->LocalLanguage, data.localLanguage);
    out->CountryCode = data.countryCode;
    edk::set_text_field(out->Country, data.country);
    edk::set_text_field(out->Currency, data.currency);
    edk::set_text_field(out->DateFormat, data.dateFormat);
    edk::set_text_field(out->TimeFormat, data.timeFormat);
    edk::set_text_field(out->TimeZone, data.timeZone);
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "系统信息",
        .m_szExplain = "待取得的系统信息。",
        .m_dtType = abi::local_type(3),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取系统信息",
    .m_szEgName = "GetSystemInfo",
    .m_szExplain = "取系统信息。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(),
    .m_dtRetValType = abi::sdt_null,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 14, eapi_fnGetSystemInfo,
    implement, command)
