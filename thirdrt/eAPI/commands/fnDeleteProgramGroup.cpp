#include "../library.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <cwchar>
#include <objbase.h>
#include <shlobj.h>
#endif

// 命令 38「删除程序组」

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

std::wstring get_full_path_w(const std::wstring& path) {
    const DWORD needed = ::GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return {};
    }
    std::wstring buf(needed, L'\0');
    const DWORD written = ::GetFullPathNameW(path.c_str(), needed, buf.data(), nullptr);
    if (written == 0 || written >= needed) {
        return {};
    }
    buf.resize(written);
    while (buf.size() > 3 && (buf.back() == L'\\' || buf.back() == L'/')) {
        buf.pop_back();
    }
    return buf;
}

bool is_strict_child_path_w(const std::filesystem::path& baseDir, const std::filesystem::path& targetPath) {
    const std::wstring baseAbs = get_full_path_w(baseDir.wstring());
    const std::wstring targetAbs = get_full_path_w(targetPath.wstring());
    if (baseAbs.empty() || targetAbs.empty() || targetAbs.size() <= baseAbs.size() + 1) {
        return false;
    }
    if (::_wcsnicmp(targetAbs.c_str(), baseAbs.c_str(), baseAbs.size()) != 0) {
        return false;
    }
    return targetAbs[baseAbs.size()] == L'\\';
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

bool remove_directory_recursive_w(const std::wstring& dirPath) {
    std::wstring base = dirPath;
    while (base.size() > 3 && (base.back() == L'\\' || base.back() == L'/')) {
        base.pop_back();
    }

    std::wstring pattern = base + L"\\*";
    WIN32_FIND_DATAW fd{};
    HANDLE hFind = ::FindFirstFileW(pattern.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            if (std::wcscmp(fd.cFileName, L".") == 0 || std::wcscmp(fd.cFileName, L"..") == 0) {
                continue;
            }
            const std::wstring child = base + L"\\" + fd.cFileName;
            const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const bool isReparse = (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;

            if (!isReparse && (fd.dwFileAttributes & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN)) != 0) {
                ::SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
            }

            if (isDir) {
                if (!isReparse) {
                    remove_directory_recursive_w(child);
                } else {
                    ::RemoveDirectoryW(child.c_str());
                }
            } else {
                ::DeleteFileW(child.c_str());
            }
        } while (::FindNextFileW(hFind, &fd));
        ::FindClose(hFind);
    }

    ::SetFileAttributesW(base.c_str(), FILE_ATTRIBUTE_NORMAL);
    return ::RemoveDirectoryW(base.c_str()) != FALSE;
}

#endif

bool fnDeleteProgramGroup(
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

    const std::filesystem::path baseDir = get_program_base_folder(position.value_or(0));
    if (baseDir.empty()) {
        return false;
    }

    const std::filesystem::path fullPath = (baseDir / relPath).lexically_normal();
    if (!is_strict_child_path_w(baseDir, fullPath)) {
        return false;
    }

    const DWORD attrs = ::GetFileAttributesW(fullPath.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        return false;
    }

    bool removed = false;
    if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        removed = (::RemoveDirectoryW(fullPath.c_str()) != FALSE);
    } else {
        removed = remove_directory_recursive_w(fullPath.wstring());
    }
    if (!removed) {
        return false;
    }

    ::SHChangeNotify(SHCNE_RMDIR | SHCNE_INTERRUPT, SHCNF_FLUSH | SHCNF_PATHW, fullPath.c_str(), nullptr);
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
        .m_szExplain = "要删除的程序组名称。",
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
    .m_szName = "删除程序组",
    .m_szEgName = "DeleteProgramGroup",
    .m_szExplain = "在指定的位置删除指定的程序组。成功返回真，失败返回假。",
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

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 38, eapi_fnDeleteProgramGroup,
    edk::detail::invoke_thunk<&fnDeleteProgramGroup>, command)
