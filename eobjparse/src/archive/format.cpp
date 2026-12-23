#include "eobjparse/archive/format.hpp"

#include "edk/ids.hpp"
#include "eobjparse/text.hpp"

namespace eobjparse::archive {

namespace {
constexpr char kNameUserInfo[]         = "用户信息段";
constexpr char kNameSystemInfo[]       = "系统信息段";
constexpr char kNameProgram[]          = "程序段";
constexpr char kNameProgramResource[]  = "程序资源段";
constexpr char kNameLostProgram[]      = "可丢失程序段";
constexpr char kNameEditInfo[]         = "编辑信息段";
constexpr char kNameClosing[]          = "收尾段";
constexpr char kNameInitialModule[]    = "初始模块段";
constexpr char kNameEditInfo2[]        = "编辑信息段2";
constexpr char kNameAuxInfo1[]         = "辅助信息段1";
constexpr char kNameAuxInfo2[]         = "辅助信息段2";
constexpr char kNameModuleRecord[]     = "易模块记录段";
constexpr char kNamePackageInfo1[]     = "易包信息段1";
constexpr char kNameEditFilter[]       = "编辑过滤器信息段";
constexpr char kNameModuleRecord2[]    = "易模块记录段2";
constexpr char kNameAuxInfo3[]           = "辅助信息段3";
constexpr char kNameCompileCondition[]   = "编译条件信息段";
constexpr char kNameExtendedAttributes[] = "扩展属性段";

// 原版 e.exe:0x458365..0x459524 写出的精确 GBK 段名。
constexpr char kGbkUserInfo[]            = "\xD3\xC3\xBB\xA7\xD0\xC5\xCF\xA2\xB6\xCE";
constexpr char kGbkSystemInfo[]          = "\xCF\xB5\xCD\xB3\xD0\xC5\xCF\xA2\xB6\xCE";
constexpr char kGbkProgram[]             = "\xB3\xCC\xD0\xF2\xB6\xCE";
constexpr char kGbkProgramResource[]     = "\xB3\xCC\xD0\xF2\xD7\xCA\xD4\xB4\xB6\xCE";
constexpr char kGbkLostProgram[]         = "\xBF\xC9\xB6\xAA\xCA\xA7\xB3\xCC\xD0\xF2\xB6\xCE";
constexpr char kGbkEditInfo[]            = "\xB1\xE0\xBC\xAD\xD0\xC5\xCF\xA2\xB6\xCE";
constexpr char kGbkInitialModule[]       = "\xB3\xF5\xCA\xBC\xC4\xA3\xBF\xE9\xB6\xCE";
constexpr char kGbkEditInfo2[]           = "\xB1\xE0\xBC\xAD\xD0\xC5\xCF\xA2\xB6\xCE" "2";
constexpr char kGbkAuxInfo1[]            = "\xB8\xA8\xD6\xFA\xD0\xC5\xCF\xA2\xB6\xCE" "1";
constexpr char kGbkAuxInfo2[]            = "\xB8\xA8\xD6\xFA\xD0\xC5\xCF\xA2\xB6\xCE" "2";
constexpr char kGbkModuleRecord[]        = "\xD2\xD7\xC4\xA3\xBF\xE9\xBC\xC7\xC2\xBC\xB6\xCE";
constexpr char kGbkPackageInfo1[]        = "\xD2\xD7\xB0\xFC\xD0\xC5\xCF\xA2\xB6\xCE" "1";
constexpr char kGbkEditFilter[]          = "\xB1\xE0\xBC\xAD\xB9\xFD\xC2\xCB\xC6\xF7\xD0\xC5\xCF\xA2\xB6\xCE";
constexpr char kGbkModuleRecord2[]       = "\xD2\xD7\xC4\xA3\xBF\xE9\xBC\xC7\xC2\xBC\xB6\xCE" "2";
constexpr char kGbkAuxInfo3[]            = "\xB8\xA8\xD6\xFA\xD0\xC5\xCF\xA2\xB6\xCE" "3";
constexpr char kGbkCompileCondition[]    = "\xB1\xE0\xD2\xEB\xCC\xF5\xBC\xFE\xD0\xC5\xCF\xA2\xB6\xCE";
constexpr char kGbkExtendedAttributes[]  = "\xC0\xA9\xD5\xB9\xCA\xF4\xD0\xD4\xB6\xCE";
} // namespace

std::optional<SectionKind> ToSectionKind(u32 id) noexcept {
    switch (static_cast<SectionKind>(id)) {
    case SectionKind::UserInfo:
    case SectionKind::SystemInfo:
    case SectionKind::Program:
    case SectionKind::ProgramResource:
    case SectionKind::LostProgram:
    case SectionKind::EditInfo:
    case SectionKind::Closing:
    case SectionKind::InitialModule:
    case SectionKind::EditInfo2:
    case SectionKind::AuxInfo1:
    case SectionKind::AuxInfo2:
    case SectionKind::ModuleRecord:
    case SectionKind::PackageInfo1:
    case SectionKind::EditFilter:
    case SectionKind::ModuleRecord2:
    case SectionKind::AuxInfo3:
    case SectionKind::CompileCondition:
    case SectionKind::ExtendedAttributes:
        return static_cast<SectionKind>(id);
    }
    return std::nullopt;
}

std::string_view SectionKindName(SectionKind kind) noexcept {
    switch (kind) {
    case SectionKind::UserInfo:           return kNameUserInfo;
    case SectionKind::SystemInfo:         return kNameSystemInfo;
    case SectionKind::Program:            return kNameProgram;
    case SectionKind::ProgramResource:    return kNameProgramResource;
    case SectionKind::LostProgram:        return kNameLostProgram;
    case SectionKind::EditInfo:           return kNameEditInfo;
    case SectionKind::Closing:            return kNameClosing;
    case SectionKind::InitialModule:      return kNameInitialModule;
    case SectionKind::EditInfo2:          return kNameEditInfo2;
    case SectionKind::AuxInfo1:           return kNameAuxInfo1;
    case SectionKind::AuxInfo2:           return kNameAuxInfo2;
    case SectionKind::ModuleRecord:       return kNameModuleRecord;
    case SectionKind::PackageInfo1:       return kNamePackageInfo1;
    case SectionKind::EditFilter:         return kNameEditFilter;
    case SectionKind::ModuleRecord2:      return kNameModuleRecord2;
    case SectionKind::AuxInfo3:           return kNameAuxInfo3;
    case SectionKind::CompileCondition:   return kNameCompileCondition;
    case SectionKind::ExtendedAttributes: return kNameExtendedAttributes;
    }
    return "未知段";
}

std::string_view CanonicalSectionNameGbk(SectionKind kind) noexcept {
    switch (kind) {
    case SectionKind::UserInfo:           return kGbkUserInfo;
    case SectionKind::SystemInfo:         return kGbkSystemInfo;
    case SectionKind::Program:            return kGbkProgram;
    case SectionKind::ProgramResource:    return kGbkProgramResource;
    case SectionKind::LostProgram:        return kGbkLostProgram;
    case SectionKind::EditInfo:           return kGbkEditInfo;
    case SectionKind::Closing:            return {};
    case SectionKind::InitialModule:      return kGbkInitialModule;
    case SectionKind::EditInfo2:          return kGbkEditInfo2;
    case SectionKind::AuxInfo1:           return kGbkAuxInfo1;
    case SectionKind::AuxInfo2:           return kGbkAuxInfo2;
    case SectionKind::ModuleRecord:       return kGbkModuleRecord;
    case SectionKind::PackageInfo1:       return kGbkPackageInfo1;
    case SectionKind::EditFilter:         return kGbkEditFilter;
    case SectionKind::ModuleRecord2:      return kGbkModuleRecord2;
    case SectionKind::AuxInfo3:           return kGbkAuxInfo3;
    case SectionKind::CompileCondition:   return kGbkCompileCondition;
    case SectionKind::ExtendedAttributes: return kGbkExtendedAttributes;
    }
    return {};
}

std::optional<SectionRole> RoleOf(SectionKind kind) noexcept {
    switch (kind) {
    case SectionKind::SystemInfo:
    case SectionKind::UserInfo:
    case SectionKind::Program:
    case SectionKind::ProgramResource:
    case SectionKind::LostProgram:
    case SectionKind::AuxInfo1:
    case SectionKind::AuxInfo2:
    case SectionKind::CompileCondition:
    case SectionKind::PackageInfo1:
    case SectionKind::ExtendedAttributes:
        return SectionRole::Compile;
    case SectionKind::InitialModule:
    case SectionKind::ModuleRecord:
    case SectionKind::ModuleRecord2:
    case SectionKind::AuxInfo3:
        return SectionRole::Module;
    case SectionKind::EditInfo:
    case SectionKind::EditInfo2:
    case SectionKind::EditFilter:
        return SectionRole::IdeOnly;
    case SectionKind::Closing:
        return SectionRole::Structural;
    }
    return std::nullopt;
}

std::string_view SectionRoleName(SectionRole role) noexcept {
    switch (role) {
    case SectionRole::Compile:    return "参与编译";
    case SectionRole::Module:     return "模块相关";
    case SectionRole::Deprecated: return "已废弃（易包）";
    case SectionRole::IdeOnly:    return "仅 IDE";
    case SectionRole::Structural: return "结构";
    }
    return "未知";
}

bool IsSourceOnlySection(SectionKind kind) noexcept {
    switch (kind) {
    case SectionKind::LostProgram:
    case SectionKind::EditInfo:
    case SectionKind::EditInfo2:
    case SectionKind::AuxInfo1:
    case SectionKind::ModuleRecord:
    case SectionKind::EditFilter:
    case SectionKind::ModuleRecord2: // 不可泄漏到发布的 .ec 模块中
    case SectionKind::AuxInfo3:
    case SectionKind::CompileCondition:
        return true;
    default:
        return false;
    }
}

bool IsSourceOnlySection(u32 id) noexcept {
    const auto k = ToSectionKind(id);
    return k.has_value() && IsSourceOnlySection(*k);
}

u32 Xor4(std::span<const u8> data) noexcept {
    u8 lanes[4] = {0, 0, 0, 0};
    for (std::size_t i = 0; i < data.size(); ++i)
        lanes[i & 3u] ^= data[i];
    return static_cast<u32>(lanes[0]) |
           (static_cast<u32>(lanes[1]) << 8u) |
           (static_cast<u32>(lanes[2]) << 16u) |
           (static_cast<u32>(lanes[3]) << 24u);
}

std::string DecryptSectionName(u32 id, std::span<const u8> field) {
    const u8 key[4] = {
        static_cast<u8>(id & 0xFFu),
        static_cast<u8>((id >> 8u) & 0xFFu),
        static_cast<u8>((id >> 16u) & 0xFFu),
        static_cast<u8>(edk::ids::KindByte(id)),
    };
    std::string raw;
    raw.reserve(kSectionNameSize);
    for (std::size_t i = 0; i < field.size() && i < kSectionNameSize; ++i) {
        const char ch = static_cast<char>(field[i] ^ key[(i + 1u) & 3u]);
        if (ch == '\0')
            break;
        raw.push_back(ch);
    }
    return text::GbkToUtf8(raw);
}

void EncryptSectionName(u32 id, std::string_view gbkName, char (&out)[kSectionNameSize]) noexcept {
    if (id == kClosingSectionId) {
        // 原版 e.exe:0x4595F4 使收尾段（Closing）的 30 字节段名区保持全 0（不异或）。
        for (std::size_t i = 0; i < kSectionNameSize; ++i)
            out[i] = 0;
        return;
    }
    const u8 key[4] = {
        static_cast<u8>(id & 0xFFu),
        static_cast<u8>((id >> 8u) & 0xFFu),
        static_cast<u8>((id >> 16u) & 0xFFu),
        static_cast<u8>(edk::ids::KindByte(id)),
    };
    for (std::size_t i = 0; i < kSectionNameSize; ++i) {
        const u8 plain = (i < gbkName.size()) ? static_cast<u8>(gbkName[i]) : 0u;
        out[i] = static_cast<char>(plain ^ key[(i + 1u) & 3u]);
    }
}

bool IsEncryptedShell(std::span<const u8> data) noexcept {
    return data.size() >= 4u && data[0] == 'W' && data[1] == 'T' && data[2] == 'L' && data[3] == 'E';
}

} // namespace eobjparse::archive
