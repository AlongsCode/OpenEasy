#include "msvc_sdk_internal.hpp"

#include <windows.h>
#include <shellapi.h>

#include <atomic>

namespace tc {
namespace {

using namespace sdk_detail;

template <size_t N>
bool has_all_libs_in_base(const fs::path &libBase, const wchar_t *const (&names)[N]) {
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const auto dir = libBase / arch;
        for (const wchar_t *name : names) {
            if (!is_file(dir / name)) return false;
        }
    }
    return true;
}

void check_capacity(fs::path target, uintmax_t mib) {
    std::error_code ec;
    while (!fs::exists(target, ec) && target.has_relative_path())
        target = target.parent_path();
    const auto info = fs::space(target, ec);
    if (ec || info.available < (mib << 20))
        throw std::runtime_error(
            utf8(target.wstring() + L" 至少需保留 " + std::to_wstring(mib) + L" MiB 可用空间"));
}

void confirm_microsoft_license(const Context &ctx) {
    const std::wstring destDir = (ctx.root / L"tools/sdk/lib").lexically_normal().make_preferred().wstring();
    const std::wstring body =
        L"Windows 单文件静态编译需要 MSVC CRT 与 Windows SDK 静态链接库（.lib）。\n\n"
        L"工具链管理器将直接从微软官方服务器（download.visualstudio.microsoft.com）精简下载所需 .lib"
        L"（约 300 MiB，无需管理员权限、不安装 Visual Studio）到：\n" +
        destDir +
        L"\n\n请先阅读微软官方 Visual Studio Build Tools 与 Windows SDK 许可协议：\n" +
        kMsLicenseUrl +
        L"\n\n选择“是”表示已阅读、同意协议并开始下载。\n"
        L"选择“否”在浏览器中打开微软许可协议页面。\n"
        L"选择“取消”停止安装。";
    for (;;) {
        check_cancel(ctx);
        const int reply = MessageBoxW(nullptr, body.c_str(), L"Microsoft Visual Studio / Windows SDK 许可协议",
                                      MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON3 | MB_SETFOREGROUND);
        if (reply == IDYES) return;
        if (reply != IDNO) throw std::runtime_error("已取消 MSVC / Windows SDK 下载");
        ShellExecuteW(nullptr, L"open", kMsLicenseUrl, nullptr, nullptr, SW_SHOW);
        check_cancel(ctx);
    }
}

} // namespace

