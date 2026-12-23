#include "../library.hpp"

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <cwchar>
#include <tlhelp32.h>
#elif defined(__linux__)
#include <charconv>
#include <filesystem>
#include <fstream>
#include <signal.h>
#include <sys/types.h>
#endif

// 命令 11「终止进程」

namespace {

#if defined(_WIN32)

bool terminatePidWin(DWORD pid) noexcept {
    if (pid == 0) {
        return false;
    }
    HANDLE hProc = ::OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (!hProc) {
        return false;
    }
    const BOOL ok = ::TerminateProcess(hProc, 0);
    ::CloseHandle(hProc);
    return ok != FALSE;
}

bool killProcessByNameOrTitleWin(const std::wstring& target) {
    if (target.empty()) {
        return false;
    }

    if (HWND hWnd = ::FindWindowW(nullptr, target.c_str())) {
        DWORD pid = 0;
        ::GetWindowThreadProcessId(hWnd, &pid);
        if (pid != 0 && terminatePidWin(pid)) {
            return true;
        }
    }

    HANDLE hSnap = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return false;
    }

    bool killed = false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (::Process32FirstW(hSnap, &pe)) {
        do {
            if (::_wcsicmp(pe.szExeFile, target.c_str()) == 0) {
                if (terminatePidWin(pe.th32ProcessID)) {
                    killed = true;
                    break;
                }
            }
        } while (::Process32NextW(hSnap, &pe));
    }
    ::CloseHandle(hSnap);
    return killed;
}

#elif defined(__linux__)

bool terminatePidLinux(pid_t pid) noexcept {
    if (pid <= 0) {
        return false;
    }
    return ::kill(pid, SIGKILL) == 0;
}

bool killProcessByNameLinux(std::string_view target) {
    if (target.empty()) {
        return false;
    }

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
        std::int32_t pidVal = 0;
        const auto [ptr, convEc] = std::from_chars(dirName.data(), dirName.data() + dirName.size(), pidVal);
        if (convEc != std::errc{} || ptr != dirName.data() + dirName.size() || pidVal <= 0) {
            continue;
        }

        bool matched = false;
        {
            std::ifstream commFile(entry.path() / "comm");
            std::string comm;
            if (std::getline(commFile, comm)) {
                while (!comm.empty() && (comm.back() == '\n' || comm.back() == '\r')) {
                    comm.pop_back();
                }
                if (comm == target) {
                    matched = true;
                }
            }
        }
        if (!matched) {
            std::error_code linkEc;
            const auto exePath = std::filesystem::read_symlink(entry.path() / "exe", linkEc);
            if (!linkEc && exePath.filename().string() == target) {
                matched = true;
            }
        }

        if (matched && terminatePidLinux(static_cast<pid_t>(pidVal))) {
            return true;
        }
    }
    return false;
}

#endif

bool tryExtractPid(const edk::any_arg& arg, std::int64_t& pidOut) noexcept {
    const auto* raw = arg.raw();
    if (!raw) {
        return false;
    }
    switch (arg.type()) {
    case abi::sdt_byte:
        pidOut = raw->m_byte;
        return true;
    case abi::sdt_short:
        pidOut = raw->m_short;
        return true;
    case abi::sdt_uint16:
        pidOut = raw->m_uint16;
        return true;
    case abi::sdt_int:
        pidOut = raw->m_int;
        return true;
    case abi::sdt_uint32:
        pidOut = raw->m_uint;
        return true;
    case abi::sdt_int64:
        pidOut = raw->m_int64;
        return true;
    case abi::sdt_uint64:
        if (raw->m_uint64 > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
            return false;
        }
        pidOut = static_cast<std::int64_t>(raw->m_uint64);
        return true;
    case abi::sdt_int_ptr:
        pidOut = static_cast<std::int64_t>(raw->m_intptr);
        return true;
    case abi::sdt_ptr:
        if (static_cast<std::uint64_t>(raw->m_uintptr) >
            static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
            return false;
        }
        pidOut = static_cast<std::int64_t>(raw->m_uintptr);
        return true;
    default:
        return false;
    }
}

bool fnKillProcess(edk::any_arg 进程标识) {
    if (进程标识.is_null()) {
        return false;
    }

    std::int64_t pid = 0;
    if (tryExtractPid(进程标识, pid)) {
        if (pid <= 0) {
            return false;
        }
#if defined(_WIN32)
        if (static_cast<std::uint64_t>(pid) >
            static_cast<std::uint64_t>((std::numeric_limits<DWORD>::max)())) {
            return false;
        }
        return terminatePidWin(static_cast<DWORD>(pid));
#elif defined(__linux__)
        if (static_cast<std::uint64_t>(pid) >
            static_cast<std::uint64_t>((std::numeric_limits<pid_t>::max)())) {
            return false;
        }
        return terminatePidLinux(static_cast<pid_t>(pid));
#else
        return false;
#endif
    }

#if defined(_WIN32)
    if (进程标识.type() == abi::sdt_text) {
        return killProcessByNameOrTitleWin(edk::os::to_wide(进程标识.as_text()));
    }
    if (进程标识.type() == abi::sdt_bin) {
        const auto bytes = 进程标识.as_bytes();
        if (bytes.size() < sizeof(wchar_t)) {
            return false;
        }
        const std::size_t count = bytes.size() / sizeof(wchar_t);
        std::wstring wide(count, L'\0');
        std::memcpy(wide.data(), bytes.data(), count * sizeof(wchar_t));
        const std::size_t nulPos = wide.find(L'\0');
        if (nulPos != std::wstring::npos) {
            wide.resize(nulPos);
        }
        return killProcessByNameOrTitleWin(wide);
    }
    return false;
#elif defined(__linux__)
    if (进程标识.type() == abi::sdt_text) {
        return killProcessByNameLinux(进程标识.as_text());
    }
    return false;
#else
    return false;
#endif
}

} // namespace

EDK_DEFINE_NAMED_CMD(eAPI, 11, eapi_fnKillProcess, fnKillProcess,
    (edk::command_desc{"终止进程", "KillProcess",
        "终止指定进程。成功返回真，失败返回假。", 1,
        edk::cmd_state_cross()}),
    edk::arg("进程标识", "要终止进程的进程ID、进程名称或窗口标题。"))
