#include "cli_common.hpp"

#include "easyc/config/settings.hpp"
#include "easyc/version.hpp"
#include <edk/lib_package.hpp>

#include <filesystem>
#include <iostream>
#include <iterator>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#include "../../../tools/toolchain/android_paths.hpp"
#include "../../../tools/toolchain/desktop_paths.hpp"
#endif

namespace easyc::cli {

int CommandHelp(const CommandLine& line) {
    std::cout << easyc::config::UsageText(line.commandText);
    return 0;
}

int CommandVersion() {
    std::cout << "easycl " << easyc::kVersion << '\n';
    return 0;
}

int CommandDoctor(const CommandLine& line) {
    namespace fs = std::filesystem;
    std::string homeSource;
    std::string homeUtf8 = line.toolchain;
    if (!homeUtf8.empty()) {
        homeSource = "命令行 --toolchain";
    } else {
        homeUtf8 = easyc::config::ResolveHomeDir(&homeSource);
    }
    std::string libSource;
    std::string libUtf8 = line.toolchain.empty()
        ? easyc::config::ResolveSupportLibraryDir(&libSource, true)
        : easyc::text::WideToUtf8(
              edk::pkg::find_fne_in_root(PathFromUtf8(line.toolchain) / "libs", "ert.fne", "win32")
                      .empty()
                  ? (PathFromUtf8(line.toolchain) / "libs").wstring()
                  : (PathFromUtf8(line.toolchain) / "libs").wstring());
    if (!line.toolchain.empty()) libSource = "命令行 --toolchain";

    const fs::path root = homeUtf8.empty() ? fs::path{} : PathFromUtf8(homeUtf8);
    const fs::path ertFne = root.empty() ? fs::path{}
        : edk::pkg::find_fne_in_root(PathFromUtf8(libUtf8), "ert.fne", "win32");

    std::cout << "OpenEasy / easycl " << easyc::kVersion << " 工具链自检 (doctor)\n";
    std::cout << "  安装根目录 : " << (homeUtf8.empty() ? "<未定位>" : homeUtf8)
              << (homeSource.empty() ? "" : "  [" + homeSource + "]") << '\n';
    std::cout << "  支持库目录 : " << (libUtf8.empty() ? "<未找到>" : libUtf8)
              << (libSource.empty() ? "" : "  [" + libSource + "]") << '\n';
    std::cout << "  核心运行时 : " << (!ertFne.empty() ? "OK  " + easyc::text::WideToUtf8(ertFne.wstring()) : "MISSING (缺少 ert.fne)") << '\n';

    bool coreReady = !ertFne.empty();
#if defined(_WIN32)
    namespace dp = openeasy::desktop_paths;
    namespace ap = openeasy::android_paths;
    wchar_t selfBuf[32768] = {};
    const DWORD selfLen = ::GetModuleFileNameW(nullptr, selfBuf, static_cast<DWORD>(std::size(selfBuf)));
    const fs::path selfDir = (selfLen > 0 && selfLen < std::size(selfBuf)) ? fs::path(selfBuf).parent_path() : fs::path{};

    std::cout << "  便携模式   : " << (dp::is_portable_root(root) ? "开启 (锁定当前目录)" : "关闭") << '\n';

    const auto clang = dp::find_clang(root, selfDir);
    const auto lldLink = dp::find_lld_link(root, clang.exe, selfDir);
    const auto lldElf = dp::find_lld_elf(root, clang.exe, selfDir);
    const auto msvc86 = dp::find_msvc(root, false, lldLink.exe);
    const auto msvc64 = dp::find_msvc(root, true, lldLink.exe);
    const auto sdk86 = dp::find_windows_sdk(root, false);
    const auto sdk64 = dp::find_windows_sdk(root, true);
    const auto linuxSysroot = edk::pkg::find_sysroot_dir(root, "linux-x64-glibc");
    const bool linuxReady = !edk::pkg::find_static_lib(root, "ert", "linux-x64-glibc", false).empty() &&
                            dp::contains_all(linuxSysroot, {L"libc.so", L"libc.so.6", L"Scrt1.o", L"crti.o"});
    const auto gitExe = dp::find_git(root);
    const auto jdk = ap::jdk_home();
    const auto androidSdk = ap::sdk_home();
    bool ndkForced = false;
    const auto androidNdk = ap::ndk_home(root, androidSdk, ndkForced);
    const bool androidNdkReady = ap::complete_ndk(androidNdk, true, true, false);

    if (!clang.exe.empty()) {
        std::cout << "  Clang      : OK  " << easyc::text::WideToUtf8(clang.exe.wstring());
        if (clang.majorVersion > 0) std::cout << " (LLVM " << clang.majorVersion << ")";
        std::cout << '\n';
    } else {
        std::cout << "  Clang      : MISSING (需要 LLVM 15+)\n";
        coreReady = false;
    }
    for (const auto& skip : clang.skipped)
        std::cout << "    [提示] 已跳过不兼容版本: " << easyc::text::WideToUtf8(skip) << '\n';

    std::cout << "  LLD (Win)  : " << (!lldLink.exe.empty() ? "OK  " + easyc::text::WideToUtf8(lldLink.exe.wstring()) : "MISSING (缺少 lld-link.exe)") << '\n';
    if (lldLink.exe.empty()) coreReady = false;
    std::cout << "  LLD (Linux): " << (!lldElf.exe.empty() ? "OK  " + easyc::text::WideToUtf8(lldElf.exe.wstring()) : "MISSING (缺少 ld.lld.exe)") << '\n';

    auto fmtMsvc = [](const dp::MsvcProbe& m) -> std::string {
        if (m.libDir.empty()) return "MISSING (仅静态编译需要)";
        return "OK  " + easyc::text::WideToUtf8(m.libDir.wstring()) + " (" + easyc::text::WideToUtf8(m.version) + ")";
    };
    auto fmtSdk = [](const dp::WinSdkProbe& s) -> std::string {
        if (s.umLibDir.empty()) return "MISSING (仅静态编译需要)";
        return "OK  " + easyc::text::WideToUtf8(s.umLibDir.wstring()) + " (" + easyc::text::WideToUtf8(s.version) + ")";
    };
    std::cout << "  MSVC x86   : " << fmtMsvc(msvc86) << '\n';
    std::cout << "  MSVC x64   : " << fmtMsvc(msvc64) << '\n';
    std::cout << "  WinSDK x86 : " << fmtSdk(sdk86) << '\n';
    std::cout << "  WinSDK x64 : " << fmtSdk(sdk64) << '\n';
    std::cout << "  Linux x64  : " << (linuxReady ? "OK  " + easyc::text::WideToUtf8(linuxSysroot.wstring()) : "MISSING (缺少 sysroot 或 Linux ert 静态库)") << '\n';
    std::cout << "  Android JDK: " << (!jdk.empty() ? "OK  " + easyc::text::WideToUtf8(jdk.wstring()) : "MISSING (仅 Android 需要)") << '\n';
    std::cout << "  Android NDK: " << (androidNdkReady ? "OK  " + easyc::text::WideToUtf8(androidNdk.wstring()) : "MISSING (仅 Android 需要)") << '\n';
    std::cout << "  Git        : " << (!gitExe.empty() ? "OK  " + easyc::text::WideToUtf8(gitExe.wstring()) : "MISSING (可选)") << '\n';
#endif
    return coreReady ? 0 : 1;
}

}  // namespace easyc::cli
