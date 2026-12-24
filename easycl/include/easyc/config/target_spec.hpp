#pragma once

// 编译目标规格（TargetSpec）：集中描述 OS、架构、链接模式、调试模式与产物类型。
// 取代散落在前端、语义检查、LLVM 后端与链接驱动中的多组目标布尔开关；
// 扩展新平台（如 HarmonyOS / iOS）时只需在此处增加目标策略条目。

#include <cstdint>
#include <string_view>

#include <edk/abi.hpp>
#include <edk/platform.hpp>

#include "easyc/project/target_availability.hpp"
#include "eobjparse/sections/compile_conditions.hpp"

namespace eobjparse::sections {
struct SystemInfo;
}

namespace easyc::config {

struct CommandLine;

enum class TargetOs {
    Windows,
    Linux,
    Android,
    HarmonyOS,
};

enum class TargetArch {
    X86,
    X64,
    Arm64,
    Armv7a,
};

enum class LinkMode {
    Static,
    Dynamic,
};

enum class SourceDebug {
    Disabled,
    CodeView,
    RuntimeHooks,
};

enum class OutputKind {
    Executable,
    SharedLibrary,
    EasyPackage,
    Module,
    AndroidAar,
};

struct TargetSpec {
    TargetOs os = TargetOs::Windows;
    TargetArch arch = TargetArch::X86;
    LinkMode link = LinkMode::Static;
    SourceDebug debug = SourceDebug::Disabled;
    OutputKind output = OutputKind::Executable;
    bool universal = false;

    [[nodiscard]] constexpr bool operator==(const TargetSpec&) const noexcept = default;

    // ---- 平台 / 架构 / 链接 / 产物谓词 ----
    [[nodiscard]] constexpr bool is64Bit() const noexcept {
        return arch == TargetArch::X64 || arch == TargetArch::Arm64;
    }
    [[nodiscard]] constexpr bool isX86() const noexcept { return arch == TargetArch::X86; }
    [[nodiscard]] constexpr bool isWindows() const noexcept { return os == TargetOs::Windows; }
    [[nodiscard]] constexpr bool isLinux() const noexcept { return os == TargetOs::Linux; }
    [[nodiscard]] constexpr bool isAndroid() const noexcept { return os == TargetOs::Android; }
    [[nodiscard]] constexpr bool isHarmony() const noexcept { return os == TargetOs::HarmonyOS; }
    [[nodiscard]] constexpr bool isElf() const noexcept {
        return os == TargetOs::Linux || os == TargetOs::Android || os == TargetOs::HarmonyOS;
    }
    [[nodiscard]] constexpr bool isStatic() const noexcept { return link == LinkMode::Static; }
    [[nodiscard]] constexpr bool isDynamic() const noexcept { return link == LinkMode::Dynamic; }
    [[nodiscard]] constexpr bool isEpk() const noexcept { return output == OutputKind::EasyPackage; }
    [[nodiscard]] constexpr bool isAar() const noexcept { return output == OutputKind::AndroidAar; }
    [[nodiscard]] constexpr bool isDllLike() const noexcept {
        return output == OutputKind::SharedLibrary || output == OutputKind::EasyPackage ||
               output == OutputKind::AndroidAar;
    }
    [[nodiscard]] constexpr bool isUniversal() const noexcept { return universal; }

    // ---- ABI 策略 ----
    [[nodiscard]] constexpr std::uint32_t pointerBytes() const noexcept {
        return is64Bit() ? 8u : 4u;
    }
    [[nodiscard]] constexpr bool usesX86Stdcall() const noexcept {
        return isWindows() && isX86();
    }
    [[nodiscard]] constexpr bool usesX86RegFloatReturn() const noexcept {
        return isWindows() && isX86();
    }
    [[nodiscard]] constexpr bool usesBoundaryTranscode() const noexcept {
        return isWindows();
    }
    [[nodiscard]] constexpr bool usesStaticAppInfoInEStartup() const noexcept {
        return isStatic() && (is64Bit() || isElf());
    }
    [[nodiscard]] constexpr bool usesOldnamesDefaultLib() const noexcept {
        return isWindows();
    }
    [[nodiscard]] constexpr bool supportsInlineX86Asm() const noexcept {
        return isWindows() && isX86();
    }

