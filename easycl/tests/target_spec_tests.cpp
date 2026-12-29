// TargetSpec 目标策略、CLI 推导与 MacroTarget/TargetAvailability 一致性测试

#include <iostream>
#include <string>

#include "easyc/config/command_line.hpp"
#include "easyc/config/target_spec.hpp"
#include "easyc/project/compile_conditions.hpp"
#include "eobjparse/sections/system_info.hpp"

namespace {

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        ++g_checks;                                                              \
        if (!(cond)) {                                                           \
            ++g_failures;                                                        \
            std::cerr << "FAIL " << __LINE__ << ": " << #cond << '\n';           \
        }                                                                        \
    } while (false)

using easyc::config::CommandLine;
using easyc::config::LinkMode;
using easyc::config::OutputKind;
using easyc::config::SourceDebug;
using easyc::config::TargetArch;
using easyc::config::TargetOs;
using easyc::config::TargetSpec;
using eobjparse::sections::CompileTarget;
using eobjparse::sections::SystemInfo;

// 核心 constexpr 策略断言（Win32 与 HarmonyOS）
constexpr TargetSpec kWin32{};
static_assert(kWin32.isWindows() && kWin32.isX86() && kWin32.pointerBytes() == 4u);
static_assert(kWin32.usesX86Stdcall() && kWin32.usesX86RegFloatReturn() && kWin32.usesBoundaryTranscode());
static_assert(kWin32.supportsInlineX86Asm() && !kWin32.usesStaticAppInfoInEStartup());
static_assert(kWin32.llvmTriplePrefix().empty() && kWin32.clangTriple() == "i686-pc-windows-msvc");
static_assert(kWin32.staticLibSubdir() == "win32");

constexpr TargetSpec kOhosArm64{TargetOs::HarmonyOS, TargetArch::Arm64, LinkMode::Static,
                                SourceDebug::Disabled, OutputKind::Executable, true};
static_assert(kOhosArm64.isHarmony() && kOhosArm64.isElf() && kOhosArm64.is64Bit() && !kOhosArm64.usesBoundaryTranscode());
static_assert(kOhosArm64.llvmTriplePrefix() == "aarch64-linux-ohos" && kOhosArm64.staticLibSubdir() == "ohos-arm64-v8a");
static_assert(kOhosArm64.toEdkOsFlag() == edk::abi::OsFlag::None);
static_assert(kOhosArm64.toTargetAvailability().resolved_os() == edk::platform::ExtOs::HarmonyOS);
static_assert(kOhosArm64.toTargetAvailability().ui() == edk::runtime::UiKind::AlGui);

constexpr TargetSpec kOhosX64{TargetOs::HarmonyOS, TargetArch::X64, LinkMode::Static,
                              SourceDebug::RuntimeHooks, OutputKind::SharedLibrary, false};
static_assert(kOhosX64.isDllLike() && kOhosX64.llvmTriplePrefix() == "x86_64-linux-ohos" &&
              kOhosX64.staticLibSubdir() == "ohos-x86_64" &&
              kOhosX64.toTargetAvailability().ui() == edk::runtime::UiKind::None);

bool SameMacros(const eobjparse::sections::MacroTarget& a, const eobjparse::sections::MacroTarget& b) {
    return a.linuxX64 == b.linuxX64 && a.windowsX64 == b.windowsX64 && a.debug == b.debug &&
           a.staticLink == b.staticLink && a.androidArm64 == b.androidArm64 &&
           a.androidArmv7a == b.androidArmv7a && a.androidX64 == b.androidX64;
}

