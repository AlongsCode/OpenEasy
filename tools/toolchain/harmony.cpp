#include "manager.h"
#include "desktop_paths.hpp"

#include <windows.h>

#include <cctype>
#include <cstdlib>
#include <string>
#include <string_view>

namespace tc {
namespace {
namespace dp = openeasy::desktop_paths;

fs::path normalize_existing(const fs::path &p) {
    if (p.empty()) return {};
    std::error_code ec;
    const fs::path abs = p.is_absolute() ? p : fs::absolute(p, ec);
    return (ec ? p : abs).lexically_normal();
}

fs::path search_path_file(const wchar_t *fileName) {
    if (!fileName || !*fileName) return {};
    const DWORD len = ::SearchPathW(nullptr, fileName, nullptr, 0, nullptr, nullptr);
    if (!len) return {};
    std::wstring buf(len, L'\0');
    const DWORD copied = ::SearchPathW(nullptr, fileName, nullptr, len, buf.data(), nullptr);
    if (!copied || copied >= len) return {};
    buf.resize(copied);
    const fs::path hit(buf);
    return dp::file(hit) ? hit.lexically_normal() : fs::path{};
}

fs::path find_deveco_sdk() {
    for (const wchar_t *envKey : {L"DEVECO_SDK_HOME", L"HOS_SDK_HOME", L"OHOS_SDK_HOME"}) {
        if (const std::wstring val = dp::strip_quotes_and_slashes(dp::variable(envKey)); !val.empty()) {
            const fs::path dir(val);
            if (dp::dir_exists(dir)) return normalize_existing(dir);
        }
    }

    for (const wchar_t *cli : {L"hvigorw.bat", L"ohpm.bat"}) {
        if (const fs::path hit = search_path_file(cli); !hit.empty())
            return hit;
    }

    auto checkDevEcoDir = [](const fs::path &base) -> fs::path {
        if (base.empty()) return {};
        if (dp::dir_exists(base / L"sdk")) return normalize_existing(base / L"sdk");
        if (dp::dir_exists(base)) return normalize_existing(base);
        return {};
    };

    if (const fs::path pf64 = dp::program_files_64(); !pf64.empty()) {
        if (const fs::path hit = checkDevEcoDir(pf64 / L"Huawei/DevEco Studio"); !hit.empty())
            return hit;
    }
    if (const fs::path hit = checkDevEcoDir(fs::path(L"C:\\Program Files\\Huawei\\DevEco Studio")); !hit.empty())
        return hit;

    if (const std::wstring localApp = dp::strip_quotes_and_slashes(dp::variable(L"LOCALAPPDATA")); !localApp.empty()) {
        const fs::path huaweiSdk = fs::path(localApp) / L"Huawei/Sdk";
        if (dp::dir_exists(huaweiSdk)) return normalize_existing(huaweiSdk);
    }
    return {};
}

struct NodeVersion {
    int major{};
    std::wstring label;
};

NodeVersion parse_node_version(std::string_view out) {
    size_t start = 0;
    while (start < out.size() && std::isspace(static_cast<unsigned char>(out[start]))) ++start;
    size_t end = start;
    while (end < out.size() && !std::isspace(static_cast<unsigned char>(out[end]))) ++end;
    if (start >= end) return {};

    const std::string_view token = out.substr(start, end - start);
    const std::string_view digits =
        (!token.empty() && (token.front() == 'v' || token.front() == 'V')) ? token.substr(1) : token;
    if (digits.empty() || !std::isdigit(static_cast<unsigned char>(digits.front()))) return {};

    const std::string digitsStr(digits);
    const int major = static_cast<int>(std::strtol(digitsStr.c_str(), nullptr, 10));
    return {major, dp::utf8_to_wide(token)};
}

fs::path find_node_exe() {
    if (const fs::path onPath = search_path_file(L"node.exe"); !onPath.empty())
        return onPath;
    for (const fs::path &pf : {dp::program_files_64(), dp::program_files_x86()}) {
        if (pf.empty()) continue;
        const fs::path candidate = pf / L"nodejs/node.exe";
        if (dp::file(candidate)) return candidate.lexically_normal();
    }
    return {};
}

} // namespace

fs::path find_mobile_tool(const fs::path &root, const wchar_t *envVar, const wchar_t *exeName,
                          const wchar_t *crateSubdir) {
    if (!exeName || !*exeName) return {};

    if (envVar && *envVar) {
        if (const std::wstring val = dp::strip_quotes_and_slashes(dp::variable(envVar)); !val.empty()) {
            if (const fs::path hit = dp::resolve_exe_in_hint(fs::path(val), exeName); !hit.empty())
                return normalize_existing(hit);
        }
    }

    if (!root.empty()) {
        const fs::path candidates[] = {
            root / L"tools" / exeName,
            crateSubdir && *crateSubdir ? (root / L"mobile_rt" / crateSubdir / L"target/release" / exeName) : fs::path{},
            crateSubdir && *crateSubdir ? (root / L"mobile_rt" / crateSubdir / L"target/debug" / exeName) : fs::path{},
            root / L"mobile_rt/target/release" / exeName,
            root / L"mobile_rt/target/debug" / exeName,
            root / L"bin/tools" / exeName,
        };
        for (const fs::path &candidate : candidates) {
            if (!candidate.empty() && dp::file(candidate))
                return normalize_existing(candidate);
        }
    }
    return {};
}

void scan_harmony(const fs::path &root, std::vector<Component> &out) {
    constexpr auto kBuildHint = L"运行 scripts\\sync-bin.ps1 -BuildMobileTools 或重新安装发行包";

    const auto mobilec = find_mobile_tool(root, L"OPENEASY_MOBILEC", L"openeasy-mobilec.exe", L"compiler");
    out.push_back({L"harmony-mobilec", L"openeasy-mobilec (鸿蒙)",
                   !mobilec.empty() ? mobilec.wstring() : kBuildHint, Harmony, !mobilec.empty(), false});

    const auto bindgen = find_mobile_tool(root, L"OPENEASY_BINDGEN", L"openeasy-bindgen.exe", L"bindgen");
    out.push_back({L"harmony-bindgen", L"openeasy-bindgen (HAR)",
                   !bindgen.empty() ? bindgen.wstring() : kBuildHint, Harmony, !bindgen.empty(), false});

    const auto deveco = find_deveco_sdk();
    out.push_back({L"harmony-deveco", L"HarmonyOS NEXT SDK / DevEco",
                   !deveco.empty() ? deveco.wstring()
                                   : L"请从华为开发者官网安装 DevEco Studio / Command Line Tools (API 12+)",
                   Harmony, !deveco.empty(), false});

    const auto nodeExe = find_node_exe();
    if (nodeExe.empty()) {
        out.push_back({L"harmony-node", L"Node.js 20+ (ArkTS 校验)",
                       L"请安装 Node.js 20+ (nodejs.org)，供 ohpm/hvigorw 与 ArkTS 校验使用", Harmony, false,
                       false});
        return;
    }

    const std::string verOut = dp::run_stdout_capture(nodeExe, L"--version", 3000);
    const NodeVersion ver = parse_node_version(verOut);
    const std::wstring prettyPath = nodeExe.lexically_normal().make_preferred().wstring();
    if (ver.major >= 20) {
        out.push_back({L"harmony-node", L"Node.js 20+ (ArkTS 校验)",
                       L"Node " + ver.label + L" · " + prettyPath, Harmony, true, false});
    } else if (ver.major > 0) {
        out.push_back({L"harmony-node", L"Node.js 20+ (ArkTS 校验)",
                       L"检测到过旧版本 Node " + ver.label + L"（需要 20+，请升级 nodejs.org）", Harmony, false,
                       false});
    } else {
        out.push_back({L"harmony-node", L"Node.js 20+ (ArkTS 校验)",
                       L"无法识别版本：" + prettyPath + L"（需要 Node.js 20+）", Harmony, false, false});
    }
}

void install_harmony(const Context &ctx, const Component &item) {
    if (ctx.log) {
        ctx.log(item.name + L" 需通过华为开发者官网或本地构建手动配置，工具链管理器不自动下载。");
    }
}

} // namespace tc
