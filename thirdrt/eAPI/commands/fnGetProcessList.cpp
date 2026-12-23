#include "../library.hpp"

#include <vector>

#if defined(_WIN32)
#include <tlhelp32.h>
#elif defined(__linux__)
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#endif

// 命令 10「取系统进程列表」

namespace {

#if defined(__linux__)
bool parseLinuxProcEntry(const std::filesystem::path& procDir, std::int32_t pid, eapi::ProcessInfo& out) {
    std::string statLine;
    {
        std::ifstream ifs(procDir / "stat");
        if (!std::getline(ifs, statLine) || statLine.empty()) {
            return false;
        }
    }

    const std::size_t openParen = statLine.find('(');
    const std::size_t closeParen = statLine.rfind(')');
    if (openParen == std::string::npos || closeParen == std::string::npos || closeParen <= openParen) {
        return false;
    }

    std::string exeName;
    {
        std::ifstream commFile(procDir / "comm");
        if (std::getline(commFile, exeName)) {
            while (!exeName.empty() && (exeName.back() == '\n' || exeName.back() == '\r')) {
                exeName.pop_back();
            }
        }
    }
    if (exeName.empty()) {
        exeName = statLine.substr(openParen + 1, closeParen - openParen - 1);
    }

    std::int32_t ppid = 0;
    std::int32_t priority = 0;
    std::int32_t numThreads = 0;

    if (closeParen + 2 < statLine.size()) {
        std::istringstream iss(statLine.substr(closeParen + 2));
        std::string token;
        // Fields after ") ": index 0=state(3), 1=ppid(4), 15=priority(18), 17=num_threads(20)
        for (int idx = 0; iss >> token && idx <= 17; ++idx) {
            if (idx == 1) {
                std::from_chars(token.data(), token.data() + token.size(), ppid);
            } else if (idx == 15) {
                std::from_chars(token.data(), token.data() + token.size(), priority);
            } else if (idx == 17) {
                std::from_chars(token.data(), token.data() + token.size(), numThreads);
            }
        }
    }

    out.ProcessID = pid;
    out.ExeName = edk::host::clone_text(exeName);
    out.th32ModuleID = 0;
    out.th32ParentProcessID = ppid;
    out.pcPriClassBase = priority;
    out.cntThreads = numThreads;
    return true;
}
#endif

void implement(
    abi::mdata_inf* result, [[maybe_unused]] std::int32_t argc,
    [[maybe_unused]] abi::mdata_inf* args) {
    if (!result) {
        return;
    }

    std::vector<eapi::ProcessInfo> items;

#if defined(_WIN32)
    HANDLE hSnap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (::Process32FirstW(hSnap, &pe)) {
            do {
                eapi::ProcessInfo info{};
                info.ProcessID = static_cast<std::int32_t>(pe.th32ProcessID);
                info.ExeName = edk::host::clone_text(edk::os::from_wide(pe.szExeFile));
                info.th32ModuleID = static_cast<std::int32_t>(pe.th32ModuleID);
                info.th32ParentProcessID = static_cast<std::int32_t>(pe.th32ParentProcessID);
                info.pcPriClassBase = static_cast<std::int32_t>(pe.pcPriClassBase);
                info.cntThreads = static_cast<std::int32_t>(pe.cntThreads);
                items.push_back(info);
            } while (::Process32NextW(hSnap, &pe));
        }
        ::CloseHandle(hSnap);
    }
#elif defined(__linux__)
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
        eapi::ProcessInfo info{};
        if (parseLinuxProcEntry(entry.path(), pid, info)) {
            items.push_back(info);
        }
    }
#endif

    if (!edk::set_compound_ary_result(result, items)) {
        for (auto& item : items) {
            edk::free_text_field(item.ExeName);
        }
    }
}

} // namespace

#ifndef __E_STATIC_LIB
namespace {
constexpr abi::cmd_info command{
    .m_szName = "取系统进程列表",
    .m_szEgName = "GetProcessList",
    .m_szExplain = "取所有正在运行的程序列表。成功返回程序列表数组；失败返回空。",
    .m_shtCategory = 1,
    .m_wState = edk::cmd_state_cross(abi::CommandState::ReturnArray),
    .m_dtRetValType = abi::local_type(8),
    .m_wReserved = 0,
    .m_shtUserLevel = abi::level::simple,
};
} // namespace
#endif

EDK_DEFINE_NAMED_RAW_CMD(eAPI, 10, eapi_fnGetProcessList,
    implement, command)
