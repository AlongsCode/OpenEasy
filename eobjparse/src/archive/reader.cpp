#include "eobjparse/archive/reader.hpp"

#include <cstring>
#include <new>
#include <stdexcept>

#include "eobjparse/binary_io.hpp"

namespace eobjparse::archive {

std::expected<Archive, Diagnostic> ReadArchive(std::span<const u8> file) try {
    if (file.size() < kSignatureSize)
        return std::unexpected(MakeError("A0001", "文件太短，不是 .e 源码文件"));
    if (std::memcmp(file.data(), kArchiveSignature, kSignatureSize) != 0) {
        if (IsEncryptedShell(file))
            return std::unexpected(MakeError("A0002", "这是 WTLE 加密文件，请先经 LoadArchive 解密"));
        return std::unexpected(MakeError("A0003", "文件头不是 CNWTEPRG，不是易语言归档文件"));
    }

    Archive archive;
    std::size_t pos = kSignatureSize;
    u32 expectedSeq = 1u;

    while (file.size() - pos >= sizeof(u32)) {
        if (ReadU32At(file, pos) != kSectionMarker)
            break;
        if (file.size() - pos < kHeaderSize)
            return std::unexpected(MakeError("A0004", "段头被文件尾截断"));

        Section section;
        section.headerOffset = pos;
        section.recordChecksum = ReadU32At(file, pos + kHeaderRecordChecksumOffset);
        pos += kPrefixSize;

        const std::span<const u8> rec = file.subspan(pos, kRecordSize);
        std::memcpy(section.rawRecord.data(), rec.data(), kRecordSize);
        section.recordChecksumOk = Xor4(rec) == section.recordChecksum;
        section.id = ReadU32At(rec, offsetof(SectionRecord, id));
        section.align = ReadU16At(rec, offsetof(SectionRecord, align));
        section.sequence = ReadU32At(rec, offsetof(SectionRecord, sequence));
        section.important = ReadU32At(rec, offsetof(SectionRecord, important));
        section.dataChecksum = ReadU32At(rec, offsetof(SectionRecord, dataChecksum));
        section.dataSize = ReadU32At(rec, offsetof(SectionRecord, dataSize));
        std::memcpy(section.reserved.data(), rec.data() + offsetof(SectionRecord, reserved),
                    section.reserved.size());
        section.kind = ToSectionKind(section.id);
        section.name = (section.id == kClosingSectionId)
                           ? std::string()
                           : DecryptSectionName(section.id,
                                                rec.subspan(offsetof(SectionRecord, name), kSectionNameSize));
        pos += kRecordSize;

        if (section.sequence != expectedSeq)
            return std::unexpected(MakeError("A0005", "段序号不是从 1 起严格递增（期望 " +
                                                          std::to_string(expectedSeq) + " 实际 " +
                                                          std::to_string(section.sequence) + "）"));
        ++expectedSeq;

        if (section.dataSize > file.size() - pos)
            return std::unexpected(MakeError("A0006", "段体尺寸超出文件尾"));
        section.dataOffset = pos;
        if (section.dataSize > 0u)
            section.data.append(file.data() + pos, section.dataSize);
        section.dataChecksumOk = Xor4(file.subspan(pos, section.dataSize)) == section.dataChecksum;
        pos += section.dataSize;

        archive.sections.push_back(std::move(section));
    }

    if (archive.sections.empty())
        return std::unexpected(MakeError("A0007", "没有读到任何段"));
    archive.trailingBytes = file.size() - pos;
    if (archive.trailingBytes > 0u)
        archive.trailingData.append(file.data() + pos, archive.trailingBytes);
    return archive;
} catch (const std::bad_alloc&) {
    return std::unexpected(MakeError("A0011", "内存不足"));
} catch (const std::exception& ex) {
    return std::unexpected(MakeError("A0011", std::string("读取归档失败：") + ex.what()));
}

std::expected<Archive, Diagnostic> ReadArchive(const bytes& file) {
    return ReadArchive(std::span<const u8>(file.data(), file.size()));
}

} // namespace eobjparse::archive
