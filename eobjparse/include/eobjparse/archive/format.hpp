#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/archive/records.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::archive {

enum class SectionRole {
    Compile,
    Module,
    Deprecated,
    IdeOnly,
    Structural,
};

struct Section {
    u64 headerOffset = 0;
    u64 dataOffset = 0;
    u32 recordChecksum = 0;
    bool recordChecksumOk = false;
    std::array<u8, kRecordSize> rawRecord{};
    u32 id = 0;
    std::optional<SectionKind> kind;
    std::string name;              // 解密后的 UTF-8 段名（Closing 段为空）
    u16 align = 0;                 // 显式保留 +34 处的对齐字节，以便往返写回保持一致
    u32 sequence = 0;
    u32 important = 0;
    u32 dataChecksum = 0;
    bool dataChecksumOk = false;
    u32 dataSize = 0;
    std::array<u8, 40> reserved{}; // 显式保留 +52..+91 处的保留区字节，以便往返写回保持一致
    bytes data;
};

struct Archive {
    std::vector<Section> sections;
    std::size_t trailingBytes = 0;
    bytes trailingData;
    bool protectedModule = false; // 若由 WTLE 0x00020001 加密模块壳解包而来，则为 true

    [[nodiscard]] const Section* Find(SectionKind kind) const noexcept {
        const u32 target = SectionKindId(kind);
        for (const auto& s : sections)
            if (s.id == target)
                return &s;
        return nullptr;
    }

    [[nodiscard]] Section* Find(SectionKind kind) noexcept {
        const u32 target = SectionKindId(kind);
        for (auto& s : sections)
            if (s.id == target)
                return &s;
        return nullptr;
    }
};

[[nodiscard]] std::optional<SectionKind> ToSectionKind(u32 id) noexcept;
[[nodiscard]] std::string_view SectionKindName(SectionKind kind) noexcept;
[[nodiscard]] std::string_view CanonicalSectionNameGbk(SectionKind kind) noexcept;
[[nodiscard]] std::optional<SectionRole> RoleOf(SectionKind kind) noexcept;
[[nodiscard]] std::string_view SectionRoleName(SectionRole role) noexcept;

// 判断是否为原版 e.exe 发布 .ec 模块时会省略的仅源码段
// （e.exe:0x458DCD 会跳过 0x05/0x10/0x11/0x09/0x0A/0x0E；同时清空 m_modules 从而省略 0x0C/0x0F；
// 0x06 为旧版编辑信息段；0x0B 会按已公开的类模块重新生成）。
[[nodiscard]] bool IsSourceOnlySection(SectionKind kind) noexcept;
[[nodiscard]] bool IsSourceOnlySection(u32 id) noexcept;

[[nodiscard]] u32 Xor4(std::span<const u8> data) noexcept;
[[nodiscard]] std::string DecryptSectionName(u32 id, std::span<const u8> field);
void EncryptSectionName(u32 id, std::string_view gbkName, char (&out)[kSectionNameSize]) noexcept;
[[nodiscard]] bool IsEncryptedShell(std::span<const u8> data) noexcept;

} // namespace eobjparse::archive
