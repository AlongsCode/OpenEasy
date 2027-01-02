#pragma once

// Windows 宿主 MSVC 与 Windows SDK 探测逻辑。
#include "desktop_env.hpp"

#include <fstream>
#include <sstream>

namespace openeasy::desktop_paths {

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

    // vswhere 缺失或部分精简版未注册时的直接目录扫描后备方案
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

    // 3) 默认 Program Files 路径回退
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

} // namespace openeasy::desktop_paths
