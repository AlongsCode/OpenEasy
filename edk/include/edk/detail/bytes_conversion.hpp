#pragma once

// 字节集编解码、端序翻转、子串查找与文件读写辅助。

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace edk {

namespace _conversion {

template <typename T>
[[nodiscard]] inline T swap_endian(T val) {
    static_assert(std::is_arithmetic_v<T>, "T must be an arithmetic type");
    T ret;
    uint8_t* src = reinterpret_cast<uint8_t*>(&val);
    uint8_t* dst = reinterpret_cast<uint8_t*>(&ret);
    for (size_t i = 0; i < sizeof(T); ++i) {
        dst[i] = src[sizeof(T) - 1 - i];
    }
    return ret;
}

template<typename CharType = char>
[[nodiscard]] inline std::basic_string<CharType> to_decimal(const uint8_t* data, size_t size) {
    if (size == 0) return {};
    std::basic_string<CharType> result;
    result.reserve(size * 4 + 3);
    result.push_back('{');
    for (size_t i = 0; i < size; ++i) {
        uint8_t byte = data[i];
        if (byte >= 100) {
            result.push_back(static_cast<CharType>('0' + byte / 100));
            result.push_back(static_cast<CharType>('0' + (byte % 100) / 10));
        }
        else if (byte >= 10) {
            result.push_back(static_cast<CharType>('0' + byte / 10));
        }
        result.push_back(static_cast<CharType>('0' + byte % 10));
        if (i != size - 1) result.push_back(',');
    }
    result.push_back('}');
    return result;
}

template<typename CharType = char>
[[nodiscard]] inline std::basic_string<CharType> to_hex(const uint8_t* data, size_t size, bool use_lowercase = true) {
    if (size == 0) return {};
    static constexpr CharType hex_digits_upper[16] = {
        '0','1','2','3','4','5','6','7','8','9','A','B','C','D','E','F'
    };
    static constexpr CharType hex_digits_lower[16] = {
        '0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'
    };
    const auto* digits = use_lowercase ? hex_digits_lower : hex_digits_upper;
    std::basic_string<CharType> result(size * 2, CharType{});
    for (size_t i = 0; i < size; ++i) {
        uint8_t byte = data[i];
        result[i * 2] = digits[byte >> 4];
        result[i * 2 + 1] = digits[byte & 0x0F];
    }
    return result;
}

template<typename CharType = char>
[[nodiscard]] inline std::basic_string<CharType> to_base64(
    const uint8_t* data, size_t size,
    const std::basic_string<CharType>& alphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") {
    if (alphabet.size() != 64) {
        throw std::invalid_argument("Base64 alphabet must be exactly 64 characters");
    }
    if (size == 0) return {};
    std::basic_string<CharType> result;
    result.reserve((size + 2) / 3 * 4);
    for (size_t i = 0; i < size; i += 3) {
        uint32_t triple = 0;
        size_t bytes_in_triple = (std::min)(size - i, size_t(3));
        for (size_t j = 0; j < bytes_in_triple; ++j) {
            triple |= static_cast<uint32_t>(data[i + j]) << (16 - j * 8);
        }
        for (size_t j = 0; j < 4; ++j) {
            if (j * 6 < bytes_in_triple * 8) {
                uint8_t index = (triple >> (18 - j * 6)) & 0x3F;
                result.push_back(alphabet[index]);
            }
            else {
                result.push_back('=');
            }
        }
    }
    return result;
}

template<typename CharType = char>
[[nodiscard]] inline std::basic_string<CharType> to_string(const uint8_t* data, size_t size) {
    if (size == 0) return {};
    return std::basic_string<CharType>(
        reinterpret_cast<const CharType*>(data),
        size / sizeof(CharType));
}

} // namespace _conversion

namespace detail::bytes_algo {

[[nodiscard]] inline std::optional<size_t> find(
    const uint8_t* haystack, size_t haystack_length,
    const uint8_t* needle, size_t needle_length,
    size_t start_offset = 0) {
    if (haystack == nullptr || haystack_length == 0 || needle == nullptr || needle_length == 0)
        return std::nullopt;
    if (needle_length > haystack_length) return std::nullopt;
    if (start_offset > haystack_length) return std::nullopt;
    if (haystack_length - start_offset < needle_length) return std::nullopt; // 避免溢出
    const size_t search_length = haystack_length - start_offset;
    const auto* search_start = haystack + start_offset;
    auto match_iterator = std::search(search_start, search_start + search_length,
        needle, needle + needle_length);
    if (match_iterator != search_start + search_length) {
        return match_iterator - haystack;
    }
    return std::nullopt;
}

[[nodiscard]] inline std::optional<size_t> reverse_find(
    const uint8_t* source_data, size_t source_length,
    const uint8_t* target_pattern, size_t pattern_length,
    size_t max_offset) {
    if (source_data == nullptr || target_pattern == nullptr) return std::nullopt;
    if (max_offset <= source_length) source_length = max_offset;
    if (source_length == 0 || pattern_length == 0 || pattern_length > source_length) return std::nullopt;
    size_t offset = source_length - pattern_length;
    if (pattern_length == 1) {
        for (size_t i = offset; ; --i) {
            if (source_data[i] == *target_pattern) return i;
            if (i == 0) break;
        }
        return std::nullopt;
    }
    size_t skip_table[256];
    for (size_t i = 0; i < 256; i++) skip_table[i] = pattern_length;
    for (size_t i = pattern_length; i > 0; i--) skip_table[target_pattern[i - 1]] = i;
    size_t pos = offset;
    for (;;) {
        if (std::memcmp(source_data + pos, target_pattern, pattern_length) == 0) {
            return pos;
        }
        if (pos == 0) break;
        const size_t step = skip_table[source_data[pos - 1]];
        if (pos < step) break;
        pos -= step;
    }
    return std::nullopt;
}

[[nodiscard]] inline std::optional<size_t> reverse_find(
    const uint8_t* source_data, size_t source_length,
    const uint8_t* target_pattern, size_t pattern_length) {
    return reverse_find(source_data, source_length, target_pattern, pattern_length, source_length);
}

// Base64 解码核心（调用方已完成字符校验）：解码到首个 '='；remove_padding=false 时沿用原公式
// (n*3/4 - 尾填充数)，分配取与实际解码长度的较大值以防畸形填充越界。
template<typename BytesT, typename CharType, typename Table>
[[nodiscard]] inline BytesT decode_base64_payload(
    const std::basic_string<CharType>& s,
    const Table& decode_table,
    bool remove_padding) {
    const size_t input_length = s.size();
    size_t padding_count = 0;
    if (input_length >= 2 && s[input_length - 1] == '=') {
        padding_count++;
        if (s[input_length - 2] == '=') padding_count++;
    }
    const size_t formula_length = (input_length / 4) * 3 + ((input_length % 4) * 3) / 4;
    const size_t legacy_length = formula_length > padding_count ? formula_length - padding_count : 0;
    size_t data_chars = 0;
    while (data_chars < input_length && s[data_chars] != '=') ++data_chars;
    const size_t decoded_length = (data_chars / 4) * 3 + ((data_chars % 4) * 6) / 8;
    const size_t output_length = (std::max)(legacy_length, decoded_length);

    BytesT result(output_length);
    uint8_t* output_data = output_length ? result.mutable_data() : nullptr;
    size_t output_index = 0;
    uint32_t buffer = 0;
    int bits_collected = 0;
    for (size_t i = 0; i < data_chars; ++i) {
        uint8_t value = decode_table[static_cast<unsigned char>(s[i])];
        buffer = (buffer << 6) | value;
        bits_collected += 6;
        if (bits_collected >= 8) {
            bits_collected -= 8;
            if (output_index < output_length) {
                output_data[output_index++] = static_cast<uint8_t>((buffer >> bits_collected) & 0xFF);
            }
        }
    }
    if (remove_padding) result.resize(output_index);
    return result;
}

template<typename BytesT, typename CharType>
[[nodiscard]] inline std::expected<BytesT, std::string> decode_base64_with_alphabet(
    const std::basic_string<CharType>& base64_string,
    bool remove_padding,
    const std::basic_string<CharType>& alphabet) {
    if (base64_string.empty()) return BytesT{};
    // 先按原始码元判断（宽字符不能先截断成 unsigned char 再判断）
    auto is_byte_char = [](CharType ch) -> bool {
        using UT = std::make_unsigned_t<CharType>;
        return static_cast<UT>(ch) <= 255;
    };
    if (alphabet.size() != 64) {
        return std::unexpected("Base64 alphabet must be exactly 64 characters");
    }
    uint8_t decode_table[256] = { 0 };
    bool table_filled[256] = { false };
    for (size_t i = 0; i < alphabet.size(); ++i) {
        if (!is_byte_char(alphabet[i])) {
            return std::unexpected("Base64 alphabet contains non-ASCII character");
        }
        unsigned char ch = static_cast<unsigned char>(alphabet[i]);
        decode_table[ch] = static_cast<uint8_t>(i);
        table_filled[ch] = true;
    }
    for (CharType ch : base64_string) {
        if (!is_byte_char(ch)) {
            return std::unexpected("Base64 string contains invalid character");
        }
        unsigned char uc = static_cast<unsigned char>(ch);
        if (uc == '=') continue;
        if (!table_filled[uc]) {
            return std::unexpected("Base64 string contains invalid character");
        }
    }
    return decode_base64_payload<BytesT>(base64_string, decode_table, remove_padding);
}

template<typename BytesT, typename CharType>
[[nodiscard]] inline std::expected<BytesT, std::string> decode_base64_default(
    const std::basic_string<CharType>& base64_string,
    bool remove_padding) {
    if (base64_string.empty()) return BytesT{};
    constexpr uint8_t decode_table[] = { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,62,0,0,0,63,52,53,54,55,56,57,58,59,60,61,0,0,0,0,0,0,0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,0,0,0,0,0,0,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };
    constexpr bool table_filled[256] =   { 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0 };

    // 检查非法字符（宽字符先按原始码元判断，避免高位被截断后误判）
    for (CharType ch : base64_string) {
        using UT = std::make_unsigned_t<CharType>;
        if (static_cast<UT>(ch) > 255) {
            return std::unexpected("Base64 string contains invalid character");
        }
        unsigned char uc = static_cast<unsigned char>(ch);
        if (uc == '=') continue;
        if (!table_filled[uc]) {
            return std::unexpected("Base64 string contains invalid character");
        }
    }
    return decode_base64_payload<BytesT>(base64_string, decode_table, remove_padding);
}

template<typename BytesT, typename CharType>
[[nodiscard]] inline std::expected<BytesT, std::string> decode_hex(
    const std::basic_string<CharType>& hex_string) {
    if (hex_string.empty()) return BytesT{};
    uint8_t hex_map[256] = { 0 };
    bool is_hex[256] = { false };
    for (int i = 0; i < 10; ++i) { hex_map['0' + i] = static_cast<uint8_t>(i); is_hex['0' + i] = true; }
    for (int i = 0; i < 6; ++i) {
        hex_map['A' + i] = static_cast<uint8_t>(10 + i); is_hex['A' + i] = true;
        hex_map['a' + i] = static_cast<uint8_t>(10 + i); is_hex['a' + i] = true;
    }
    size_t valid_count = 0;
    for (CharType ch : hex_string) {
        using UT = std::make_unsigned_t<CharType>;
        if (static_cast<UT>(ch) > 127) {
            return std::unexpected("Hex string contains invalid character");
        }
        unsigned char uc = static_cast<unsigned char>(ch);
        if (!is_hex[uc]) {
            return std::unexpected("Hex string contains invalid character");
        }
        valid_count++;
    }
    if (valid_count % 2 != 0) {
        return std::unexpected("Hex string length must be even");
    }
    BytesT result(valid_count / 2);
    uint8_t* output_data = result.mutable_data();
    size_t output_index = 0;
    uint8_t high_nibble = 0;
    bool has_high_nibble = false;
    for (CharType ch : hex_string) {
        unsigned char uc = static_cast<unsigned char>(ch);
        uint8_t value = hex_map[uc];
        if (!has_high_nibble) {
            high_nibble = value << 4;
            has_high_nibble = true;
        }
        else {
            output_data[output_index++] = high_nibble | value;
            has_high_nibble = false;
        }
    }
    return result;
}

template<typename CharType>
inline bool write_file(const std::basic_string<CharType>& filename, const uint8_t* data, size_t size) {
    std::ofstream file(std::filesystem::path(filename), std::ios::binary);
    if (!file) return false;
    if (size > 0) {
        file.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    return file.good();
}

template<typename BytesT, typename CharType>
[[nodiscard]] inline std::expected<BytesT, std::string> read_file_all(
    const std::basic_string<CharType>& filename) {
    std::ifstream file(std::filesystem::path(filename), std::ios::binary | std::ios::ate);
    if (!file) {
        return std::unexpected("cannot open file");
    }
    std::streamsize file_size = file.tellg();
    if (file_size < 0) {
        return std::unexpected("failed to get file size");
    }
    file.seekg(0, std::ios::beg);
    BytesT result(static_cast<size_t>(file_size));
    if (file_size > 0) {
        file.read(reinterpret_cast<char*>(result.mutable_data()), file_size);
        if (!file) {
            return std::unexpected("failed to read file content");
        }
    }
    return result;
}

template<typename BytesT>
[[nodiscard]] inline std::expected<BytesT, std::string> read_file_range(
    const std::string& filename, size_t offset, size_t max_size, size_t npos) {
    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file) {
        return std::unexpected("cannot open file");
    }
    std::streamsize file_size = file.tellg();
    if (file_size < 0) {
        return std::unexpected("failed to get file size");
    }
    if (offset >= static_cast<size_t>(file_size)) {
        return BytesT{};
    }
    size_t to_read = (max_size == npos) ? static_cast<size_t>(file_size) - offset
        : (std::min)(max_size, static_cast<size_t>(file_size) - offset);
    BytesT result(to_read);
    if (to_read > 0) {
        file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
        if (!file) {
            return std::unexpected("failed to seek file offset");
        }
        file.read(reinterpret_cast<char*>(result.mutable_data()), to_read);
        if (!file) {
            return std::unexpected("failed to read file content");
        }
    }
    return result;
}

} // namespace detail::bytes_algo

} // namespace edk
