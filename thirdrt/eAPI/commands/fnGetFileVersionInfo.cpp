#include "../library.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <cwchar>
#include <winver.h>
#endif

// 命令 16「取文件版本信息」

namespace {

void clear_version_info(eapi::FileVersionInfo& out) noexcept {
    edk::set_text_field(out.FileVersion, "");
    edk::set_text_field(out.FileDescription, "");
    edk::set_text_field(out.InternalName, "");
    edk::set_text_field(out.CompanyName, "");
    edk::set_text_field(out.LegalCopyright, "");
    edk::set_text_field(out.LegalTrademarks, "");
    edk::set_text_field(out.OriginalFilename, "");
    edk::set_text_field(out.ProductName, "");
    edk::set_text_field(out.ProductVersion, "");
    edk::set_text_field(out.Language, "");
    edk::set_text_field(out.Comments, "");
}

#if defined(_WIN32)

struct LangAndCodePage {
    WORD wLanguage;
    WORD wCodePage;
};

[[nodiscard]] std::wstring format_lang_cp_prefix(WORD lang, WORD cp) {
    static constexpr wchar_t kHex[] = L"0123456789abcdef";
    std::wstring out = L"\\StringFileInfo\\00000000\\";
    constexpr std::size_t kBase = 16; // after "\\StringFileInfo\\"
    for (int i = 0; i < 4; ++i) {
        out[kBase + static_cast<std::size_t>(3 - i)] = kHex[(lang >> (i * 4)) & 0xFu];
        out[kBase + 4 + static_cast<std::size_t>(3 - i)] = kHex[(cp >> (i * 4)) & 0xFu];
    }
    return out;
}

[[nodiscard]] std::string query_ver_field(
    const void* verData,
    const std::vector<std::wstring>& prefixes,
    const wchar_t* fieldName) {
    for (const auto& prefix : prefixes) {
        const std::wstring subBlock = prefix + fieldName;
        LPVOID valPtr = nullptr;
        UINT valLen = 0;
        if (::VerQueryValueW(verData, subBlock.c_str(), &valPtr, &valLen) &&
            valPtr != nullptr && valLen > 0) {
            const auto* wstr = static_cast<const wchar_t*>(valPtr);
            const std::size_t actualLen = ::wcsnlen(wstr, static_cast<std::size_t>(valLen));
            if (actualLen > 0) {
                return edk::os::from_wide(std::wstring_view(wstr, actualLen));
            }
        }
    }
    return {};
}

[[nodiscard]] std::string format_fixed_version(DWORD ms, DWORD ls) {
    return std::to_string(HIWORD(ms)) + "." +
           std::to_string(LOWORD(ms)) + "." +
           std::to_string(HIWORD(ls)) + "." +
           std::to_string(LOWORD(ls));
}

bool fetch_file_version_info(std::string_view filePathUtf8, eapi::FileVersionInfo& out) {
    clear_version_info(out);
    if (filePathUtf8.empty()) {
        return false;
    }

    const std::wstring wpath = edk::os::to_wide(filePathUtf8);
    if (wpath.empty()) {
        return false;
    }

    DWORD dummyHandle = 0;
    const DWORD infoSize = ::GetFileVersionInfoSizeW(wpath.c_str(), &dummyHandle);
    if (infoSize == 0) {
        return false;
    }

    std::vector<std::uint8_t> verBuf(infoSize, 0);
    if (!::GetFileVersionInfoW(wpath.c_str(), 0, infoSize, verBuf.data())) {
        return false;
    }

    std::vector<std::wstring> prefixes;
    std::string languageText;

    LPVOID transPtr = nullptr;
    UINT transBytes = 0;
    if (::VerQueryValueW(verBuf.data(), L"\\VarFileInfo\\Translation", &transPtr, &transBytes) &&
        transPtr != nullptr && transBytes >= sizeof(LangAndCodePage)) {
        const auto* pairs = static_cast<const LangAndCodePage*>(transPtr);
        const std::size_t count = transBytes / sizeof(LangAndCodePage);
        prefixes.reserve(count + 4);
        for (std::size_t i = 0; i < count; ++i) {
            prefixes.push_back(format_lang_cp_prefix(pairs[i].wLanguage, pairs[i].wCodePage));

            wchar_t langBuf[256]{};
            const DWORD langLen = ::VerLanguageNameW(
                pairs[i].wLanguage, langBuf, static_cast<DWORD>(std::size(langBuf)));
            if (langLen > 0) {
                if (!languageText.empty()) {
                    languageText += ",";
                }
                languageText += edk::os::from_wide(std::wstring_view(langBuf, langLen));
            }
        }
    }

    // Standard fallback codepages in case Translation is absent or mismatches StringFileInfo
    prefixes.emplace_back(L"\\StringFileInfo\\080404b0\\");
    prefixes.emplace_back(L"\\StringFileInfo\\040904b0\\");
    prefixes.emplace_back(L"\\StringFileInfo\\040904e4\\");
    prefixes.emplace_back(L"\\StringFileInfo\\000004b0\\");

    std::string fileVersion = query_ver_field(verBuf.data(), prefixes, L"FileVersion");
    std::string productVersion = query_ver_field(verBuf.data(), prefixes, L"ProductVersion");

    if (fileVersion.empty() || productVersion.empty()) {
        LPVOID fixedPtr = nullptr;
        UINT fixedLen = 0;
        if (::VerQueryValueW(verBuf.data(), L"\\", &fixedPtr, &fixedLen) &&
            fixedPtr != nullptr && fixedLen >= sizeof(VS_FIXEDFILEINFO)) {
            const auto* ffi = static_cast<const VS_FIXEDFILEINFO*>(fixedPtr);
            if (fileVersion.empty()) {
                fileVersion = format_fixed_version(ffi->dwFileVersionMS, ffi->dwFileVersionLS);
            }
            if (productVersion.empty()) {
                productVersion = format_fixed_version(ffi->dwProductVersionMS, ffi->dwProductVersionLS);
            }
        }
    }

    edk::set_text_field(out.FileVersion, fileVersion);
    edk::set_text_field(out.FileDescription, query_ver_field(verBuf.data(), prefixes, L"FileDescription"));
    edk::set_text_field(out.InternalName, query_ver_field(verBuf.data(), prefixes, L"InternalName"));
    edk::set_text_field(out.CompanyName, query_ver_field(verBuf.data(), prefixes, L"CompanyName"));
    edk::set_text_field(out.LegalCopyright, query_ver_field(verBuf.data(), prefixes, L"LegalCopyright"));
    edk::set_text_field(out.LegalTrademarks, query_ver_field(verBuf.data(), prefixes, L"LegalTrademarks"));
    edk::set_text_field(out.OriginalFilename, query_ver_field(verBuf.data(), prefixes, L"OriginalFilename"));
    edk::set_text_field(out.ProductName, query_ver_field(verBuf.data(), prefixes, L"ProductName"));
    edk::set_text_field(out.ProductVersion, productVersion);
    edk::set_text_field(out.Language, languageText);
    edk::set_text_field(out.Comments, query_ver_field(verBuf.data(), prefixes, L"Comments"));
    return true;
}

#endif

void implement(
    abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) {
    if (result) {
        result->m_bool = 0;
    }
    auto* out = edk::get_compound_param<eapi::FileVersionInfo>(args, argc, 1);
    if (!out) {
        return;
    }

#if defined(_WIN32)
    std::string_view filePath;
    if (args && argc >= 1 && args[0].m_dtDataType != abi::sdt_null && args[0].m_pText) {
        filePath = args[0].m_pText;
    }
    const bool ok = fetch_file_version_info(filePath, *out);
    if (result) {
        result->m_bool = ok ? 1 : 0;
    }
#else
    clear_version_info(*out);
    if (result) {
        result->m_bool = 0;
    }
#endif
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "文件名",
        .m_szExplain = "要取得版本信息的文件名。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "文件版本信息",
        .m_szExplain = "待取得的文件版本信息。",
        .m_dtType = abi::local_type(4),
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "取文件版本信息",
    .m_szEgName = "GetFileVersionInfo",
    .m_szExplain = "",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_win_only(),
    .m_dtRetValType = abi::sdt_bool,
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
    .m_nArgCount = static_cast<std::int32_t>(std::size(arguments)),
    .m_pBeginArgInfo = arguments,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 16, eapi_fnGetFileVersionInfo,
    implement, command)
