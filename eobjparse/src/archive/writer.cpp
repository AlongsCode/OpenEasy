#include "eobjparse/archive/writer.hpp"

#include <cstring>

#include "eobjparse/text.hpp"

namespace eobjparse::archive {

SectionRecord MakeSectionRecord(
    u32 id, std::string_view gbkName, u32 sequence, u32 important,
    std::span<const u8> payload, u16 align, const std::array<u8, 40>& reserved) {
    SectionRecord rec{};
    rec.id = id;
    EncryptSectionName(id, gbkName, rec.name);
    rec.align = align;
    rec.sequence = sequence;
    rec.important = (id == kClosingSectionId) ? 0u : important;
    rec.dataChecksum = (id == kClosingSectionId || payload.empty()) ? 0u : Xor4(payload);
    rec.dataSize = (id == kClosingSectionId) ? 0u : static_cast<u32>(payload.size());
    std::memcpy(rec.reserved, reserved.data(), sizeof(rec.reserved));
    return rec;
}

SectionRecord MakeSectionRecord(
    SectionKind kind, u32 sequence, u32 important, std::span<const u8> payload) {
    return MakeSectionRecord(SectionKindId(kind), CanonicalSectionNameGbk(kind),
                             sequence, important, payload);
}

void AppendSectionFrame(bytes& out, const SectionRecord& record,
                        std::span<const u8> payload, bool protectedModule) {
    SectionRecord disk = record;
    const auto* recBytes = reinterpret_cast<const u8*>(&disk);
    SectionPrefix prefix{};
    prefix.marker = kSectionMarker;
    prefix.recordChecksum = Xor4(std::span<const u8>(recBytes, kRecordSize));
    if (protectedModule)
        disk.dataSize ^= 1u;

    out.append(&prefix, sizeof(prefix));
    out.append(&disk, sizeof(disk));
    if (!payload.empty())
        out.append(payload.data(), payload.size());
}

bytes BuildSectionFrame(
    u32 id, std::string_view gbkName, u32 sequence, u32 important,
    std::span<const u8> payload, bool protectedModule,
    u16 align, const std::array<u8, 40>& reserved) {
    bytes out;
    const SectionRecord rec = MakeSectionRecord(id, gbkName, sequence, important, payload, align, reserved);
    AppendSectionFrame(out, rec, payload, protectedModule);
    return out;
}

bytes WriteArchive(const Archive& archive, bool protectedModule) {
    bytes out;
    out.append(kArchiveSignature, kSignatureSize);
    u32 seq = 1u;
    for (const auto& s : archive.sections) {
        const std::string gbkName = s.name.empty()
                                        ? (s.kind ? std::string(CanonicalSectionNameGbk(*s.kind)) : std::string())
                                        : text::Utf8ToGbk(s.name);
        const std::span<const u8> payload(s.data.data(), s.data.size());
        SectionRecord rec = MakeSectionRecord(
            s.id, gbkName, seq++, s.important, payload, s.align, s.reserved);
        // 若原始段记录包含自定义加密段名字节，则原样保留。
        bool hasRawRecord = false;
        for (u8 b : s.rawRecord) {
            if (b != 0u) { hasRawRecord = true; break; }
        }
        if (hasRawRecord) {
            std::memcpy(rec.name, s.rawRecord.data() + offsetof(SectionRecord, name), kSectionNameSize);
        }
        AppendSectionFrame(out, rec, payload, protectedModule);
    }
    if (!archive.trailingData.empty())
        out.append(archive.trailingData.data(), archive.trailingData.size());
    return out;
}

} // namespace eobjparse::archive
