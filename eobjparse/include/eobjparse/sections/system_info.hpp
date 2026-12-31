#pragma once

// 段 0x02（系统信息段 SystemInfo）—— 固定 60 字节二进制记录。
// 已对照原版 e.exe:0x458370（保存）与 e.exe:0x45C910（读取）核对。

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr std::size_t kSystemInfoSize = 60u;
inline constexpr u32 kSystemInfoMagic = 0x00000001u;

#pragma pack(push, 1)
struct SystemInfoRecord {
    u16 major;
    u16 minor;
    u32 magic;
    u32 charset;
    u16 sourceMajor;
    u16 sourceMinor;
    u32 fileType;
    u32 reserved;
    u32 compileTarget;
    u8  reservedTail[32];
};
#pragma pack(pop)

static_assert(sizeof(SystemInfoRecord) == kSystemInfoSize);
static_assert(offsetof(SystemInfoRecord, major)         == 0);
static_assert(offsetof(SystemInfoRecord, minor)         == 2);
static_assert(offsetof(SystemInfoRecord, magic)         == 4);
static_assert(offsetof(SystemInfoRecord, charset)       == 8);
static_assert(offsetof(SystemInfoRecord, sourceMajor)   == 12);
static_assert(offsetof(SystemInfoRecord, sourceMinor)   == 14);
static_assert(offsetof(SystemInfoRecord, fileType)      == 16);
static_assert(offsetof(SystemInfoRecord, reserved)      == 20);
static_assert(offsetof(SystemInfoRecord, compileTarget) == 24);
static_assert(offsetof(SystemInfoRecord, reservedTail)  == 28);

enum class FileType : u32 {
    Source = 1u,
    Module = 3u,
};

enum class CompileTarget : u32 {
    WindowsForm      = 0u,
    WindowsConsole   = 1u,
    WindowsDll       = 2u,
    WindowsModule    = 1000u,
    LinuxConsole     = 10000u,
    LinuxModule      = 11000u,
    UniversalApp     = 20000u, // AlGUI，运行平台由本次构建目标指定
    AndroidNativeApp = 30001u, // 安卓原生程序 (实验性)
    HarmonyNativeApp = 30002u, // 鸿蒙原生程序 (实验性)
};

[[nodiscard]] inline constexpr bool IsMobileNativeTarget(CompileTarget t) noexcept {
    return t == CompileTarget::AndroidNativeApp || t == CompileTarget::HarmonyNativeApp;
}

struct SystemInfo {
    u16 major = 5;
    u16 minor = 9;
    u32 magic = kSystemInfoMagic;
    text::Charset charset = text::Charset::Gbk;
    u16 sourceMajor = 5;
    u16 sourceMinor = 0;
    FileType fileType = FileType::Source;
    u32 reserved = 0;                   // 原版 e.exe:0x458370 保存时强制写 0
    CompileTarget target = CompileTarget::WindowsForm;
    std::array<u8, 32> reservedTail{};  // +28..+59 显式保留补零尾部
    bytes extraTrailing;                // 防御性保留字段（若段体超过 60 字节则原样记录）
};

[[nodiscard]] std::string_view FileTypeName(FileType type) noexcept;
[[nodiscard]] std::string_view CompileTargetName(CompileTarget target) noexcept;

[[nodiscard]] std::expected<SystemInfo, Diagnostic> ReadSystemInfo(std::span<const u8> data);
[[nodiscard]] std::expected<SystemInfo, Diagnostic> ReadSystemInfo(const archive::Archive& archive);
[[nodiscard]] bytes WriteSystemInfo(const SystemInfo& info);

} // namespace eobjparse::sections
