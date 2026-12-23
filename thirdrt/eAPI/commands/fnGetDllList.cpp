#include "../library.hpp"

#include <string>
#include <unordered_set>
#include <vector>

#if defined(_WIN32)
#include <algorithm>
#include <cwctype>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <charconv>
#include <filesystem>
#include <fstream>
#include <string_view>
#include <unistd.h>
#endif

// 命令 12「取正在使用DLL列表」

namespace {

#if defined(_WIN32)

std::wstring toLowerWide(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        out.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    return out;
}

void collectModulesForPidWin(
    DWORD pid, std::vector<std::string>& out, std::unordered_set<std::wstring>& seen) {
    HANDLE hSnap = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 3; ++attempt) {
        hSnap = ::CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (hSnap != INVALID_HANDLE_VALUE || ::GetLastError() != ERROR_BAD_LENGTH) {
            break;
        }
    }
    if (hSnap == INVALID_HANDLE_VALUE) {
        return;
    }

    MODULEENTRY32W me{};
    me.dwSize = sizeof(me);
    if (::Module32FirstW(hSnap, &me)) {
        do {
            const std::wstring_view pathView(me.szExePath);
            if (pathView.empty()) {
                continue;
            }
            if (seen.insert(toLowerWide(pathView)).second) {
                out.push_back(edk::os::from_wide(pathView));
            }
        } while (::Module32NextW(hSnap, &me));
    }
    ::CloseHandle(hSnap);
}

#elif defined(__linux__)

bool isSharedObjectPath(std::string_view path) noexcept {
    if (path.empty() || path.front() != '/') {
        return false;
    }
    if (path.size() >= 3 && path.substr(path.size() - 3) == ".so") {
        return true;
    }
    return path.find(".so.") != std::string_view::npos;
}

void collectMapsForPidLinux(
    pid_t pid, std::vector<std::string>& out, std::unordered_set<std::string>& seen) {
    std::ifstream ifs("/proc/" + std::to_string(pid) + "/maps");
    if (!ifs.is_open()) {
        return;
    }

    std::string line;
    while (std::getline(ifs, line)) {
        // Format: address perms offset dev inode [pathname]
        std::size_t pos = 0;
        bool hasPath = true;
        for (int field = 0; field < 5; ++field) {
            while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
                ++pos;
            }
            while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
                ++pos;
            }
            if (pos >= line.size()) {
                hasPath = false;
                break;
            }
        }
        if (!hasPath) {
            continue;
        }
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
            ++pos;
        }
        if (pos >= line.size()) {
            continue;
        }

        std::string_view pathView(line.data() + pos, line.size() - pos);
        while (!pathView.empty() && (pathView.back() == '\r' || pathView.back() == '\n' || pathView.back() == ' ')) {
            pathView.remove_suffix(1);
        }
        constexpr std::string_view kDeleted = " (deleted)";
        if (pathView.size() > kDeleted.size() &&
            pathView.substr(pathView.size() - kDeleted.size()) == kDeleted) {
            pathView.remove_suffix(kDeleted.size());
        }

        if (!isSharedObjectPath(pathView)) {
            continue;
        }
        std::string path(pathView);
        if (seen.insert(path).second) {
            out.push_back(std::move(path));
        }
    }
}

#endif

std::vector<std::string> fnGetDllList(std::optional<std::int32_t> 进程标识符) {
    const std::int32_t targetPid = 进程标识符.value_or(-1);
    std::vector<std::string> result;

#if defined(_WIN32)
    std::unordered_set<std::wstring> seen;
    if (targetPid == -1) {
        HANDLE hProcSnap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (hProcSnap != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32W pe{};
            pe.dwSize = sizeof(pe);
            if (::Process32FirstW(hProcSnap, &pe)) {
                do {
                    collectModulesForPidWin(pe.th32ProcessID, result, seen);
                } while (::Process32NextW(hProcSnap, &pe));
            }
            ::CloseHandle(hProcSnap);
        }
    } else if (targetPid >= 0) {
        collectModulesForPidWin(static_cast<DWORD>(targetPid), result, seen);
    }
#elif defined(__linux__)
    std::unordered_set<std::string> seen;
    if (targetPid == -1) {
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator("/proc", ec)) {
            if (ec) {
                break;
            }
            std::error_code entryEc;
            if (!entry.is_directory(entryEc)) {
                continue;
            }
            const std::string dirName = entry.path().filename().string();
            std::int32_t pid = 0;
            const auto [ptr, convEc] = std::from_chars(dirName.data(), dirName.data() + dirName.size(), pid);
            if (convEc != std::errc{} || ptr != dirName.data() + dirName.size() || pid <= 0) {
                continue;
            }
            collectMapsForPidLinux(static_cast<pid_t>(pid), result, seen);
        }
    } else if (targetPid >= 0) {
        const pid_t pid = (targetPid == 0) ? ::getpid() : static_cast<pid_t>(targetPid);
        collectMapsForPidLinux(pid, result, seen);
    }
#else
    (void)targetPid;
#endif

    return result;
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 12, eapi_fnGetDllList, fnGetDllList,
    (edk::command_desc{"取正在使用DLL列表", "GetDllList",
        "取所有正在使用的DLL列表。成功返回DLL列表数组；失败返回空。", 1,
        edk::cmd_state_cross(abi::CommandState::ReturnArray)}),
    edk::arg("进程标识符", "要取得正在使用DLL列表的进程标识符。置-1则取所有正在使用DLL列表。"))
