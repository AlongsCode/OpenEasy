#pragma once

// 易语言二进制流与集合帧读写工具（对应 MFC CArchive 与 CFreqMem 帧格式）。

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse {

[[nodiscard]] u16 ReadU16At(std::span<const u8> data, std::size_t offset) noexcept;
[[nodiscard]] u32 ReadU32At(std::span<const u8> data, std::size_t offset) noexcept;
[[nodiscard]] u64 ReadU64At(std::span<const u8> data, std::size_t offset) noexcept;
[[nodiscard]] double ReadF64At(std::span<const u8> data, std::size_t offset) noexcept;
[[nodiscard]] u16 ReadU16At(bytes_view data, std::size_t offset) noexcept;
[[nodiscard]] u32 ReadU32At(bytes_view data, std::size_t offset) noexcept;
[[nodiscard]] u64 ReadU64At(bytes_view data, std::size_t offset) noexcept;
[[nodiscard]] double ReadF64At(bytes_view data, std::size_t offset) noexcept;
[[nodiscard]] u16 ReadU16At(const bytes& data, std::size_t offset) noexcept;
[[nodiscard]] u32 ReadU32At(const bytes& data, std::size_t offset) noexcept;
[[nodiscard]] u64 ReadU64At(const bytes& data, std::size_t offset) noexcept;
[[nodiscard]] double ReadF64At(const bytes& data, std::size_t offset) noexcept;
void WriteU32At(bytes& data, std::size_t offset, u32 value);

class ByteReader {
public:
    explicit ByteReader(std::span<const u8> data) noexcept : data_(data) {}
    explicit ByteReader(bytes_view data) noexcept : data_(data.data(), data.size()) {}
    explicit ByteReader(const bytes& data) noexcept : data_(data.data(), data.size()) {}

    [[nodiscard]] std::size_t Position() const noexcept { return pos_; }
    [[nodiscard]] std::size_t Size() const noexcept { return data_.size(); }
    [[nodiscard]] std::size_t Remaining() const noexcept { return data_.size() - pos_; }
    [[nodiscard]] bool AtEnd() const noexcept { return pos_ == data_.size(); }
    [[nodiscard]] std::span<const u8> Rest() const noexcept { return data_.subspan(pos_); }
    [[nodiscard]] std::span<const u8> All() const noexcept { return data_; }

    bool Skip(std::size_t count) noexcept;
    bool U8(u8& out) noexcept;
    bool U16(u16& out) noexcept;
    bool U32(u32& out) noexcept;
    bool I32(i32& out) noexcept;
    bool Bytes(void* dst, std::size_t count) noexcept;
    bool Bytes(bytes& out, std::size_t count);
    bool Blob(bytes& out);                            // [u32 字节长][原始字节]
    bool Count(u32& out) noexcept;                    // MFC CArchive::ReadCount（u16；0xFFFF 后接 u32）
    bool RawString(std::string& out);                 // [u32 字节长][原始串]
    bool Text(std::string& out, text::Charset cs);    // [u32 字节长][按字符集解码为 UTF-8]
    bool ZeroTerminatedRaw(std::string& out);         // [原始串...\0]
    bool ZeroTerminatedText(std::string& out, text::Charset cs);
    bool StringArray(std::vector<std::string>& out, text::Charset cs); // Count + N 条 Text

private:
    std::span<const u8> data_;
    std::size_t pos_ = 0;
};

class ByteWriter {
public:
    bytes buffer;

    void Raw(const void* data, std::size_t size);
    void Raw(std::span<const u8> data);
    void Raw(const bytes& data);
    void U8(u8 value);
    void U16(u16 value);
    void U32(u32 value);
    void I32(i32 value);
    void Zeros(std::size_t count);
    void Blob(std::span<const u8> data);
    void Blob(const bytes& data);
    void Count(std::size_t count);                    // MFC CArchive::WriteCount
    void RawString(std::string_view raw);
    void Text(std::string_view utf8, text::Charset cs);
    void ZeroTerminatedRaw(std::string_view raw);
    void ZeroTerminatedText(std::string_view utf8, text::Charset cs);
    void StringArray(const std::vector<std::string>& items, text::Charset cs);
};

// 紧凑记录表帧：[u32 id * N][u32 offset * N][{u32 长度, 记录体} * N]
// 窗口组件表、资源常量表及变量/成员/参数表共用此格式。
struct RecordEntry {
    u32 id = 0;
    bytes body;
};

[[nodiscard]] std::expected<std::vector<RecordEntry>, Diagnostic> ReadRecordTable(
    std::span<const u8> block, u32 count, std::string_view what,
    bool* normalizedInclusiveLengths = nullptr);

[[nodiscard]] bytes WriteRecordTable(const std::vector<RecordEntry>& entries);

// 指针集合帧头：[u32 8*N][u32 id * N][u32 pointerSlot * N]
struct PointerFrameEntry {
    u32 id = 0;
    u32 pointerSlot = 0;
};

[[nodiscard]] std::expected<std::vector<PointerFrameEntry>, Diagnostic> ReadPointerFrame(
    ByteReader& reader, std::string_view what);

void WritePointerFrame(ByteWriter& writer, const std::vector<PointerFrameEntry>& entries);

} // namespace eobjparse
