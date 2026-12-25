#include "eobjparse/binary_io.hpp"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace eobjparse {

u16 ReadU16At(std::span<const u8> data, std::size_t offset) noexcept {
    if (offset > data.size() || data.size() - offset < 2u)
        return 0;
    return static_cast<u16>(static_cast<u16>(data[offset]) |
                            (static_cast<u16>(data[offset + 1]) << 8u));
}

u32 ReadU32At(std::span<const u8> data, std::size_t offset) noexcept {
    if (offset > data.size() || data.size() - offset < 4u)
        return 0;
    return static_cast<u32>(data[offset]) |
           (static_cast<u32>(data[offset + 1]) << 8u) |
           (static_cast<u32>(data[offset + 2]) << 16u) |
           (static_cast<u32>(data[offset + 3]) << 24u);
}

u64 ReadU64At(std::span<const u8> data, std::size_t offset) noexcept {
    if (offset > data.size() || data.size() - offset < 8u)
        return 0;
    const u64 lo = ReadU32At(data, offset);
    const u64 hi = ReadU32At(data, offset + 4u);
    return lo | (hi << 32u);
}

double ReadF64At(std::span<const u8> data, std::size_t offset) noexcept {
    if (offset > data.size() || data.size() - offset < 8u)
        return 0.0;
    const u64 bits = ReadU64At(data, offset);
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

u16 ReadU16At(bytes_view data, std::size_t offset) noexcept {
    return ReadU16At(std::span<const u8>(data.data(), data.size()), offset);
}

u32 ReadU32At(bytes_view data, std::size_t offset) noexcept {
    return ReadU32At(std::span<const u8>(data.data(), data.size()), offset);
}

u64 ReadU64At(bytes_view data, std::size_t offset) noexcept {
    return ReadU64At(std::span<const u8>(data.data(), data.size()), offset);
}

double ReadF64At(bytes_view data, std::size_t offset) noexcept {
    return ReadF64At(std::span<const u8>(data.data(), data.size()), offset);
}

u16 ReadU16At(const bytes& data, std::size_t offset) noexcept {
    return ReadU16At(std::span<const u8>(data.data(), data.size()), offset);
}

u32 ReadU32At(const bytes& data, std::size_t offset) noexcept {
    return ReadU32At(std::span<const u8>(data.data(), data.size()), offset);
}

u64 ReadU64At(const bytes& data, std::size_t offset) noexcept {
    return ReadU64At(std::span<const u8>(data.data(), data.size()), offset);
}

double ReadF64At(const bytes& data, std::size_t offset) noexcept {
    return ReadF64At(std::span<const u8>(data.data(), data.size()), offset);
}

void WriteU32At(bytes& data, std::size_t offset, u32 value) {
    if (offset > data.size() || data.size() - offset < 4u)
        throw std::out_of_range("eobjparse::WriteU32At out of range");
    u8* p = data.mutable_data() + offset;
    p[0] = static_cast<u8>(value & 0xFFu);
    p[1] = static_cast<u8>((value >> 8u) & 0xFFu);
    p[2] = static_cast<u8>((value >> 16u) & 0xFFu);
    p[3] = static_cast<u8>((value >> 24u) & 0xFFu);
}

bool ByteReader::Skip(std::size_t count) noexcept {
    if (count > Remaining())
        return false;
    pos_ += count;
    return true;
}

bool ByteReader::U8(u8& out) noexcept {
    if (Remaining() < 1u)
        return false;
    out = data_[pos_++];
    return true;
}

bool ByteReader::U16(u16& out) noexcept {
    if (Remaining() < 2u)
        return false;
    out = ReadU16At(data_, pos_);
    pos_ += 2u;
    return true;
}

bool ByteReader::U32(u32& out) noexcept {
    if (Remaining() < 4u)
        return false;
    out = ReadU32At(data_, pos_);
    pos_ += 4u;
    return true;
}

bool ByteReader::I32(i32& out) noexcept {
    u32 raw = 0;
    if (!U32(raw))
        return false;
    out = static_cast<i32>(raw);
    return true;
}

bool ByteReader::Bytes(void* dst, std::size_t count) noexcept {
    if (count > Remaining())
        return false;
    if (count > 0u)
        std::memcpy(dst, data_.data() + pos_, count);
    pos_ += count;
    return true;
}

bool ByteReader::Bytes(bytes& out, std::size_t count) {
    if (count > Remaining())
        return false;
    out.clear();
    if (count > 0u)
        out.append(data_.data() + pos_, count);
    pos_ += count;
    return true;
}

bool ByteReader::Blob(bytes& out) {
    u32 len = 0;
    if (!U32(len))
        return false;
    return Bytes(out, len);
}

bool ByteReader::Count(u32& out) noexcept {
    u16 small = 0;
    if (!U16(small))
        return false;
    if (small != 0xFFFFu) {
        out = small;
        return true;
    }
    return U32(out);
}

bool ByteReader::RawString(std::string& out) {
    u32 len = 0;
    if (!U32(len) || len > Remaining())
        return false;
    out.assign(reinterpret_cast<const char*>(data_.data() + pos_), len);
    pos_ += len;
    return true;
}

bool ByteReader::Text(std::string& out, text::Charset cs) {
    std::string raw;
    if (!RawString(raw))
        return false;
    out = text::DecodeToUtf8(raw, cs);
    return true;
}

bool ByteReader::ZeroTerminatedRaw(std::string& out) {
    const std::size_t start = pos_;
    while (pos_ < data_.size() && data_[pos_] != 0u)
        ++pos_;
    if (pos_ >= data_.size())
        return false;
    out.assign(reinterpret_cast<const char*>(data_.data() + start), pos_ - start);
    ++pos_;
    return true;
}

bool ByteReader::ZeroTerminatedText(std::string& out, text::Charset cs) {
    std::string raw;
    if (!ZeroTerminatedRaw(raw))
        return false;
    out = text::DecodeToUtf8(raw, cs);
    return true;
}

bool ByteReader::StringArray(std::vector<std::string>& out, text::Charset cs) {
    u32 count = 0;
    if (!Count(count) || count > Remaining() / 4u)
        return false;
    out.clear();
    out.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        std::string item;
        if (!Text(item, cs))
            return false;
        out.push_back(std::move(item));
    }
    return true;
}