    // ---- Triple 与工具链子目录 ----
    [[nodiscard]] constexpr std::string_view clangTriple() const noexcept {
        switch (os) {
        case TargetOs::Windows:
            switch (arch) {
            case TargetArch::X86:    return "i686-pc-windows-msvc";
            case TargetArch::X64:    return "x86_64-pc-windows-msvc";
            case TargetArch::Arm64:  return "aarch64-pc-windows-msvc";
            case TargetArch::Armv7a: return "armv7-pc-windows-msvc";
            }
            break;
        case TargetOs::Linux:
            switch (arch) {
            case TargetArch::X86:    return "i686-unknown-linux-gnu";
            case TargetArch::X64:    return "x86_64-unknown-linux-gnu";
            case TargetArch::Arm64:  return "aarch64-unknown-linux-gnu";
            case TargetArch::Armv7a: return "armv7-unknown-linux-gnueabihf";
            }
            break;
        case TargetOs::Android:
            switch (arch) {
            case TargetArch::X86:    return "i686-linux-android28";
            case TargetArch::X64:    return "x86_64-linux-android28";
            case TargetArch::Arm64:  return "aarch64-linux-android28";
            case TargetArch::Armv7a: return "armv7a-linux-androideabi28";
            }
            break;
        case TargetOs::HarmonyOS:
            switch (arch) {
            case TargetArch::X86:    return "i686-linux-ohos";
            case TargetArch::X64:    return "x86_64-linux-ohos";
            case TargetArch::Arm64:  return "aarch64-linux-ohos";
            case TargetArch::Armv7a: return "armv7-linux-ohos";
            }
            break;
        }
        return "i686-pc-windows-msvc";
    }

    // Win32 IR 沿用空 triple（由 clang --target=i686-pc-windows-msvc 指定），保持既有 IR 输出兼容。
    [[nodiscard]] constexpr std::string_view llvmTriplePrefix() const noexcept {
        if (isWindows() && isX86())
            return "";
        return clangTriple();
    }

    [[nodiscard]] constexpr std::string_view staticLibSubdir() const noexcept {
        switch (os) {
        case TargetOs::Windows:
            switch (arch) {
            case TargetArch::X86:    return "win32";
            case TargetArch::X64:    return "win64";
            case TargetArch::Arm64:  return "win-arm64";
            case TargetArch::Armv7a: return "win-armv7";
            }
            break;
        case TargetOs::Linux:
            switch (arch) {
            case TargetArch::X86:    return "linux-x86-glibc";
            case TargetArch::X64:    return "linux-x64-glibc";
            case TargetArch::Arm64:  return "linux-arm64-glibc";
            case TargetArch::Armv7a: return "linux-armv7-glibc";
            }
            break;
        case TargetOs::Android:
            switch (arch) {
            case TargetArch::X86:    return "android-x86";
            case TargetArch::X64:    return "android-x86_64";
            case TargetArch::Arm64:  return "android-arm64-v8a";
            case TargetArch::Armv7a: return "android-armeabi-v7a";
            }
            break;
        case TargetOs::HarmonyOS:
            switch (arch) {
            case TargetArch::X86:    return "ohos-x86";
            case TargetArch::X64:    return "ohos-x86_64";
            case TargetArch::Arm64:  return "ohos-arm64-v8a";
            case TargetArch::Armv7a: return "ohos-armeabi-v7a";
            }
            break;
        }
        return "win32";
    }

    // ---- 与条件编译 / 支持库可用性 / EDK 平台标识的转换 ----
    [[nodiscard]] constexpr eobjparse::sections::MacroTarget toMacroTarget() const noexcept {
        return {
            .linuxX64 = os == TargetOs::Linux && arch == TargetArch::X64,
            .windowsX64 = os == TargetOs::Windows && arch == TargetArch::X64,
            .debug = debug != SourceDebug::Disabled,
            .staticLink = isStatic(),
            .androidArm64 = os == TargetOs::Android && arch == TargetArch::Arm64,
            .androidArmv7a = os == TargetOs::Android && arch == TargetArch::Armv7a,
            .androidX64 = os == TargetOs::Android && arch == TargetArch::X64,
        };
    }

    [[nodiscard]] constexpr edk::platform::ExtOs toExtOs() const noexcept {
        switch (os) {
        case TargetOs::Windows:   return edk::platform::ExtOs::Windows;
        case TargetOs::Linux:     return edk::platform::ExtOs::Linux;
        case TargetOs::Android:   return edk::platform::ExtOs::Android;
        case TargetOs::HarmonyOS: return edk::platform::ExtOs::HarmonyOS;
        }
        return edk::platform::ExtOs::Windows;
    }

    [[nodiscard]] constexpr edk::abi::OsFlag toEdkOsFlag() const noexcept {
        switch (os) {
        case TargetOs::Windows:   return edk::abi::OsFlag::Windows;
        case TargetOs::Linux:     return edk::abi::OsFlag::Linux;
        case TargetOs::Android:   return edk::abi::OsFlag::Android;
        case TargetOs::HarmonyOS: return edk::abi::OsFlag::None;
        }
        return edk::abi::OsFlag::None;
    }

    [[nodiscard]] constexpr project::TargetAvailability toTargetAvailability() const noexcept {
        return {
            .windows = isWindows(),
            .universal = isUniversal(),
            .android = isAndroid(),
            .targetOs = toExtOs(),
        };
    }

    // ---- 工厂：从命令行 + 工程系统信息 + 输出扩展名构造权威 TargetSpec ----
    [[nodiscard]] static TargetSpec FromCommandLine(
        const CommandLine& line,
        const eobjparse::sections::SystemInfo* system = nullptr,
        std::string_view outputExt = {});
};

}  // namespace easyc::config
