#include "eobjparse/sections/system_info.hpp"

#include <cstring>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::sections {

std::string_view FileTypeName(FileType type) noexcept {
    switch (type) {
        case FileType::Source: return "易源码";
        case FileType::Module: return "易模块";
    }
    return "未知";
}

std::string_view CompileTargetName(CompileTarget target) noexcept {
    switch (target) {
        case CompileTarget::WindowsForm:    return "Windows 窗口程序";
        case CompileTarget::WindowsConsole: return "Windows 控制台程序";
        case CompileTarget::WindowsDll:     return "Windows 动态链接库";
        case CompileTarget::WindowsModule:  return "Windows 易模块";
        case CompileTarget::LinuxConsole:   return "Linux 控制台程序";
        case CompileTarget::LinuxModule:      return "Linux 易模块";
        case CompileTarget::UniversalApp:     return "全平台程序";
        case CompileTarget::AndroidNativeApp: return "安卓原生程序 (实验性)";
        case CompileTarget::HarmonyNativeApp: return "鸿蒙原生程序 (实验性)";
    }
    return "未知目标";
}

std::expected<SystemInfo, Diagnostic> ReadSystemInfo(std::span<const u8> data) {
    if (data.size() < kSystemInfoSize) {
        return std::unexpected(MakeError(
            "S0002", "系统信息段不足 " + std::to_string(kSystemInfoSize) + " 字节（实际 " +
                         std::to_string(data.size()) + "）"));
    }
    ByteReader r(data);
    SystemInfo info;
    u32 charsetRaw = 0;
    u32 fileTypeRaw = 0;
    u32 targetRaw = 0;
    if (!r.U16(info.major) || !r.U16(info.minor) || !r.U32(info.magic) ||
        !r.U32(charsetRaw) || !r.U16(info.sourceMajor) || !r.U16(info.sourceMinor) ||
        !r.U32(fileTypeRaw) || !r.U32(info.reserved) || !r.U32(targetRaw) ||
        !r.Bytes(info.reservedTail.data(), info.reservedTail.size())) {
        return std::unexpected(MakeError("S0002", "系统信息段：字段读取失败"));
    }
    info.charset = static_cast<text::Charset>(charsetRaw);
    info.fileType = static_cast<FileType>(fileTypeRaw);
    info.target = static_cast<CompileTarget>(targetRaw);
    if (!r.AtEnd()) {
        const auto rest = r.Rest();
        info.extraTrailing.assign(rest.data(), rest.size());
    }
    return info;
}

std::expected<SystemInfo, Diagnostic> ReadSystemInfo(const archive::Archive& archive) {
    const auto* sec = archive.Find(archive::SectionKind::SystemInfo);
    if (!sec)
        return std::unexpected(MakeError("S0001", "归档里没有系统信息段"));
    return ReadSystemInfo(std::span<const u8>(sec->data.data(), sec->data.size()));
}

bytes WriteSystemInfo(const SystemInfo& info) {
    ByteWriter w;
    w.U16(info.major);
    w.U16(info.minor);
    w.U32(info.magic);
    w.U32(static_cast<u32>(info.charset));
    w.U16(info.sourceMajor);
    w.U16(info.sourceMinor);
    w.U32(static_cast<u32>(info.fileType));
    w.U32(info.reserved);
    w.U32(static_cast<u32>(info.target));
    w.Raw(info.reservedTail.data(), info.reservedTail.size());
    if (!info.extraTrailing.empty())
        w.Raw(info.extraTrailing);
    return std::move(w.buffer);
}

} // namespace eobjparse::sections
