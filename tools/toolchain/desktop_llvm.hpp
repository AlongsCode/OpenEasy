#pragma once

// Windows 宿主 Clang / LLD / Git 探测逻辑。
#include "desktop_env.hpp"
#include "desktop_msvc.hpp"

#include <cctype>
#include <cstdlib>
#include <cwctype>
#include <mutex>
#include <unordered_map>

namespace openeasy::desktop_paths {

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

    // 4. 当前可执行文件同级/上级随附目录（支持命令行直接运行 easycl.exe）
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
