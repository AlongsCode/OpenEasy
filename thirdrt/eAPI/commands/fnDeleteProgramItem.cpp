#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <objbase.h>
#include <shlobj.h>
#endif

// 命令 40「删除程序项」

namespace {

#if defined(_WIN32)

bool is_safe_relative_subpath(const std::filesystem::path& rel) {
    if (rel.empty() || rel.is_absolute() || rel.has_root_name() || rel.has_root_directory()) {
        return false;
    }
    bool hasComponent = false;
    for (const auto& part : rel) {
        const std::wstring s = part.wstring();
        if (s.empty() || s == L"." || s == L".." || s.back() == L'.' || s.back() == L' ') {
            return false;
        }
        bool hasNonDotSpace = false;
        for (wchar_t ch : s) {
            if (ch < 0x20 || ch == L':' || ch == L'*' || ch == L'?' || ch == L'"' ||
                ch == L'<' || ch == L'>' || ch == L'|') {
                return false;
            }
            if (ch != L'.' && ch != L' ') {
                hasNonDotSpace = true;
            }
        }
        if (!hasNonDotSpace) {
            return false;
        }
        hasComponent = true;
    }
    return hasComponent;
}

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

std::filesystem::path get_program_base_folder(std::int32_t pos) {
    const KNOWNFOLDERID* fid = nullptr;
    switch (pos) {
    case 0:
        fid = &FOLDERID_StartMenu;
        break;
    case 1:
        fid = &FOLDERID_Programs;
        break;
    case 2:
        fid = &FOLDERID_Desktop;
        break;
    default:
        return {};
    }

    PWSTR raw = nullptr;
    if (FAILED(::SHGetKnownFolderPath(*fid, KF_FLAG_DEFAULT, nullptr, &raw)) || !raw) {
        return {};
    }
    std::filesystem::path out(raw);
    ::CoTaskMemFree(raw);
    return out;
}

#endif

bool fnDeleteProgramItem(
    std::string_view groupName,
    std::string_view itemName,
    std::optional<std::int32_t> position) {
#if defined(_WIN32)
    if (itemName.empty()) {
        return false;
    }

    const std::wstring itemW = edk::os::to_wide(itemName);
    if (!is_safe_filename_w(itemW)) {
        return false;
    }

    const std::filesystem::path baseDir = get_program_base_folder(position.value_or(0));
    if (baseDir.empty()) {
        return false;
    }

    std::filesystem::path groupDir = baseDir;
    if (!groupName.empty()) {
        const std::filesystem::path relGroup(edk::os::to_wide(groupName));
        if (!is_safe_relative_subpath(relGroup)) {
            return false;
        }
        groupDir /= relGroup;
    }

    std::wstring lnkName = itemW;
    if (!ends_with_lnk_ci(lnkName)) {
        lnkName += L".lnk";
    }
    const std::filesystem::path lnkPath = groupDir / lnkName;

    if (!::DeleteFileW(lnkPath.c_str())) {
        return false;
    }

    ::SHChangeNotify(SHCNE_DELETE | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, lnkPath.c_str(), nullptr);
    ::SHChangeNotify(SHCNE_UPDATEDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, groupDir.c_str(), nullptr);
    return true;
#else
    (void)groupName;
    (void)itemName;
    (void)position;
    return false;
#endif
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
const abi::arg_info arguments[] = {
    {
        .m_szName = "程序组名称",
        .m_szExplain = "程序项所在程序组的名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "程序项名称",
        .m_szExplain = "要删除的程序项名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "位置",
        .m_szExplain = "程序项的起始位置。可以为以下常量值之一：0、#接口常量.开始菜单；1、#接口常量.开始菜单程序；2、#接口常量.桌面。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "删除程序项",
    .m_szEgName = "DeleteProgramItem",
    .m_szExplain = "在指定的程序组中删除指定的程序项。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 40, eapi_fnDeleteProgramItem,
    edk::detail::invoke_thunk<&fnDeleteProgramItem>, command)
