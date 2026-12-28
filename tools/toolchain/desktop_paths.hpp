#pragma once

// Windows 宿主。EasyCL（编译器/doctor）与 easy_toolchain（工具链管理器）共用同一套
// Clang / LLD / MSVC / Windows SDK / Git 探测逻辑，彻底消除“检测显示已就绪但编译报错”的口径漂移。
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace openeasy::desktop_paths {
namespace fs = std::filesystem;

inline constexpr int kMinClangMajor = 15; // EasyCL 输出 LLVM 15+ 不透明指针 (ptr) IR

struct ClangProbe {
    fs::path exe;
    int majorVersion = 0;
    std::vector<std::wstring> skipped; // 被跳过的不兼容版本（如 Clang 11-14）
};

struct LldProbe {
    fs::path exe;
    std::vector<std::wstring> prefixArgs; // 多入口 lld.exe 附加 {"-flavor", "link"|"gnu"}
};

struct MsvcProbe {
    fs::path libDir;      // 含目标架构 libcmt.lib / libvcruntime.lib / libcpmt.lib 的目录
    fs::path rootDir;     // MSVC 工具集根或 tools/sdk/lib
    std::wstring version; // 例如 "14.52.37025" 或 "bundled"
    bool bundled = false;
};

struct WinSdkProbe {
    fs::path umLibDir;    // 含 kernel32.lib / user32.lib
    fs::path ucrtLibDir;  // 含 libucrt.lib
    std::wstring version; // 例如 "10.0.26100.0" 或 "bundled"
    bool bundled = false;
};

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

inline std::string run_stdout_capture(const fs::path &exe, const std::wstring &args, DWORD timeoutMs = 5000) {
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
            // Drain any remaining bytes after process exit.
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

inline int parse_clang_major_from_version_output(std::string_view out) {
    // 兼容 "clang version 21.1.8", "Apple clang version 15.0.0", "Ubuntu clang version 18.1.3" 等格式。
    std::string lower(out);
    for (char &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const size_t pos = lower.find("clang version ");
    if (pos == std::string::npos) return 0;
    size_t i = pos + 14;
    while (i < lower.size() && (lower[i] == ' ' || lower[i] == '\t')) ++i;
    if (i >= lower.size() || !std::isdigit(static_cast<unsigned char>(lower[i]))) return 0;
    return static_cast<int>(std::strtol(lower.c_str() + i, nullptr, 10));
}

inline int probe_clang_major_version(const fs::path &clangExe) {
    if (!file(clangExe)) return 0;
    std::error_code ec;
    const fs::path norm = fs::weakly_canonical(clangExe, ec);
    std::wstring key = (ec ? clangExe : norm).wstring();
    for (wchar_t &c : key) c = static_cast<wchar_t>(std::towlower(c));

    static std::mutex cacheMu;
    static std::unordered_map<std::wstring, int> cache;
    {
        std::lock_guard<std::mutex> lock(cacheMu);
        if (auto it = cache.find(key); it != cache.end())
            return it->second;
    }

    const std::string out = run_stdout_capture(clangExe, L"--version", 4000);
    const int major = parse_clang_major_from_version_output(out);
    {
        std::lock_guard<std::mutex> lock(cacheMu);
        cache.emplace(std::move(key), major);
    }
    return major;
}

// 枚举所有通过 vswhere 注册的 Visual Studio / Build Tools 安装目录（按最新优先排序）。
inline std::vector<fs::path> list_vs_installations() {
    std::vector<fs::path> result;
    auto pushUnique = [&](const fs::path &p) {
        if (!dir_exists(p)) return;
        const fs::path norm = p.lexically_normal();
        for (const auto &ex : result)
            if (_wcsicmp(ex.c_str(), norm.c_str()) == 0) return;
        result.push_back(norm);
    };

    const fs::path pfx86 = program_files_x86();
    const fs::path vswhere = pfx86.empty() ? fs::path{} : (pfx86 / L"Microsoft Visual Studio/Installer/vswhere.exe");
    if (file(vswhere)) {
        const std::string out = run_stdout_capture(
            vswhere,
            L"-prerelease -products * -sort -property installationPath -utf8",
            5000);
        std::istringstream iss(out);
        for (std::string line; std::getline(iss, line);) {
            if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
            while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
                line.pop_back();
            if (!line.empty())
                pushUnique(fs::path(utf8_to_wide(line)));
        }
    }

    // vswhere 缺失或部分精简版未注册时的直接目录扫描兜底
    for (const fs::path &pf : {program_files_64(), pfx86}) {
        if (pf.empty()) continue;
        const fs::path vsRoot = pf / L"Microsoft Visual Studio";
        if (!dir_exists(vsRoot)) continue;
        auto years = directories(vsRoot);
        sort_dirs_newest_first(years);
        for (const auto &year : years) {
            for (const auto &edition : directories(year))
                pushUnique(edition);
        }
    }
    return result;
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

inline ClangProbe find_clang(const fs::path &installRoot,
                             const fs::path &selfExeDir = {},
                             int minMajor = kMinClangMajor) {
    ClangProbe result;
    const wchar_t *exeName = L"clang.exe";
    std::vector<std::wstring> seen;

    auto tryCandidate = [&](const fs::path &raw) -> bool {
        const fs::path exe = resolve_exe_in_hint(raw, exeName);
        if (exe.empty()) return false;
        const fs::path norm = exe.lexically_normal();
        std::wstring key = norm.wstring();
        for (wchar_t &c : key) c = static_cast<wchar_t>(std::towlower(c));
        for (const auto &s : seen)
            if (s == key) return false;
        seen.push_back(key);

        const int major = probe_clang_major_version(norm);
        if (minMajor > 0 && major > 0 && major < minMajor) {
            result.skipped.push_back(L"Clang " + std::to_wstring(major) + L" (< " +
                                     std::to_wstring(minMajor) + L"): " + norm.wstring());
            return false;
        }
        result.exe = norm;
        result.majorVersion = major;
        return true;
    };

    // 1. 便携模式严格优先随包 tools/llvm/bin
    if (is_portable_root(installRoot)) {
        if (tryCandidate(installRoot / L"tools/llvm/bin" / exeName))
            return result;
    }

    // 2. 显式环境变量覆盖（OPENEASY_CLANG > EASYCORE_CLANG）
    for (const wchar_t *envVar : {L"OPENEASY_CLANG", L"EASYCORE_CLANG"}) {
        if (const std::wstring val = strip_quotes_and_slashes(variable(envVar)); !val.empty()) {
            if (tryCandidate(fs::path(val)))
                return result;
        }
    }

    // 3. 安装根目录随附 LLVM（统一 tools/llvm/bin 最优先）
    if (!installRoot.empty()) {
        for (const wchar_t *rel : {L"tools/llvm/bin", L"llvm/bin", L"easycl", L"easycl/llvm/bin"}) {
            if (tryCandidate(installRoot / rel / exeName))
                return result;
        }
    }

    // 4. 当前可执行文件同级/上级随附目录（支持命令行零参数直接运行 easycl.exe）
    if (!selfExeDir.empty()) {
        for (const fs::path &dir : {
                 selfExeDir.parent_path() / L"tools/llvm/bin",
                 selfExeDir.parent_path() / L"llvm/bin",
                 selfExeDir,
                 selfExeDir / L"llvm/bin",
             }) {
            if (tryCandidate(dir / exeName))
                return result;
        }
    }

    // 5. 系统 PATH（遍历全部项，自动跳过旧版 LLVM < 15）
    for (const auto &dir : split_path_env()) {
        if (tryCandidate(dir / exeName))
            return result;
    }

    // 6. 标准安装路径：LLVM 官方目录与所有 Visual Studio 实例内置 LLVM
    for (const fs::path &pf : {program_files_64(), program_files_x86()}) {
        if (!pf.empty() && tryCandidate(pf / L"LLVM/bin" / exeName))
            return result;
    }
    for (const auto &vs : list_vs_installations()) {
        for (const wchar_t *sub : {L"VC/Tools/Llvm/x64/bin", L"VC/Tools/Llvm/bin"}) {
            if (tryCandidate(vs / sub / exeName))
                return result;
        }
    }

    return result;
}

inline bool is_multi_call_lld(const fs::path &exe) {
    return !exe.empty() && _wcsicmp(exe.filename().c_str(), L"lld.exe") == 0;
}

inline LldProbe make_lld_probe(const fs::path &exe, const wchar_t *flavor) {
    LldProbe out;
    out.exe = exe.lexically_normal();
    if (is_multi_call_lld(out.exe))
        out.prefixArgs = {L"-flavor", flavor};
    return out;
}

inline LldProbe find_lld(const fs::path &installRoot,
                         const fs::path &clangExe,
                         const fs::path &selfExeDir,
                         const wchar_t *primaryName,
                         const wchar_t *flavor,
                         const wchar_t *envPrimary,
                         const wchar_t *envLegacy) {
    auto tryDir = [&](const fs::path &dir) -> fs::path {
        if (!dir_exists(dir)) return {};
        if (file(dir / primaryName)) return dir / primaryName;
        if (file(dir / L"lld.exe")) return dir / L"lld.exe";
        return {};
    };

    if (is_portable_root(installRoot)) {
        if (auto f = tryDir(installRoot / L"tools/llvm/bin"); !f.empty())
            return make_lld_probe(f, flavor);
    }

    for (const wchar_t *envVar : {envPrimary, envLegacy}) {
        if (!envVar) continue;
        if (const std::wstring val = strip_quotes_and_slashes(variable(envVar)); !val.empty()) {
            const fs::path p(val);
            if (file(p)) return make_lld_probe(p, flavor);
            if (auto f = tryDir(p); !f.empty()) return make_lld_probe(f, flavor);
        }
    }

    // 优先使用与已选中 Clang 同目录的 LLD，确保主版本严格匹配
    if (!clangExe.empty() && clangExe.has_parent_path()) {
        if (auto f = tryDir(clangExe.parent_path()); !f.empty())
            return make_lld_probe(f, flavor);
    }

    if (!installRoot.empty()) {
        for (const wchar_t *rel : {L"tools/llvm/bin", L"llvm/bin"}) {
            if (auto f = tryDir(installRoot / rel); !f.empty())
                return make_lld_probe(f, flavor);
        }
    }

    if (!selfExeDir.empty()) {
        for (const fs::path &dir : {
                 selfExeDir.parent_path() / L"tools/llvm/bin",
                 selfExeDir.parent_path() / L"llvm/bin",
                 selfExeDir,
             }) {
            if (auto f = tryDir(dir); !f.empty())
                return make_lld_probe(f, flavor);
        }
    }

    for (const auto &dir : split_path_env()) {
        if (auto f = tryDir(dir); !f.empty())
            return make_lld_probe(f, flavor);
    }

    for (const fs::path &pf : {program_files_64(), program_files_x86()}) {
        if (!pf.empty()) {
            if (auto f = tryDir(pf / L"LLVM/bin"); !f.empty())
                return make_lld_probe(f, flavor);
        }
    }
    return {};
}

inline LldProbe find_lld_link(const fs::path &installRoot,
                              const fs::path &clangExe = {},
                              const fs::path &selfExeDir = {}) {
    return find_lld(installRoot, clangExe, selfExeDir,
                    L"lld-link.exe", L"link", L"OPENEASY_LLD_LINK", L"EASYCORE_LLD_LINK");
}

inline LldProbe find_lld_elf(const fs::path &installRoot,
                             const fs::path &clangExe = {},
                             const fs::path &selfExeDir = {}) {
    return find_lld(installRoot, clangExe, selfExeDir,
                    L"ld.lld.exe", L"gnu", L"OPENEASY_LLD", L"EASYCORE_LLD");
}

inline bool has_msvc_crt(const fs::path &libDir) {
    return contains_all(libDir, {L"libcmt.lib", L"libvcruntime.lib", L"libcpmt.lib"});
}

inline MsvcProbe find_msvc_from_vc_root(const fs::path &vcRoot, bool x64) {
    const wchar_t *archSub = x64 ? L"lib/x64" : L"lib/x86";
    // 1) 优先尝试 default.txt 指定的默认工具集版本
    std::ifstream versionFile(vcRoot / L"Auxiliary/Build/Microsoft.VCToolsVersion.default.txt");
    std::string defVer;
    if (versionFile >> defVer && !defVer.empty()) {
        const std::wstring wver = utf8_to_wide(defVer);
        const fs::path toolRoot = vcRoot / L"Tools/MSVC" / wver;
        const fs::path libDir = toolRoot / archSub;
        if (has_msvc_crt(libDir))
            return {libDir.lexically_normal(), toolRoot.lexically_normal(), wver, false};
    }
    // 2) 若 default.txt 指向的版本不完整或缺失，按版本号倒序遍历所有已安装 MSVC 目录
    auto versions = directories(vcRoot / L"Tools/MSVC");
    sort_dirs_newest_first(versions);
    for (const auto &toolRoot : versions) {
        const fs::path libDir = toolRoot / archSub;
        if (has_msvc_crt(libDir))
            return {libDir.lexically_normal(), toolRoot.lexically_normal(), toolRoot.filename().wstring(), false};
    }
    return {};
}

inline MsvcProbe find_system_msvc(bool x64, const fs::path &linkerHint = {}) {
    const wchar_t *archSub = x64 ? L"lib/x64" : L"lib/x86";

    // 1) 从链接器路径向上探测（仅在确实含 CRT 时命中，防止误判 LLVM 目录）
    if (!linkerHint.empty()) {
        fs::path cur = linkerHint.parent_path();
        for (int depth = 0; depth < 6 && !cur.empty(); ++depth) {
            const fs::path libDir = cur / archSub;
            if (has_msvc_crt(libDir))
                return {libDir.lexically_normal(), cur.lexically_normal(), cur.filename().wstring(), false};
            cur = cur.parent_path();
        }
    }

    // 2) 开发者命令行环境变量 VCToolsInstallDir
    if (const std::wstring envRoot = strip_quotes_and_slashes(variable(L"VCToolsInstallDir")); !envRoot.empty()) {
        const fs::path root(envRoot);
        const fs::path libDir = root / archSub;
        if (has_msvc_crt(libDir))
            return {libDir.lexically_normal(), root.lexically_normal(), root.filename().wstring(), false};
    }

    // 3) 遍历全部 VS / Build Tools 实例与全部 MSVC 版本目录
    for (const auto &vs : list_vs_installations()) {
        if (auto found = find_msvc_from_vc_root(vs / L"VC", x64); !found.libDir.empty())
            return found;
    }
    return {};
}

inline MsvcProbe find_msvc(const fs::path &installRoot, bool x64, const fs::path &linkerHint = {}) {
    if (!installRoot.empty()) {
        const fs::path bundledDir = (installRoot / (x64 ? L"tools/sdk/lib/x64" : L"tools/sdk/lib/x86")).lexically_normal();
        if (has_msvc_crt(bundledDir))
            return {bundledDir, (installRoot / L"tools/sdk/lib").lexically_normal(), L"bundled", true};
    }
    return find_system_msvc(x64, linkerHint);
}

inline bool has_winsdk_libs(const fs::path &umDir, const fs::path &ucrtDir) {
    return contains_all(umDir, {L"kernel32.lib", L"user32.lib"}) &&
           file(ucrtDir / L"libucrt.lib");
}

inline WinSdkProbe find_system_windows_sdk(bool x64) {
    const wchar_t *umSub = x64 ? L"um/x64" : L"um/x86";
    const wchar_t *ucrtSub = x64 ? L"ucrt/x64" : L"ucrt/x86";

    auto checkVersionDir = [&](const fs::path &verDir) -> WinSdkProbe {
        const fs::path um = verDir / umSub;
        const fs::path ucrt = verDir / ucrtSub;
        if (has_winsdk_libs(um, ucrt))
            return {um.lexically_normal(), ucrt.lexically_normal(), verDir.filename().wstring(), false};
        return {};
    };

    auto scanSdkRoot = [&](const fs::path &sdkRoot) -> WinSdkProbe {
        if (!dir_exists(sdkRoot / L"Lib")) return {};
        auto versions = directories(sdkRoot / L"Lib");
        sort_dirs_newest_first(versions);
        for (const auto &ver : versions) {
            if (auto found = checkVersionDir(ver); !found.umLibDir.empty())
                return found;
        }
        return {};
    };

    // 1) 环境变量 WindowsSdkDir + WindowsSDKLibVersion（兼容尾随反斜杠）
    const std::wstring envSdk = strip_quotes_and_slashes(variable(L"WindowsSdkDir"));
    const std::wstring envVer = strip_quotes_and_slashes(variable(L"WindowsSDKLibVersion"));
    if (!envSdk.empty() && !envVer.empty()) {
        if (auto found = checkVersionDir(fs::path(envSdk) / L"Lib" / envVer); !found.umLibDir.empty())
            return found;
    }
    if (!envSdk.empty()) {
        if (auto found = scanSdkRoot(fs::path(envSdk)); !found.umLibDir.empty())
            return found;
    }

    // 2) 注册表 KitsRoot10（同时检查 64 位与 32 位视图）
    constexpr const wchar_t *kRootsKey = L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots";
    for (const DWORD view : {RRF_SUBKEY_WOW6464KEY, RRF_SUBKEY_WOW6432KEY}) {
        wchar_t value[MAX_PATH] = {};
        DWORD size = sizeof(value);
        if (::RegGetValueW(HKEY_LOCAL_MACHINE, kRootsKey, L"KitsRoot10",
                           RRF_RT_REG_SZ | view, nullptr, value, &size) == ERROR_SUCCESS && *value) {
            if (auto found = scanSdkRoot(fs::path(value)); !found.umLibDir.empty())
                return found;
        }
    }

    // 3) 默认 Program Files 路径兜底
    for (const fs::path &pf : {program_files_x86(), program_files_64()}) {
        if (pf.empty()) continue;
        if (auto found = scanSdkRoot(pf / L"Windows Kits/10"); !found.umLibDir.empty())
            return found;
    }
    return {};
}

inline WinSdkProbe find_windows_sdk(const fs::path &installRoot, bool x64) {
    if (!installRoot.empty()) {
        const fs::path bundledDir = (installRoot / (x64 ? L"tools/sdk/lib/x64" : L"tools/sdk/lib/x86")).lexically_normal();
        if (has_winsdk_libs(bundledDir, bundledDir))
            return {bundledDir, bundledDir, L"bundled", true};
    }
    return find_system_windows_sdk(x64);
}

inline fs::path find_git(const fs::path &installRoot) {
    const fs::path portableGit = installRoot.empty() ? fs::path{} : (installRoot / L"tools/git/cmd/git.exe").lexically_normal();
    if (is_portable_root(installRoot) && file(portableGit))
        return portableGit;

    for (const auto &dir : split_path_env()) {
        if (file(dir / L"git.exe"))
            return (dir / L"git.exe").lexically_normal();
    }
    if (!portableGit.empty() && file(portableGit))
        return portableGit;

    const fs::path localApp(strip_quotes_and_slashes(variable(L"LOCALAPPDATA")));
    for (const fs::path &cand : {
             program_files_64().empty() ? fs::path{} : (program_files_64() / L"Git/cmd/git.exe"),
             program_files_x86().empty() ? fs::path{} : (program_files_x86() / L"Git/cmd/git.exe"),
             localApp.empty() ? fs::path{} : (localApp / L"Programs/Git/cmd/git.exe"),
         }) {
        if (!cand.empty() && file(cand))
            return cand.lexically_normal();
    }
    return {};
}

} // namespace openeasy::desktop_paths