void TestCliTargetDerivation() {
    auto checkCase = [](CommandLine line, CompileTarget ct, std::string_view outExt,
                        TargetOs os, TargetArch arch, LinkMode link, SourceDebug dbg,
                        OutputKind kind, std::string_view triple, std::string_view subdir,
                        edk::runtime::UiKind ui) {
        SystemInfo sys;
        sys.target = ct;
        const auto s = TargetSpec::FromCommandLine(line, &sys, outExt);
        CHECK(s.os == os && s.arch == arch && s.link == link && s.debug == dbg && s.output == kind);
        CHECK(s.llvmTriplePrefix() == triple && s.staticLibSubdir() == subdir);
        CHECK(s.toTargetAvailability().ui() == ui);
        CHECK(SameMacros(s.toMacroTarget(), easyc::project::TargetMacros(line, &sys)));
    };

    // Win32 动态窗体、静态 DLL、F5 调试模块（Executable）与普通模块（Module）
    {
        CommandLine l; l.output = "app.exe";
        checkCase(l, CompileTarget::WindowsForm, "", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Dynamic, SourceDebug::Disabled, OutputKind::Executable,
                  "", "win32", edk::runtime::UiKind::Win32);
    }
    {
        CommandLine l; l.staticLink = true; l.output = "h.dll";
        checkCase(l, CompileTarget::WindowsDll, "", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::SharedLibrary,
                  "", "win32", edk::runtime::UiKind::Win32);
    }
    {
        CommandLine l; l.debug = true; l.output = "dbg.exe";
        checkCase(l, CompileTarget::WindowsModule, "", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Dynamic, SourceDebug::CodeView, OutputKind::Executable,
                  "", "win32", edk::runtime::UiKind::Win32);
        l.targetX64 = true;
        checkCase(l, CompileTarget::WindowsModule, "", TargetOs::Windows, TargetArch::X64,
                  LinkMode::Dynamic, SourceDebug::CodeView, OutputKind::Executable,
                  "x86_64-pc-windows-msvc", "win64", edk::runtime::UiKind::Win32);
        l.targetX64 = false; l.debug = false; l.output = "m.ec";
        checkCase(l, CompileTarget::WindowsModule, "", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Dynamic, SourceDebug::Disabled, OutputKind::Module,
                  "", "win32", edk::runtime::UiKind::Win32);
    }

    // Win64 动态 / 静态 / emitX64Ir
    {
        CommandLine l; l.targetX64 = true; l.output = "t64.exe";
        checkCase(l, CompileTarget::WindowsConsole, "", TargetOs::Windows, TargetArch::X64,
                  LinkMode::Dynamic, SourceDebug::Disabled, OutputKind::Executable,
                  "x86_64-pc-windows-msvc", "win64", edk::runtime::UiKind::Win32);
        l.staticLink = true;
        checkCase(l, CompileTarget::WindowsConsole, "", TargetOs::Windows, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Executable,
                  "x86_64-pc-windows-msvc", "win64", edk::runtime::UiKind::Win32);
    }
    {
        CommandLine l; l.emitX64Ir = true; l.output = "dump.ll";
        checkCase(l, CompileTarget::WindowsConsole, "", TargetOs::Windows, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Executable,
                  "x86_64-pc-windows-msvc", "win64", edk::runtime::UiKind::Win32);
    }

    // Linux x64 全平台 + 源码调试 & LinuxModule 自动推导
    {
        CommandLine l; l.targetLinuxX64 = true; l.sourceDebugToken = ""; l.output = "demo";
        checkCase(l, CompileTarget::UniversalApp, "", TargetOs::Linux, TargetArch::X64,
                  LinkMode::Static, SourceDebug::RuntimeHooks, OutputKind::Executable,
                  "x86_64-unknown-linux-gnu", "linux-x64-glibc", edk::runtime::UiKind::AlGui);
    }
    {
        CommandLine l; l.output = "mod.ec";
        checkCase(l, CompileTarget::LinuxModule, "", TargetOs::Linux, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Module,
                  "x86_64-unknown-linux-gnu", "linux-x64-glibc", edk::runtime::UiKind::None);
    }

    // Android arm64 / armv7a 全平台应用 & Android x64 导出 AAR
    {
        CommandLine l; l.targetAndroidArm64 = true; l.staticLink = true; l.output = "app.so";
        checkCase(l, CompileTarget::UniversalApp, "", TargetOs::Android, TargetArch::Arm64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Executable,
                  "aarch64-linux-android28", "android-arm64-v8a", edk::runtime::UiKind::AlGui);
    }
    {
        CommandLine l; l.targetAndroidArmv7a = true; l.staticLink = true; l.output = "app.so";
        checkCase(l, CompileTarget::UniversalApp, "", TargetOs::Android, TargetArch::Armv7a,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Executable,
                  "armv7a-linux-androideabi28", "android-armeabi-v7a", edk::runtime::UiKind::AlGui);
        const auto s = TargetSpec::FromCommandLine(l, nullptr, "");
        CHECK(!s.is64Bit() && s.pointerBytes() == 4u && s.usesStaticAppInfoInEStartup());
    }
    {
        CommandLine l; l.targetAndroidX64 = true; l.output = "CalcLib.AAR";
        checkCase(l, CompileTarget::WindowsDll, "", TargetOs::Android, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::AndroidAar,
                  "x86_64-linux-android28", "android-x86_64", edk::runtime::UiKind::None);
    }

    // EPK 扩展名识别（覆盖扩展名、小写路径推断、无扩展名不误判）
    {
        CommandLine l; l.output = "ignored.dll";
        checkCase(l, CompileTarget::WindowsForm, ".EPK", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Dynamic, SourceDebug::Disabled, OutputKind::EasyPackage,
                  "", "win32", edk::runtime::UiKind::Win32);
    }
    {
        CommandLine l; l.targetLinuxX64 = true; l.output = "out/pkg.epk";
        checkCase(l, CompileTarget::WindowsForm, "", TargetOs::Linux, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::EasyPackage,
                  "x86_64-unknown-linux-gnu", "linux-x64-glibc", edk::runtime::UiKind::None);
        l.output = "/tmp/epk";
        checkCase(l, CompileTarget::WindowsForm, "", TargetOs::Linux, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::Executable,
                  "x86_64-unknown-linux-gnu", "linux-x64-glibc", edk::runtime::UiKind::None);
    }

    // 静态库归档输出模式（--static-lib / .lib / .a，强制静态链接，禁用 EStartup 静态信息）
    {
        CommandLine l; l.output = "mylib.lib";
        checkCase(l, CompileTarget::WindowsDll, "", TargetOs::Windows, TargetArch::X86,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary,
                  "", "win32", edk::runtime::UiKind::Win32);
        const auto s32 = TargetSpec::FromCommandLine(l, nullptr, "");
        CHECK(s32.isStaticLib() && !s32.isDllLike() && !s32.usesStaticAppInfoInEStartup());
    }
    {
        CommandLine l; l.targetX64 = true; l.staticLib = true; l.output = "mylib64.lib";
        checkCase(l, CompileTarget::WindowsConsole, "", TargetOs::Windows, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary,
                  "x86_64-pc-windows-msvc", "win64", edk::runtime::UiKind::Win32);
        const auto s64 = TargetSpec::FromCommandLine(l, nullptr, "");
        CHECK(s64.isStaticLib() && !s64.usesStaticAppInfoInEStartup());
    }
    {
        CommandLine l; l.targetLinuxX64 = true; l.output = "libmylib.a";
        checkCase(l, CompileTarget::WindowsModule, "", TargetOs::Linux, TargetArch::X64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary,
                  "x86_64-unknown-linux-gnu", "linux-x64-glibc", edk::runtime::UiKind::None);
    }
    {
        CommandLine l; l.targetAndroidArm64 = true; l.staticLib = true; l.output = "libmylib_arm64.a";
        checkCase(l, CompileTarget::WindowsDll, "", TargetOs::Android, TargetArch::Arm64,
                  LinkMode::Static, SourceDebug::Disabled, OutputKind::StaticLibrary,
                  "aarch64-linux-android28", "android-arm64-v8a", edk::runtime::UiKind::None);
    }
}

}  // namespace

int main() {
    TestCliTargetDerivation();
    if (g_failures != 0) {
        std::cerr << "FAILED: " << g_failures << " / " << g_checks << " checks\n";
        return 1;
    }
    std::cout << "PASS: " << g_checks << "/" << g_checks << " checks\n";
    return 0;
}
