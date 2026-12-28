#include "manager.h"
#include "desktop_paths.hpp"

#if __has_include(<edk/lib_package.hpp>)
#include <edk/lib_package.hpp>
#else
#include "../../edk/include/edk/lib_package.hpp"
#endif

#include <windows.h>
#include <algorithm>
#include <memory>

namespace tc {
namespace {
namespace dp = openeasy::desktop_paths;

bool file(const fs::path &p) {
    return dp::file(p);
}

bool contains(const fs::path &dir, std::initializer_list<const wchar_t *> names) {
    return dp::contains_all(dir, names);
}

fs::path system_msvc_both() {
    const auto x86 = dp::find_system_msvc(false);
    const auto x64 = dp::find_system_msvc(true);
    if (x86.rootDir.empty() || x64.rootDir.empty()) return {};
    return x64.rootDir;
}

fs::path system_sdk_both() {
    const auto x86 = dp::find_system_windows_sdk(false);
    const auto x64 = dp::find_system_windows_sdk(true);
    if (x86.version.empty() || x64.version.empty()) return {};
    return x64.umLibDir.parent_path().parent_path();
}

void scan_llvm(const fs::path &root, std::vector<Component> &out) {
    const auto clang = dp::find_clang(root);
    const auto winLld = !clang.exe.empty() ? dp::find_lld_link(root, clang.exe) : dp::LldProbe{};
    const auto linuxLld = !clang.exe.empty() ? dp::find_lld_elf(root, clang.exe) : dp::LldProbe{};
    const bool win = !clang.exe.empty() && !winLld.exe.empty();
    const bool linux = !clang.exe.empty() && !linuxLld.exe.empty();
    const unsigned ready = (win ? unsigned(Windows) : 0u) | (linux ? unsigned(Linux) : 0u);
    const unsigned missing = (Windows | Linux) & ~ready;
    if (ready) {
        std::wstring desc = clang.exe.parent_path().wstring();
        if (clang.majorVersion > 0)
            desc = L"Clang " + std::to_wstring(clang.majorVersion) + L" · " + desc;
        out.push_back({missing ? L"llvm-found" : L"llvm", L"LLVM · Clang / LLD", desc, ready, true});
    }
    if (missing) {
        std::wstring hint = L"Win 动态与 Linux 编译仅需 Clang 15+ 与 LLD（放 tools\\llvm\\bin 或安装 LLVM）";
        if (clang.exe.empty() && !clang.skipped.empty())
            hint = L"已跳过旧版 " + clang.skipped.front() + L"，请安装 LLVM 15+";
        out.push_back({L"llvm", L"LLVM · Clang / LLD", hint, missing, false});
    }
}

void scan_git(const fs::path &root, std::vector<Component> &out) {
    const auto git = dp::find_git(root);
    if (!git.empty()) {
        out.push_back({L"git", L"Git 版本控制", git.wstring(), Git, true});
    } else {
        out.push_back({L"git", L"Git 版本控制 (MinGit)",
                       L"按需下载官方 MinGit 2.56.1 便携版（~50 MiB，解压至 tools\\git，不污染 PATH）",
                       Git, false, true});
    }
}

void install_mingit_portable(const Context &ctx) {
    wchar_t system[MAX_PATH]{};
    const DWORD len = GetSystemDirectoryW(system, MAX_PATH);
    if (!len || len >= MAX_PATH || !file(fs::path(system) / L"tar.exe"))
        throw std::runtime_error("需要 Windows 自带的 tar.exe 来解压 MinGit 便携包");

    const fs::path home = ctx.root / L"tools/git";
    if (file(home / L"cmd/git.exe")) return;

    const fs::path zip = ctx.temp / L"MinGit-2.56.1.2-64-bit.zip";
    download(ctx,
             L"https://github.com/git-for-windows/git/releases/download/v2.56.1.windows.2/MinGit-2.56.1.2-64-bit.zip",
             zip, L"e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28");
    if (ctx.cancelled && ctx.cancelled()) return;

    const fs::path parent = home.parent_path();
    fs::create_directories(parent);
    const fs::path staging = parent / (L".openeasy-git-" + std::to_wstring(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(staging, ec);
    if (!fs::create_directory(staging))
        throw std::runtime_error("临时解压目录被占用，请重试");

    try {
        ctx.log(L"正在解压 MinGit 便携版到 " + home.wstring());
        if (ctx.progress) ctx.progress(-1.0f);
        if (run_hidden(fs::path(system) / L"tar.exe", {L"-xf", zip.wstring(), L"-C", staging.wstring()},
                       ctx.cancelled) != 0 ||
            !file(staging / L"cmd/git.exe")) {
            throw std::runtime_error("MinGit 便携包解压失败或缺少 cmd\\git.exe");
        }
        if (ctx.cancelled && ctx.cancelled()) throw std::runtime_error("已取消安装。");
        if (fs::exists(home, ec)) fs::remove_all(home, ec);
        fs::rename(staging, home);
    } catch (...) {
        fs::remove_all(staging, ec);
        fs::remove(zip, ec);
        throw;
    }
    fs::remove(zip, ec);
    if (ctx.progress) ctx.progress(1.0f);
    ctx.log(L"已安装便携版 Git: " + (home / L"cmd/git.exe").wstring());
}

} // namespace

void scan_desktop(const fs::path &root, std::vector<Component> &out) {
    const auto vc = system_msvc_both(), sdk = system_sdk_both();
    const bool local_vc = local_msvc_ready(root);
    const bool local_sdk = local_winsdk_ready(root);
    const bool has_msvc = !vc.empty() || local_vc;
    const bool has_sdk = !sdk.empty() || local_sdk;
    std::wstring desc;
    if (!has_msvc || !has_sdk)
        desc = L"仅静态编译需要，自动从微软官方精简下载 .lib（~300 MiB，免装 VS）";
    else if (local_vc && local_sdk)
        desc = (root / L"tools/sdk/lib").wstring();
    else if (!vc.empty() && !sdk.empty())
        desc = L"MSVC " + vc.filename().wstring() + L" · SDK " + sdk.filename().wstring();
    else if (local_vc)
        desc = (root / L"tools/sdk/lib").wstring() + L" · SDK " + sdk.filename().wstring();
    else
        desc = L"MSVC " + vc.filename().wstring() + L" · " + (root / L"tools/sdk/lib").wstring();
    out.push_back({L"msvc", L"MSVC / Windows SDK", desc, Windows, has_msvc && has_sdk});
    scan_llvm(root, out);
    const auto linux = edk::pkg::find_sysroot_dir(root, "linux-x64-glibc");
    const bool has_ert_static = !edk::pkg::find_static_lib(root, "ert", "linux-x64-glibc", false).empty();
    const bool glibc = has_ert_static &&
                       contains(linux, {L"libc.so", L"libc.so.6", L"Scrt1.o", L"crti.o",
                                        L"crtbeginS.o", L"crtendS.o", L"crtn.o", L"libgcc.a", L"libgcc_s.so"});
    out.push_back({L"glibc", L"Linux x64 · glibc 2.28",
                   glibc ? L"随易镜安装" : L"缺少随包链接文件，请重新安装易镜", Linux, glibc,
                   false});
    scan_git(root, out);
}

void install_desktop(const Context &ctx, const Component &item) {
    if (item.ready || !item.installable) return;
    fs::path installer;
    std::vector<std::wstring> args;
    if (item.id == L"msvc") {
        const bool needMsvc = system_msvc_both().empty() && !local_msvc_ready(ctx.root);
        const bool needSdk = system_sdk_both().empty() && !local_winsdk_ready(ctx.root);
        if (!needMsvc && !needSdk) return;
        install_msvc_sdk(ctx, needMsvc, needSdk, false);
        return;
    } else if (item.id == L"git") {
        install_mingit_portable(ctx);
        return;
    } else if (item.id == L"llvm") {
        installer = ctx.temp / L"LLVM-21.1.8-win64.exe";
        download(ctx,
                 L"https://github.com/llvm/llvm-project/releases/download/llvmorg-21.1.8/LLVM-21.1.8-win64.exe",
                 installer, L"7a5386c26497db1691f320121e5b113364dd0274b98e55f15f4dbc00c0450113");
    } else
        throw std::runtime_error("未知的桌面工具");

    if (ctx.cancelled && ctx.cancelled()) return;
    ctx.log(L"请在安装程序中确认 " + item.name);
    const auto result = run(installer, args, true);
    std::error_code ec;
    fs::remove(installer, ec);
    if (result == ERROR_SUCCESS_REBOOT_REQUIRED)
        ctx.log(L"安装程序提示需要重启，请重启后重新检测");
    else if (result != ERROR_SUCCESS)
        throw std::runtime_error(utf8(item.name) + " 安装未完成，退出码 " + std::to_string(result));
}

} // namespace tc
