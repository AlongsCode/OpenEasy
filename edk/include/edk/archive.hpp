#pragma once

#include "detail/byte_types.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <concepts>
#include <cstring>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace edk {

class archive_error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

namespace archive_detail {

// 固定宽度算术字段。跨平台文件请用 int32_t 等明确宽度的类型声明字段。
template<class T>
concept scalar = std::same_as<T, bool> || std::same_as<T, char> || std::same_as<T, char16_t> ||
    std::same_as<T, std::int8_t>  || std::same_as<T, std::uint8_t>  ||
    std::same_as<T, std::int16_t> || std::same_as<T, std::uint16_t> ||
    std::same_as<T, std::int32_t> || std::same_as<T, std::uint32_t> ||
    std::same_as<T, std::int64_t> || std::same_as<T, std::uint64_t> ||
    std::same_as<T, float> || std::same_as<T, double>;

static_assert(sizeof(float) == 4 && sizeof(double) == 8 &&
              std::numeric_limits<float>::is_iec559 && std::numeric_limits<double>::is_iec559);
static_assert(std::endian::native == std::endian::little || std::endian::native == std::endian::big);

template<std::size_t N>
void swap_if_big(std::array<std::uint8_t, N>& data) noexcept {
    if constexpr (std::endian::native == std::endian::big)
        std::reverse(data.begin(), data.end());
}

template<scalar T>
auto encode(T value) noexcept {
    if constexpr (std::same_as<T, bool>) {
        return std::array<std::uint8_t, 1>{static_cast<std::uint8_t>(value)};
    } else {
        auto data = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
        swap_if_big(data);
        return data;
    }
}

inline constexpr std::uint8_t byte_marker = 0xff;
inline constexpr std::uint16_t wide_string_marker = 0xfffe;
inline constexpr std::uint16_t word_marker = 0xffff;
inline constexpr std::uint32_t extended_string_marker = 0xffffffffu;

// CStringA 最长使用 BYTE + WORD + DWORD 三段长度；WriteCount 只用后两段。
struct length_prefix {
    std::array<std::uint8_t, 7> data{};
    std::size_t used = 0;

    template<std::unsigned_integral T>
    void put(T value) noexcept {
        const auto field = encode(value);
        std::memcpy(data.data() + used, field.data(), field.size());
        used += field.size();
    }

    bytes_view view() const noexcept { return {data.data(), used}; }
};

} // namespace archive_detail

// 直接追加到调用者的字节集；每个字段在一次扩容后完整写入。
class archive_writer {
public:
    explicit archive_writer(bytes& output) noexcept : output_(output) {}

    template<archive_detail::scalar T>
    archive_writer& operator<<(T value) {
        append(archive_detail::encode(value), {});
        return *this;
    }