void ByteWriter::Raw(const void* data, std::size_t size) {
    if (size > 0u)
        buffer.append(data, size);
}

void ByteWriter::Raw(std::span<const u8> data) {
    Raw(data.data(), data.size());
}

void ByteWriter::Raw(const bytes& data) {
    Raw(data.data(), data.size());
}

void ByteWriter::U8(u8 value) {
    buffer.push_back(value);
}

void ByteWriter::U16(u16 value) {
    const u8 le[2] = {
        static_cast<u8>(value & 0xFFu),
        static_cast<u8>((value >> 8u) & 0xFFu),
    };
    Raw(le, sizeof(le));
}

void ByteWriter::U32(u32 value) {
    const u8 le[4] = {
        static_cast<u8>(value & 0xFFu),
        static_cast<u8>((value >> 8u) & 0xFFu),
        static_cast<u8>((value >> 16u) & 0xFFu),
        static_cast<u8>((value >> 24u) & 0xFFu),
    };
    Raw(le, sizeof(le));
}

void ByteWriter::I32(i32 value) {
    U32(static_cast<u32>(value));
}

void ByteWriter::Zeros(std::size_t count) {
    if (count == 0u) return;
    const u8 zeros[64] = {};
    while (count > 0u) {
        const std::size_t chunk = count < sizeof(zeros) ? count : sizeof(zeros);
        Raw(zeros, chunk);
        count -= chunk;
    }
}

void ByteWriter::Blob(std::span<const u8> data) {
    U32(static_cast<u32>(data.size()));
    Raw(data);
}

void ByteWriter::Blob(const bytes& data) {
    Blob(std::span<const u8>(data.data(), data.size()));
}

void ByteWriter::Count(std::size_t count) {
    if (count < 0xFFFFu) {
        U16(static_cast<u16>(count));
    } else {
        U16(0xFFFFu);
        U32(static_cast<u32>(count));
    }
}

void ByteWriter::RawString(std::string_view raw) {
    U32(static_cast<u32>(raw.size()));
    Raw(raw.data(), raw.size());
}

void ByteWriter::Text(std::string_view utf8, text::Charset cs) {
    const std::string encoded = text::EncodeFromUtf8(utf8, cs);
    RawString(encoded);
}

void ByteWriter::ZeroTerminatedRaw(std::string_view raw) {
    Raw(raw.data(), raw.size());
    U8(0u);
}

void ByteWriter::ZeroTerminatedText(std::string_view utf8, text::Charset cs) {
    const std::string encoded = text::EncodeFromUtf8(utf8, cs);
    ZeroTerminatedRaw(encoded);
}

void ByteWriter::StringArray(const std::vector<std::string>& items, text::Charset cs) {
    Count(items.size());
    for (const auto& item : items)
        Text(item, cs);
}

