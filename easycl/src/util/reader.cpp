#include "easyc/util/reader.hpp"

#include <cstring>

namespace easyc {

namespace {

bool InBounds(edk::bytes::view view, std::size_t at, std::size_t count) {
    return at <= view.size() && count <= view.size() - at;
}

}  // namespace

u16 ReadU16At(edk::bytes::view view, std::size_t at) {
    if (!InBounds(view, at, 2))
        return 0;
    return static_cast<u16>(view[at] | (view[at + 1] << 8));
}

u32 ReadU32At(edk::bytes::view view, std::size_t at) {
    if (!InBounds(view, at, 4))
        return 0;
    return static_cast<u32>(view[at]) | (static_cast<u32>(view[at + 1]) << 8) |
           (static_cast<u32>(view[at + 2]) << 16) | (static_cast<u32>(view[at + 3]) << 24);
}

u64 ReadU64At(edk::bytes::view view, std::size_t at) {
    if (!InBounds(view, at, 8))
        return 0;
    u64 value = 0;
    for (int i = 7; i >= 0; --i)
        value = (value << 8) | view[at + static_cast<std::size_t>(i)];
    return value;
}

double ReadF64At(edk::bytes::view view, std::size_t at) {
    if (!InBounds(view, at, 8))
        return 0.0;
    double value = 0.0;
    std::memcpy(&value, view.data() + at, 8);
    return value;
}

bool ByteReader::Seek(std::size_t position) {
    if (position > view_.size())
        return false;
    position_ = position;
    return true;
}

bool ByteReader::Skip(std::size_t count) {
    if (!InBounds(view_, position_, count))
        return false;
    position_ += count;
    return true;
}

bool ByteReader::U8(u8& value) {
    if (!InBounds(view_, position_, 1))
        return false;
    value = view_[position_++];
    return true;
}

bool ByteReader::U16(u16& value) {
    if (!InBounds(view_, position_, 2))
        return false;
    value = ReadU16At(view_, position_);
    position_ += 2;
    return true;
}

bool ByteReader::U32(u32& value) {
    if (!InBounds(view_, position_, 4))
        return false;
    value = ReadU32At(view_, position_);
    position_ += 4;
    return true;
}

bool ByteReader::U64(u64& value) {
    if (!InBounds(view_, position_, 8))
        return false;
    value = ReadU64At(view_, position_);
    position_ += 8;
    return true;
}

bool ByteReader::F64(double& value) {
    if (!InBounds(view_, position_, 8))
        return false;
    value = ReadF64At(view_, position_);
    position_ += 8;
    return true;
}

bool ByteReader::Bytes(u8* out, std::size_t count) {
    if (!InBounds(view_, position_, count))
        return false;
    if (count != 0)
        std::memcpy(out, view_.data() + position_, count);
    position_ += count;
    return true;
}

bool ByteReader::Bytes(edk::bytes& out, std::size_t count) {
    if (!InBounds(view_, position_, count))
        return false;
    out.resize(count);
    if (count != 0)
        std::memcpy(out.mutable_data(), view_.data() + position_, count);
    position_ += count;
    return true;
}

bool ByteReader::Count(u32& value) {
    u16 low = 0;
    if (!U16(low))
        return false;
    if (low != 0xFFFF) {
        value = low;
        return true;
    }
    return U32(value);
}

bool ByteReader::RawZeroTerminated(std::string& raw) {
    std::size_t end = position_;
    while (end < view_.size() && view_[end] != 0)
        ++end;
    if (end >= view_.size())
        return false;
    raw.assign(reinterpret_cast<const char*>(view_.data() + position_), end - position_);
    position_ = end + 1;
    return true;
}

bool ByteReader::ZeroTerminatedText(std::string& out, text::Charset charset) {
    std::string raw;
    if (!RawZeroTerminated(raw))
        return false;
    out = text::DecodeToUtf8(raw, charset);
    return true;
}
bool ByteReader::RawText(std::string& raw) {
    u32 length = 0;
    if (!U32(length) || !InBounds(view_, position_, length))
        return false;
    raw.assign(reinterpret_cast<const char*>(view_.data() + position_), length);
    position_ += length;
    return true;
}

bool ByteReader::Text(std::string& out, text::Charset charset) {
    std::string raw;
    if (!RawText(raw))
        return false;
    out = text::DecodeToUtf8(raw, charset);
    return true;
}

bool ByteReader::Blob(edk::bytes& out) {
    u32 length = 0;
    if (!U32(length) || !InBounds(view_, position_, length))
        return false;
    out = edk::bytes(view_.data() + position_, length);
    position_ += length;
    return true;
}

}  // namespace easyc
