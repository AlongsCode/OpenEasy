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

// 命令 37「创建程序组」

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

std::filesystem::path get_program_base_folder(std::int32_t pos, DWORD flags) {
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
    if (FAILED(::SHGetKnownFolderPath(*fid, flags, nullptr, &raw)) || !raw) {
        return {};
    }
    std::filesystem::path out(raw);
    ::CoTaskMemFree(raw);
    return out;
}

#endif

bool fnCreateProgramGroup(
    std::string_view groupName,
    std::optional<std::int32_t> position) {
#if defined(_WIN32)
    if (groupName.empty()) {
        return false;
    }

    const std::wstring groupW = edk::os::to_wide(groupName);
    const std::filesystem::path relPath(groupW);
    if (!is_safe_relative_subpath(relPath)) {
        return false;
    }

    const std::filesystem::path baseDir = get_program_base_folder(position.value_or(0), KF_FLAG_CREATE);
    if (baseDir.empty()) {
        return false;
    }

    const std::filesystem::path fullPath = baseDir / relPath;
    std::error_code ec;
    const bool created = std::filesystem::create_directories(fullPath, ec);
    if (ec || !created) {
        return false;
    }

    ::SHChangeNotify(SHCNE_MKDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, fullPath.c_str(), nullptr);
    ::SHChangeNotify(SHCNE_UPDATEDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, fullPath.parent_path().c_str(), nullptr);
    return true;
#else
    (void)groupName;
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
        .m_szExplain = "要创建的程序组名称。",
        .m_dtType = abi::sdt_text,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::None,
    },
    {
        .m_szName = "位置",
        .m_szExplain = "程序组的起始位置。可以为以下常量值之一：0、#接口常量.开始菜单；1、#接口常量.开始菜单程序；2、#接口常量.桌面。",
        .m_dtType = abi::sdt_int,
        .m_nDefault = 0,
        .m_dwState = abi::ArgState::DefaultValueEmpty,
    },
};

constexpr abi::cmd_info command{
    .m_szName = "创建程序组",
    .m_szEgName = "CreateProgramGroup",
    .m_szExplain = "在指定的位置建立程序组。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 37, eapi_fnCreateProgramGroup,
    edk::detail::invoke_thunk<&fnCreateProgramGroup>, command)