void commit_sdk_staging(const fs::path &staging, const fs::path &libRoot) {
    static std::atomic<uint64_t> swapSeq{0};
    std::error_code ec;
    if (!fs::is_directory(staging, ec) || ec)
        throw std::runtime_error("暂存静态库目录无效，无法落盘。");
    const bool existed = fs::exists(libRoot, ec);
    if (ec) throw std::runtime_error("检查目标静态库目录失败: " + ec.message());
    if (!existed) {
        if (!MoveFileExW(staging.c_str(), libRoot.c_str(), 0)) {
            const DWORD err = GetLastError();
            throw std::runtime_error("落盘静态库目录失败 (Win32 " + std::to_string(err) + ")。");
        }
        return;
    }
    if (!fs::is_directory(libRoot, ec) || ec)
        throw std::runtime_error("目标静态库路径不是有效目录，无法更新。");

    // Incremental update: copy untouched existing .lib files into staging before atomic directory swap.
    for (const wchar_t *arch : {L"x86", L"x64"}) {
        const fs::path existingArch = libRoot / arch;
        const fs::path stagingArch = staging / arch;
        fs::create_directories(stagingArch);
        ec.clear();
        if (!fs::is_directory(existingArch, ec)) {
            if (ec) throw std::runtime_error("检查已有静态库子目录失败: " + ec.message());
            continue;
        }
        ec.clear();
        for (fs::directory_iterator it(existingArch, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code itemEc;
            if (it->is_symlink(itemEc)) continue;
            if (itemEc) throw std::runtime_error("读取已有静态库属性失败: " + itemEc.message());
            if (!it->is_regular_file(itemEc)) {
                if (itemEc) throw std::runtime_error("读取已有静态库属性失败: " + itemEc.message());
                continue;
            }
            const std::wstring name = it->path().filename().wstring();
            if (!is_safe_leaf_name(name) || !ends_with_ci(name, L".lib")) continue;
            const fs::path dst = stagingArch / ascii_lower_w(name);
            const bool alreadyStaged = fs::exists(dst, itemEc);
            if (itemEc) throw std::runtime_error("检查暂存静态库失败: " + itemEc.message());
            if (!alreadyStaged) fs::copy_file(it->path(), dst, fs::copy_options::none);
        }
        if (ec) throw std::runtime_error("遍历已有静态库目录失败: " + ec.message());
    }

    const fs::path backup = libRoot.parent_path() /
                            (L".backup-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                             std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++swapSeq));
    if (!MoveFileExW(libRoot.c_str(), backup.c_str(), 0)) {
        const DWORD err = GetLastError();
        throw std::runtime_error("无法备份已有静态库目录（文件可能正被占用，Win32 " + std::to_string(err) + "）。");
    }
    if (!MoveFileExW(staging.c_str(), libRoot.c_str(), 0)) {
        const DWORD err = GetLastError();
        MoveFileExW(backup.c_str(), libRoot.c_str(), 0);
        throw std::runtime_error("原子切换静态库目录失败，已回滚原目录 (Win32 " + std::to_string(err) + ")。");
    }
    std::error_code rmEc;
    fs::remove_all(backup, rmEc);
}

bool local_msvc_ready(const fs::path &root) {
    if (root.empty()) return false;
    return has_all_libs_in_base(root / L"tools/sdk/lib", kRequiredMsvcLibs);
}

bool local_winsdk_ready(const fs::path &root) {
    if (root.empty()) return false;
    return has_all_libs_in_base(root / L"tools/sdk/lib", kRequiredWinSdkLibs);
}

SdkInstallStats install_msvc_sdk(const Context &ctx, bool needMsvc, bool needSdk, bool skipPrompt) {
    SdkInstallStats stats;
    if (!needMsvc && !needSdk) return stats;
    if (ctx.root.empty() || ctx.temp.empty())
        throw std::runtime_error("缺少工具链安装目录或临时目录。");

    if (!skipPrompt) confirm_microsoft_license(ctx);
    check_cancel(ctx);

    check_capacity(ctx.temp, 1024);
    check_capacity(ctx.root, 1024);

    const SelectedManifest selected = fetch_selected_manifest(ctx, needMsvc, needSdk, stats.downloadedBytes);
    stats.msvcVersion = selected.msvcVersion;
    stats.sdkVersion = selected.sdkVersion;
    check_cancel(ctx);

    const fs::path sdkRoot = ctx.root / L"tools/sdk";
    const fs::path libRoot = sdkRoot / L"lib";
    fs::create_directories(sdkRoot);
    const fs::path staging =
        sdkRoot / (L".staging-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    DirCleanupGuard stagingGuard(staging);
    fs::create_directories(staging / L"x86");
    fs::create_directories(staging / L"x64");

    if (needMsvc) {
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtX86, L"x86", L"x86", staging / L"x86", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtStoreX86, L"x86", L"x86-compat", staging / L"x86", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtX64, L"x64", L"x64", staging / L"x64", stats.downloadedBytes);
        stats.crtLibCount +=
            extract_crt_vsix(ctx, selected.crtStoreX64, L"x64", L"x64-compat", staging / L"x64", stats.downloadedBytes);
        if (!has_all_libs_in_base(staging, kRequiredMsvcLibs))
            throw std::runtime_error("提取的 MSVC CRT 静态库不完整，缺少必需 .lib 文件。");
    }

    if (needSdk) {
        const fs::path shortBase = prepare_short_cab_base(ctx.temp);
        DirCleanupGuard cabGuard(shortBase);
        std::unordered_set<std::string> downloadedCabs;
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiX86, L"sdk-x86", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiX64, L"sdk-x64", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiStore, L"sdk-core", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        stats.sdkLibCount += extract_sdk_msi(ctx, selected, selected.msiUcrt, L"ucrt", shortBase, staging,
                                             downloadedCabs, stats.downloadedBytes, stats.cabCount);
        if (!has_all_libs_in_base(staging, kRequiredWinSdkLibs))
            throw std::runtime_error("提取的 Windows SDK 静态库不完整，缺少必需 .lib 文件。");
    }

    check_cancel(ctx);
    log_msg(ctx, L"正在写入 " + libRoot.wstring());
    commit_sdk_staging(staging, libRoot);
    stagingGuard.release();

    if ((needMsvc && !local_msvc_ready(ctx.root)) || (needSdk && !local_winsdk_ready(ctx.root)))
        throw std::runtime_error("静态库写入后校验未通过。");

    log_msg(ctx, L"MSVC / Windows SDK 静态链接库已就绪");
    return stats;
}

} // namespace tc