    // CFreqMem：小端有符号 32 位长度，随后是原始内容。
    archive_writer& operator<<(bytes_view value) {
        if (value.size() > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()))
            throw std::length_error("CFreqMem length exceeds INT32_MAX");
        append(archive_detail::encode(static_cast<std::int32_t>(value.size())), value);
        return *this;
    }

    archive_writer& operator<<(const bytes& value) {
        return *this << bytes_view{value.data(), value.size()};
    }

    // CStringA 格式，按原字节保存文本（包括内嵌的零）。
    archive_writer& operator<<(std::string_view text) {
        using namespace archive_detail;
        if (text.size() >= extended_string_marker)
            throw std::length_error("CStringA length exceeds the supported 32-bit format");
        length_prefix prefix;
        if (text.size() < byte_marker) {
            prefix.put(static_cast<std::uint8_t>(text.size()));
        } else {
            prefix.put(byte_marker);
            if (text.size() < wide_string_marker) {
                prefix.put(static_cast<std::uint16_t>(text.size()));
            } else {
                prefix.put(word_marker);
                prefix.put(static_cast<std::uint32_t>(text.size()));
            }
        }
        append(prefix.view(), {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
        return *this;
    }

    void write_raw(bytes_view data) { append({}, data); }

    // VC6 的 32 位 WriteCount 格式，与进程位宽无关。
    void write_count(std::uint32_t count) {
        archive_detail::length_prefix prefix;
        if (count < archive_detail::word_marker) {
            prefix.put(static_cast<std::uint16_t>(count));
        } else {
            prefix.put(archive_detail::word_marker);
            prefix.put(count);
        }
        append(prefix.view(), {});
    }

private:
    void append(bytes_view prefix, bytes_view payload) {
        const auto start = output_.size();
        const auto room = output_.max_size() - start;
        if (prefix.size() > room || payload.size() > room - prefix.size())
            throw std::length_error("archive exceeds byte container capacity");
        const auto end = start + prefix.size() + payload.size();
        if (start == end) return;

        // 输入允许是输出的一部分，扩容前记录它在旧缓冲区中的位置。
        const auto* base = output_.data();
        const std::less<const std::uint8_t*> less;
        const bool aliases = start && !payload.empty() && !less(payload.data(), base) &&
                             less(payload.data(), base + start);
        const auto offset = aliases ? static_cast<std::size_t>(payload.data() - base) : 0;
        const auto capacity = output_.capacity();
        if (end > capacity) {
            const auto growth = (std::min)(capacity / 2, output_.max_size() - capacity);
            output_.reserve((std::max)(end, capacity + growth));
        }
        output_.resize(end);
        auto* data = &output_[0];
        if (!prefix.empty()) std::memcpy(data + start, prefix.data(), prefix.size());
        if (!payload.empty())
            std::memcpy(data + start + prefix.size(), aliases ? data + offset : payload.data(), payload.size());
    }

    bytes& output_;
};

// 借用输入；读取期间保持其存储有效。单个字段读取失败时，游标和目标值均保持原状。
class archive_reader {
public:
    explicit archive_reader(bytes_view input) noexcept : input_(input) {}
    explicit archive_reader(const bytes& input) noexcept : input_(input.data(), input.size()) {}
    archive_reader(const bytes&&) = delete;

    [[nodiscard]] std::size_t remaining() const noexcept { return input_.size(); }

    [[nodiscard]] bytes_view read_raw(std::size_t size) {
        if (size > remaining()) throw archive_error("unexpected end of archive");
        const auto data = input_.first(size);
        input_ = input_.subspan(size);
        return data;
    }

    template<archive_detail::scalar T>
    archive_reader& operator>>(T& value) {
        if constexpr (std::same_as<T, bool>) {
            value = read_raw(1).front() != 0;
        } else {
            std::array<std::uint8_t, sizeof(T)> field;
            const auto data = read_raw(field.size());
            std::memcpy(field.data(), data.data(), field.size());
            archive_detail::swap_if_big(field);
            value = std::bit_cast<T>(field);
        }
        return *this;
    }

    archive_reader& operator>>(bytes& value) {
        auto next = *this;
        const auto size = next.number<std::int32_t>();
        if (size < 0) throw archive_error("negative CFreqMem length");
        const auto data = next.read_raw(static_cast<std::size_t>(size));
        if (data.size() > value.max_size()) throw std::length_error("CFreqMem exceeds byte container capacity");
        bytes result;
        if (!data.empty()) result = bytes(data.data(), data.data() + data.size());
        value = std::move(result);
        *this = next;
        return *this;
    }

    archive_reader& operator>>(std::string& value) {
        auto next = *this;
        const auto data = next.read_raw(next.string_length());
        std::string result;
        if (!data.empty()) result.assign(reinterpret_cast<const char*>(data.data()), data.size());
        value = std::move(result);
        *this = next;
        return *this;
    }

    [[nodiscard]] std::uint32_t read_count() {
        auto next = *this;
        std::uint32_t count = next.number<std::uint16_t>();
        if (count == archive_detail::word_marker) count = next.number<std::uint32_t>();
        *this = next;
        return count;
    }

private:
    template<class T>
    T number() {
        T value;
        *this >> value;
        return value;
    }

    std::uint32_t string_length() {
        using namespace archive_detail;
        const auto short_length = number<std::uint8_t>();
        if (short_length != byte_marker) return short_length;
        const auto length = number<std::uint16_t>();
        if (length == wide_string_marker) throw archive_error("expected CStringA, found Unicode string");
        if (length != word_marker) return length;
        const auto long_length = number<std::uint32_t>();
        if (long_length == extended_string_marker) throw archive_error("unsupported 64-bit CString length");
        return long_length;
    }

    bytes_view input_;
};

} // namespace edk
