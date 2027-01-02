#pragma once

// Windows 宿主工具链探测公共环境与进程辅助函数。
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <initializer_list>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace openeasy::desktop_paths {
namespace fs = std::filesystem;

inline std::wstring variable(const wchar_t *name) {
    DWORD length = ::GetEnvironmentVariableW(name, nullptr, 0);
    if (!length) return {};
    std::wstring result(length, L'\0');
    const DWORD copied = ::GetEnvironmentVariableW(name, result.data(), length);
    if (copied >= length) return {};
    result.resize(copied);
    return result;
}

inline std::wstring trim_ws(std::wstring s) {
    while (!s.empty() && std::iswspace(s.back())) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::iswspace(s[i])) ++i;
    return s.substr(i);
}

inline std::wstring strip_quotes_and_slashes(std::wstring s) {
    s = trim_ws(std::move(s));
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"')
        s = s.substr(1, s.size() - 2);
    while (!s.empty() && (s.back() == L'\\' || s.back() == L'/'))
        s.pop_back();
    return s;
}

inline bool file(const fs::path &p) {
    std::error_code ec;
    return !p.empty() && fs::is_regular_file(p, ec) && !ec;
}

inline bool dir_exists(const fs::path &p) {
    std::error_code ec;
    return !p.empty() && fs::is_directory(p, ec) && !ec;
}

inline bool contains_all(const fs::path &dir, std::initializer_list<const wchar_t *> names) {
    if (!dir_exists(dir)) return false;
    for (const wchar_t *name : names)
        if (!file(dir / name)) return false;
    return true;
}

inline bool is_portable_root(const fs::path &root) {
    return !root.empty() && file(root / L"portable");
}

inline std::vector<fs::path> directories(const fs::path &parent) {
    std::vector<fs::path> out;
    std::error_code ec;
    for (fs::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) out.push_back(it->path());
    }
    return out;
}

inline std::vector<unsigned long> parse_version_parts(const std::wstring &name) {
    std::vector<unsigned long> parts;
    for (size_t i = 0; i < name.size(); ++i) {
        if (std::iswdigit(name[i]) && (i == 0 || !std::iswdigit(name[i - 1]))) {
            parts.push_back(std::wcstoul(name.c_str() + i, nullptr, 10));
        }
    }
    return parts;
}

inline void sort_dirs_newest_first(std::vector<fs::path> &dirs) {
    std::sort(dirs.begin(), dirs.end(), [](const fs::path &a, const fs::path &b) {
        const auto pa = parse_version_parts(a.filename().wstring());
        const auto pb = parse_version_parts(b.filename().wstring());
        if (pa != pb) return pa > pb;
        return _wcsicmp(a.filename().c_str(), b.filename().c_str()) > 0;
    });
}

inline fs::path program_files_64() {
    auto p = variable(L"ProgramW6432");
    if (p.empty()) p = variable(L"ProgramFiles");
    return p.empty() ? fs::path{} : fs::path(p);
}

inline fs::path program_files_x86() {
    auto p = variable(L"ProgramFiles(x86)");
    if (p.empty()) p = variable(L"ProgramFiles");
    return p.empty() ? fs::path{} : fs::path(p);
}

inline std::wstring utf8_to_wide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

inline std::string run_stdout_capture(const fs::path &exe,
                                      const std::wstring &args,
                                      DWORD timeoutMs = 5000) {
    if (!file(exe)) return {};
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    if (!::CreatePipe(&readPipe, &writePipe, &sa, 0)) return {};
    ::SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = writePipe;
    si.hStdError = writePipe;
    si.hStdInput = ::GetStdHandle(STD_INPUT_HANDLE);

    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    if (!args.empty()) {
        cmd += L" ";
        cmd += args;
    }

    PROCESS_INFORMATION pi{};
    const BOOL ok = ::CreateProcessW(
        exe.c_str(), cmd.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW, nullptr,
        exe.has_parent_path() ? exe.parent_path().c_str() : nullptr,
        &si, &pi);
    ::CloseHandle(writePipe);
    if (!ok) {
        ::CloseHandle(readPipe);
        return {};
    }

    std::string output;
    const ULONGLONG deadline = ::GetTickCount64() + timeoutMs;
    char buf[4096];
    for (;;) {
        DWORD avail = 0;
        if (::PeekNamedPipe(readPipe, nullptr, 0, nullptr, &avail, nullptr) && avail > 0) {
            DWORD got = 0;
            if (::ReadFile(readPipe, buf, static_cast<DWORD>(std::min<DWORD>(avail, sizeof(buf))), &got, nullptr) && got > 0) {
                if (output.size() < 64 * 1024)
                    output.append(buf, got);
                continue;
            }
        }
        if (::WaitForSingleObject(pi.hProcess, 10) == WAIT_OBJECT_0) {
            for (;;) {
                DWORD availAfter = 0;
                if (!::PeekNamedPipe(readPipe, nullptr, 0, nullptr, &availAfter, nullptr) || availAfter == 0)
                    break;
                DWORD got = 0;
                if (!::ReadFile(readPipe, buf, static_cast<DWORD>(std::min<DWORD>(availAfter, sizeof(buf))), &got, nullptr) || got == 0)
                    break;
                if (output.size() < 64 * 1024)
                    output.append(buf, got);
            }
            break;
        }
        if (::GetTickCount64() >= deadline) {
            ::TerminateProcess(pi.hProcess, 1);
            output.clear();
            break;
        }
    }

    DWORD exitCode = 1;
    ::GetExitCodeProcess(pi.hProcess, &exitCode);
    ::CloseHandle(pi.hProcess);
    ::CloseHandle(pi.hThread);
    ::CloseHandle(readPipe);
    return exitCode == 0 ? output : std::string{};
}

inline std::vector<fs::path> split_path_env() {
    std::vector<fs::path> out;
    std::wistringstream iss(variable(L"PATH"));
    for (std::wstring entry; std::getline(iss, entry, L';');) {
        entry = strip_quotes_and_slashes(std::move(entry));
        if (!entry.empty()) out.emplace_back(entry);
    }
    return out;
}

inline fs::path resolve_exe_in_hint(const fs::path &hint, const wchar_t *exeName) {
    if (hint.empty()) return {};
    if (file(hint)) return hint;
    if (dir_exists(hint) && file(hint / exeName)) return hint / exeName;
    return {};
}

} // namespace openeasy::desktop_paths