std::expected<std::vector<RecordEntry>, Diagnostic> ReadRecordTable(
    std::span<const u8> block, u32 count, std::string_view what,
    bool* normalizedInclusiveLengths) {
    if (normalizedInclusiveLengths)
        *normalizedInclusiveLengths = false;
    if (count > block.size() / 8u)
        return std::unexpected(MakeError("E0101", std::string(what) + "：条数超出表长"));
    const std::size_t recordsStart = static_cast<std::size_t>(count) * 8u;
    const std::size_t dataBytes = block.size() - recordsStart;
    std::vector<RecordEntry> out;
    out.reserve(count);
    if (count == 0u)
        return out;

    struct RawHeader {
        u32 id = 0;
        u32 offset = 0;
        u32 recBytes = 0;
    };
    std::vector<RawHeader> headers;
    headers.reserve(count);
    std::vector<u32> sortedOffsets;
    sortedOffsets.reserve(count);
    for (u32 i = 0; i < count; ++i) {
        const u32 id = ReadU32At(block, static_cast<std::size_t>(i) * 4u);
        const u32 offset = ReadU32At(block, (static_cast<std::size_t>(count) + i) * 4u);
        if (offset > dataBytes || dataBytes - offset < 4u)
            return std::unexpected(MakeError("E0102", std::string(what) + "：记录偏移越界"));
        const std::size_t recAt = recordsStart + offset;
        const u32 recBytes = ReadU32At(block, recAt);
        headers.push_back(RawHeader{id, offset, recBytes});
        sortedOffsets.push_back(offset);
    }

    // 第三方混淆/重打包工具（以及部分历史工具）会在记录头写入“含自身 4 字节”的总长；
    // 原版 e.exe 按偏移顺次读取字段、忽略该长度头。这里在全表槽位跨度严格吻合时启用兼容解包，
    // 对真正截断或损坏的文件仍保留 E0103 强校验。
    std::sort(sortedOffsets.begin(), sortedOffsets.end());
    bool distinctOffsets = true;
    for (std::size_t i = 1; i < sortedOffsets.size(); ++i) {
        if (sortedOffsets[i] == sortedOffsets[i - 1]) {
            distinctOffsets = false;
            break;
        }
    }
    bool inclusiveLengths = false;
    if (distinctOffsets) {
        inclusiveLengths = true;
        for (const auto& h : headers) {
            auto it = std::upper_bound(sortedOffsets.begin(), sortedOffsets.end(), h.offset);
            const bool isLast = (it == sortedOffsets.end());
            const std::size_t nextOff = isLast ? dataBytes : static_cast<std::size_t>(*it);
            const std::size_t slotSpan = nextOff - static_cast<std::size_t>(h.offset);
            if (h.recBytes < 4u) {
                inclusiveLengths = false;
                break;
            }
            if (isLast && count > 1u) {
                if (static_cast<std::size_t>(h.recBytes) > slotSpan) {
                    inclusiveLengths = false;
                    break;
                }
            } else if (static_cast<std::size_t>(h.recBytes) != slotSpan) {
                inclusiveLengths = false;
                break;
            }
        }
    }

    for (const auto& h : headers) {
        const std::size_t recAt = recordsStart + h.offset;
        const std::size_t bodyBytes = inclusiveLengths
            ? static_cast<std::size_t>(h.recBytes - 4u)
            : static_cast<std::size_t>(h.recBytes);
        if (bodyBytes > block.size() - recAt - 4u)
            return std::unexpected(MakeError("E0103", std::string(what) + "：记录长度越界"));
        RecordEntry entry;
        entry.id = h.id;
        if (bodyBytes > 0u)
            entry.body.append(block.data() + recAt + 4u, bodyBytes);
        out.push_back(std::move(entry));
    }
    if (normalizedInclusiveLengths)
        *normalizedInclusiveLengths = inclusiveLengths;
    return out;
}

bytes WriteRecordTable(const std::vector<RecordEntry>& entries) {
    ByteWriter ids, offsets, records;
    for (const auto& entry : entries) {
        ids.U32(entry.id);
        offsets.U32(static_cast<u32>(records.buffer.size()));
        records.Blob(entry.body);
    }
    ids.Raw(offsets.buffer);
    ids.Raw(records.buffer);
    return std::move(ids.buffer);
}

std::expected<std::vector<PointerFrameEntry>, Diagnostic> ReadPointerFrame(
    ByteReader& reader, std::string_view what) {
    u32 frameBytes = 0;
    if (!reader.U32(frameBytes) || frameBytes % 8u != 0u || frameBytes > reader.Remaining())
        return std::unexpected(MakeError("E0110", std::string(what) + "：集合帧长度不合法"));
    const u32 count = frameBytes / 8u;
    std::vector<PointerFrameEntry> out(count);
    for (u32 i = 0; i < count; ++i)
        if (!reader.U32(out[i].id))
            return std::unexpected(MakeError("E0111", std::string(what) + "：ID 读失败"));
    for (u32 i = 0; i < count; ++i)
        if (!reader.U32(out[i].pointerSlot))
            return std::unexpected(MakeError("E0112", std::string(what) + "：指针槽读失败"));
    return out;
}

void WritePointerFrame(ByteWriter& writer, const std::vector<PointerFrameEntry>& entries) {
    writer.U32(static_cast<u32>(entries.size() * 8u));
    for (const auto& entry : entries)
        writer.U32(entry.id);
    for (const auto& entry : entries)
        writer.U32(entry.pointerSlot);
}

} // namespace eobjparse
