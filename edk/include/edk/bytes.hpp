#pragma once
#ifndef EDK_BYTES_HPP
#define EDK_BYTES_HPP

#include "utils.hpp"
#include "detail/bytes_conversion.hpp"
#include "detail/bytes_storage.hpp"

#include <expected>
#include <optional>
#include <string>
#include <atomic>
#include <bit>
#include <stdexcept>
#include <vector>
#include <limits>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <random>
#include <algorithm>
#include <cstring>
#include <type_traits>
#include <span>

namespace edk {

class bytes {
public:
    // The two high capacity bits encode the storage category.
    static constexpr size_t max_size() noexcept {
        return (std::numeric_limits<size_t>::max)() >> 2;
    }

    class view {
        const uint8_t* _ptr{nullptr};
        size_t _len{0};
    public:
        view() = default;
        view(const bytes& m) : _ptr(m.data()), _len(m.size()) {}
        view(const uint8_t* p, size_t l) : _ptr(p), _len(l) {}
        view(std::span<const uint8_t> sp) noexcept : _ptr(sp.data()), _len(sp.size()) {}
        operator std::span<const uint8_t>() const noexcept { return { _ptr, _len }; }

        [[nodiscard]] const uint8_t* data() const { return _ptr; }
        [[nodiscard]] size_t size() const { return _len; }
        [[nodiscard]] bool empty() const { return _len == 0; }

        [[nodiscard]] std::optional<size_t> find(const bytes& pattern, size_t start_offset = 0) const {
            return detail::bytes_algo::find(_ptr, _len, pattern.data(), pattern.size(), start_offset);
        }

        [[nodiscard]] std::optional<size_t> rfind(const bytes& pattern, size_t start_offset = bytes::maxbytes_count) const {
            return detail::bytes_algo::reverse_find(_ptr, _len, pattern.data(), pattern.size(), start_offset);
        }

        [[nodiscard]] view left(size_t n) const {
            return view(_ptr, (std::min)(n, _len));
        }

        [[nodiscard]] view mid(size_t pos, size_t n = bytes::maxbytes_count) const {
            if (pos >= _len) return { nullptr, 0 };
            return view(_ptr + pos, (std::min)(n, _len - pos));
        }

        [[nodiscard]] view right(size_t n) const {
            if (n >= _len) return view(_ptr, _len);
            return view(_ptr + (_len - n), n);
        }

        [[nodiscard]] bytes to_bytes() const {
            return bytes(_ptr, _len);
        }

        template<typename CharType = char>
        [[nodiscard]] std::basic_string<CharType> decimal() const {
            return _conversion::to_decimal<CharType>(_ptr, _len);
        }

        template<typename CharType = char>
        [[nodiscard]] std::basic_string<CharType> hex(bool use_lowercase = true) const {
            return _conversion::to_hex<CharType>(_ptr, _len, use_lowercase);
        }

        template<typename CharType = char>
        [[nodiscard]] std::basic_string<CharType> base64(
            const std::basic_string<CharType>& alphabet =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") const {
            return _conversion::to_base64<CharType>(_ptr, _len, alphabet);
        }

        template<typename CharType = char>
        [[nodiscard]] std::basic_string<CharType> to_string() const {
            return _conversion::to_string<CharType>(_ptr, _len);
        }

        [[nodiscard]] std::expected<uint8_t, std::string> at(size_t position) const {
            if (position >= _len) {
                return std::unexpected("view index out of range");
            }
            return _ptr[position];
        }

        auto operator[](size_t position) const {
            return _ptr[position];
        }

        auto front() const noexcept { return _ptr[0]; }
        auto back() const noexcept { return _ptr[_len - 1]; }
    };

    using byte_type = uint8_t;   // 唯一的类型别名，可改为 std::byte
    using value_type = byte_type; // 通用迭代器需要
    static constexpr bool kIsLittleEndian = (std::endian::native == std::endian::little);

    // 数值类内存布局
    enum class Endianness {
        BigEndian,
        LittleEndian,
        Native = static_cast<int>(std::endian::native == std::endian::little ? 1 : 0)
    };

    bytes() noexcept = default;
    bytes(const bytes& source) = default;
    bytes(bytes&& source) noexcept = default;
    ~bytes() noexcept = default;

    explicit bytes(std::span<const byte_type> sp) : bytes(sp.data(), sp.size()) {}

    bytes(const void* data_pointer, size_t data_size)
        : storage_(reinterpret_cast<const byte_type*>(data_pointer), data_size) {}

    bytes(const byte_type* begin_iterator, const byte_type* end_iterator)
        : bytes(begin_iterator, static_cast<size_t>(end_iterator - begin_iterator)) {}

    bytes(size_t repeat_count, byte_type fill_byte = 0) {
        if (repeat_count == 0) return;
        auto new_data_ptr = storage_.expand_without_initialization(repeat_count);
        std::memset(new_data_ptr, fill_byte, repeat_count);
    }

    bytes(size_t repeat_count, const bytes& pattern) {
        if (repeat_count == 0 || pattern.empty()) return;
        auto new_data_ptr = storage_.expand_without_initialization(repeat_count * pattern.size());
        for (size_t i = 0; i < repeat_count; ++i) {
            std::memcpy(new_data_ptr, pattern.data(), pattern.size());
            new_data_ptr += pattern.size();
        }
    }

    bytes(std::initializer_list<byte_type> initializer_list) {
        reserve(initializer_list.size());
        for (auto value : initializer_list) push_back(static_cast<byte_type>(value));
    }

    bytes& operator=(const bytes& source) {
        if (this != &source) assign(source.data(), source.size());
        return *this;
    }

    bytes& operator=(bytes&& source) noexcept = default;

    bytes& operator=(std::initializer_list<byte_type> initializer_list) {
        return assign(initializer_list.begin(), initializer_list.size());
    }

    byte_type* begin() { return mutable_data(); }
    const byte_type* begin() const noexcept { return data(); }
    const byte_type* cbegin() const noexcept { return begin(); }
    byte_type* end() { return mutable_data() + size(); }
    const byte_type* end() const noexcept { return data() + size(); }
    const byte_type* cend() const noexcept { return end(); }
    std::reverse_iterator<byte_type*> rbegin() { return std::reverse_iterator<byte_type*>(end()); }
    std::reverse_iterator<const byte_type*> rbegin() const noexcept { return std::reverse_iterator<const byte_type*>(end()); }
    std::reverse_iterator<const byte_type*> crbegin() const noexcept { return rbegin(); }
    std::reverse_iterator<byte_type*> rend() { return std::reverse_iterator<byte_type*>(begin()); }
    std::reverse_iterator<const byte_type*> rend() const noexcept { return std::reverse_iterator<const byte_type*>(begin()); }
    std::reverse_iterator<const byte_type*> crend() const noexcept { return rend(); }

    [[nodiscard]] size_t size() const noexcept { return storage_.size(); }
    [[nodiscard]] bool empty() const noexcept { return size() == 0; }
    [[nodiscard]] size_t capacity() const { return storage_.capacity(); }
    void reserve(size_t min_capacity) { storage_.reserve(min_capacity); }

    void resize(size_t new_size, byte_type fill_byte = 0) {
        size_t current_size = size();
        if (new_size <= current_size) {
            storage_.shrink_by(current_size - new_size);
        }
        else {
            auto growth_amount = new_size - current_size;
            auto new_data_ptr = storage_.expand_without_initialization(growth_amount);
            std::memset(new_data_ptr, fill_byte, growth_amount);
        }
    }

    void clear() noexcept { storage_.shrink_by(size()); }
    void swap(bytes& other) noexcept { storage_.swap(other.storage_); }

    [[nodiscard]] byte_type* mutable_data() { return storage_.mutable_data(); }
    [[nodiscard]] const byte_type* data() const noexcept { return storage_.data(); }
    [[nodiscard]] bool is_shared() const noexcept { return storage_.is_shared(); }
    void secure_erase() noexcept { storage_.secure_erase(); }

    [[nodiscard]] std::expected<byte_type, std::string> at(size_t position) const {
        if (position >= size()) {
            return std::unexpected("bytes index out of range");
        }
        return (*this)[position];
    }

    [[nodiscard]] std::expected<byte_type, std::string> at(size_t position) {
        if (position >= size()) {
            return std::unexpected("bytes index out of range");
        }
        return (*this)[position];
    }

    byte_type& front() { return mutable_data()[0]; }
    const byte_type& front() const noexcept { return data()[0]; }
    byte_type& back() { return mutable_data()[size() - 1]; }
    const byte_type& back() const noexcept { return data()[size() - 1]; }

    const byte_type& operator[](size_t position) const { return *(data() + position); }
    byte_type& operator[](size_t position) { return *(mutable_data() + position); }

    bytes& append(const void* data_pointer, size_t data_size) {
        if (data_size == 0) return *this;
        const byte_type* byte_data = reinterpret_cast<const byte_type*>(data_pointer);
        auto old_size = size();
        auto old_data = data();
        auto new_data_ptr = storage_.expand_without_initialization(data_size, true);
        // 处理别名情况（源数据在当前对象内部）
        std::less_equal<const byte_type*> less_equal;
        if (less_equal(old_data, byte_data) && !less_equal(old_data + old_size, byte_data)) {
            byte_data = data() + (byte_data - old_data);
            std::memmove(new_data_ptr, byte_data, data_size);
        }
        else {
            std::memcpy(new_data_ptr, byte_data, data_size);
        }
        return *this;
    }

    bytes& append(const bytes& data_to_append) {
        return append(data_to_append.data(), data_to_append.size());
    }

    bytes& append(bytes&& data_to_append) {
        return append(data_to_append.data(), data_to_append.size());
    }

    bytes& append(std::initializer_list<byte_type> initializer_list) {
        return append(initializer_list.begin(), initializer_list.size());
    }

    template <typename InputIterator>
    bytes& append(InputIterator begin_iterator, InputIterator end_iterator) {
        if constexpr (std::is_pointer_v<InputIterator> &&
                      sizeof(std::remove_pointer_t<InputIterator>) == sizeof(byte_type)) {
            const size_t data_size = static_cast<size_t>(end_iterator - begin_iterator);
            return append(static_cast<const void*>(begin_iterator), data_size);
        }
        else {
            bytes temporary;
            if constexpr (std::forward_iterator<InputIterator>) {
                temporary.reserve(static_cast<size_t>(std::distance(begin_iterator, end_iterator)));
            }
            for (auto it = begin_iterator; it != end_iterator; ++it) {
                temporary.push_back(static_cast<byte_type>(*it));
            }
            return append(temporary.data(), temporary.size());
        }
    }

    void push_back(byte_type byte_value) {
        *storage_.expand_without_initialization(1, true) = byte_value;
    }

    bytes& assign(const void* source_data, size_t data_size) {
        if (data_size == 0) {
            clear();
        }
        else if (size() >= data_size) {
            std::memmove(mutable_data(), source_data, data_size);
            storage_.shrink_by(size() - data_size);
        }
        else {
            clear();
            std::memcpy(storage_.expand_without_initialization(data_size), source_data, data_size);
        }
        return *this;
    }

    bytes& assign(bytes&& data_to_assign) { return *this = std::move(data_to_assign); }
    bytes& assign(std::initializer_list<byte_type> initializer_list) {
        return assign(initializer_list.begin(), initializer_list.size());
    }

    bytes& insert(size_t position, const void* data_pointer, size_t data_size) {
        if (data_size == 0) return *this;
        if (position >= size()) return append(data_pointer, data_size);

        const byte_type* old_data = data();
        const size_t old_size = size();
        const byte_type* src = reinterpret_cast<const byte_type*>(data_pointer);

        std::less_equal<const byte_type*> less_equal;
        const bool is_alias = less_equal(old_data, src) && !less_equal(old_data + old_size, src);
        if (is_alias) {
            bytes copy(src, data_size);
            return insert(position, copy.data(), copy.size());
        }

        storage_.expand_without_initialization(data_size, true);
        byte_type* buf = mutable_data();
        std::memmove(buf + position + data_size, buf + position, old_size - position);
        std::memcpy(buf + position, src, data_size);
        return *this;
    }

    bytes& insert(size_t position, const bytes& data_to_insert) {
        return insert(position, data_to_insert.data(), data_to_insert.size());
    }

    bytes& insert(size_t position, bytes&& data_to_insert) {
        return insert(position, data_to_insert.data(), data_to_insert.size());
    }

    bytes& insert(size_t position, std::initializer_list<byte_type> initializer_list) {
        return insert(position, initializer_list.begin(), initializer_list.size());
    }

    template <typename ForwardIterator>
    bytes& insert(const byte_type* iterator_position, ForwardIterator begin_iterator, ForwardIterator end_iterator) {
        const size_t position = static_cast<size_t>(iterator_position - cbegin());
        if constexpr (std::is_pointer_v<ForwardIterator> &&
                      sizeof(std::remove_pointer_t<ForwardIterator>) == sizeof(byte_type)) {
            const size_t data_size = static_cast<size_t>(end_iterator - begin_iterator);
            return insert(position, static_cast<const void*>(begin_iterator), data_size);
        }
        else {
            bytes temporary;
            if constexpr (std::forward_iterator<ForwardIterator>) {
                temporary.reserve(static_cast<size_t>(std::distance(begin_iterator, end_iterator)));
            }
            for (auto it = begin_iterator; it != end_iterator; ++it) {
                temporary.push_back(static_cast<byte_type>(*it));
            }
            return insert(position, temporary.data(), temporary.size());
        }
    }

    bytes& replace(size_t start_position, size_t replace_length,
        const void* new_data_pointer, size_t new_data_size) {
        if (empty()) {
            return *this;
        }
        if (start_position > size()) start_position = size() - 1;
        if (replace_length > size() - start_position) replace_length = size() - start_position;
        size_t new_total_size = size() - replace_length + new_data_size;
        if (start_position == 0) {
            if (new_data_size == 0) {
                bytes temp(begin() + replace_length, new_total_size);
                swap(temp);
            }
            else {
                bytes temp(new_data_pointer, new_data_size);
                temp.append(begin() + replace_length, size() - replace_length);
                swap(temp);
            }
        }
        else {
            bytes temp(begin(), start_position);
            if (new_data_size > 0) temp.append(new_data_pointer, new_data_size);
            if (start_position + new_data_size < new_total_size)
                temp.append(begin() + start_position + replace_length, size() - start_position - replace_length);
            swap(temp);
        }
        return *this;
    }

    bytes& replace(size_t start_position, size_t replace_length, const bytes& replacement_data = {}) {
        return replace(start_position, replace_length, replacement_data.data(), replacement_data.size());
    }

    bytes& replace_sub(const bytes& old_subsequence, const bytes& new_subsequence = {},
        size_t start_index = 0,
        size_t max_replace_count = (std::numeric_limits<size_t>::max)()) {
        if (empty() || old_subsequence.empty()) return *this;
        const auto* source_data = data();
        size_t source_length = size();
        const auto* target_data = old_subsequence.data();
        size_t target_length = old_subsequence.size();
        if (start_index >= source_length || target_length > source_length) return *this;
        const auto* replacement_data = new_subsequence.empty() ? nullptr : new_subsequence.data();
        size_t replacement_length = new_subsequence.size();
        bytes result;
        const auto* first_match = source_data;
        const auto* search_start = source_data + start_index;
        size_t remaining_length = source_length - start_index;
        for (; max_replace_count > 0; --max_replace_count) {
            const auto position = detail::bytes_algo::find(search_start, remaining_length, target_data, target_length);
            if (!position.has_value()) break;
            if (search_start + position.value() > first_match) {
                result.append(first_match, search_start + position.value() - first_match);
            }
            if (replacement_length > 0) {
                result.append(replacement_data, replacement_length);
            }
            search_start += position.value() + target_length;
            first_match = search_start;
            remaining_length -= position.value() + target_length;
        }
        if (source_data + source_length - first_match > 0) {
            result.append(first_match, source_data + source_length - first_match);
        }
        *this = std::move(result);
        return *this;
    }

    template <typename T>
    [[nodiscard]] std::expected<bytes*, std::string> reverse_endianness(size_t start_offset = 0, size_t end_offset = maxbytes_count) {
        static_assert(std::is_arithmetic_v<T>, "T must be arithmetic type");
        if (end_offset == maxbytes_count || end_offset > size()) end_offset = size();
        size_t total_bytes = end_offset - start_offset;
        constexpr size_t type_size = sizeof(T);
        if (total_bytes % type_size != 0) {
            return std::unexpected("range size must be a multiple of type size");
        }
        for (size_t i = start_offset; i < end_offset; i += type_size) {
            std::reverse(begin() + i, begin() + i + type_size);
        }
        return this;
    }

    bytes& reverse() {
        std::reverse(begin(), end());
        return *this;
    }

    [[nodiscard]] std::optional<size_t> find(const bytes& pattern, size_t start_offset = 0) const {
        return detail::bytes_algo::find(data(), size(), pattern.data(), pattern.size(), start_offset);
    }

    [[nodiscard]] std::optional<size_t> rfind(const bytes& pattern, size_t start_offset = (std::numeric_limits<size_t>::max)()) const {
        return detail::bytes_algo::reverse_find(data(), size(), pattern.data(), pattern.size(), start_offset);
    }

    [[nodiscard]] bytes left(size_t count) const {
        if (empty() || count == 0) return {};
        return bytes(data(), (std::min)(count, size()));
    }

    [[nodiscard]] bytes right(size_t count) const {
        if (empty() || count == 0) return {};
        count = (std::min)(count, size());
        return bytes(data() + size() - count, count);
    }

    [[nodiscard]] bytes slice_copy(size_t start_position, size_t count = (std::numeric_limits<size_t>::max)()) const {
        if (empty() || start_position >= size()) return {};
        start_position = (std::min)(start_position, size());
        count = (std::min)(count, size() - start_position);
        return bytes(data() + start_position, count);
    }

    [[nodiscard]] view left_view(size_t n) const {
        return view(data(), (std::min)(n, size()));
    }

    [[nodiscard]] view slice(size_t pos, size_t n = (std::numeric_limits<size_t>::max)()) const {
        if (pos >= size()) return { nullptr, 0 };
        return view(data() + pos, (std::min)(n, size() - pos));
    }

    [[nodiscard]] view right_view(size_t n) const {
        if (n >= size()) return view(data(), size());
        return view(data() + (size() - n), n);
    }

    [[nodiscard]] bytes subbytes(size_t start_position, size_t count = (std::numeric_limits<size_t>::max)()) const {
        return slice_copy(start_position, count);
    }

    [[nodiscard]] std::vector<bytes> split(const bytes& separator = { 0 },
        size_t max_split_count = (std::numeric_limits<size_t>::max)()) const {
        if (empty() || separator.empty() || max_split_count == 0) return {};
        std::vector<bytes> result;
        const byte_type* source_data = data();
        size_t source_length = size();
        size_t separator_length = separator.size();
        const byte_type* current_position = source_data;
        const byte_type* end_position = source_data + source_length;
        for (size_t count = 0; count < max_split_count - 1 && current_position < end_position; ++count) {
            const auto position = detail::bytes_algo::find(current_position, end_position - current_position,
                separator.data(), separator_length, 0);
            if (!position.has_value()) break;
            result.emplace_back(current_position, current_position + position.value());
            current_position += position.value() + separator_length;
        }
        if (current_position < end_position) {
            result.emplace_back(current_position, end_position);
        }
        return result;
    }

    template<typename CharType = char>
    [[nodiscard]] std::basic_string<CharType> decimal() const {
        return _conversion::to_decimal<CharType>(data(), size());
    }

    template<typename CharType = char>
    [[nodiscard]] std::basic_string<CharType> hex(bool use_lowercase = true) const {
        return _conversion::to_hex<CharType>(data(), size(), use_lowercase);
    }

    template<typename CharType = char>
    [[nodiscard]] std::basic_string<CharType> base64(
        const std::basic_string<CharType>& alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") const {
        return _conversion::to_base64<CharType>(data(), size(), alphabet);
    }

    template<typename T>
    [[nodiscard]] T extract_data(size_t offset) const {
        static_assert(std::is_trivially_copyable_v<T>, "T must be trivially copyable");
        T value{};
        if (offset <= size() && sizeof(T) <= size() - offset) {
            std::memcpy(&value, data() + offset, sizeof(T));
        }
        return value;
    }

    template <typename T>
    [[nodiscard]] std::expected<T, std::string> extract_num(size_t offset, Endianness endian = Endianness::Native) const {
        static_assert(std::is_arithmetic_v<T>, "T must be arithmetic type");
        if (offset > size() || sizeof(T) > size() - offset) {
            return std::unexpected("extract_num: read out of range");
        }
        T value;
        std::memcpy(&value, data() + offset, sizeof(T));
        if constexpr (sizeof(T) > 1) {
            if (endian != Endianness::Native) {
                bool native_is_little = (std::endian::native == std::endian::little);
                bool target_is_little = (endian == Endianness::LittleEndian);
                if (native_is_little != target_is_little) {
                    value = _conversion::swap_endian(value);
                }
            }
        }
        return value;
    }

    template<typename CharType = char>
    bool write_to_file(const std::basic_string<CharType>& filename) const {
        return detail::bytes_algo::write_file(filename, data(), size());
    }

    template<typename CharType>
    bool write_to_file(const CharType* filename_cstring) {
        return write_to_file(std::basic_string<CharType>(filename_cstring));
    }

    template<typename CharType = char>
    [[nodiscard]] std::basic_string<CharType> to_string() const {
        return _conversion::to_string<CharType>(data(), size());
    }

    operator std::span<const uint8_t>() const noexcept {
        return { data(), size() };
    }

    bytes& operator+=(const bytes& data_to_append) { return append(data_to_append); }
    bytes& operator+=(bytes&& data_to_append) { return append(std::move(data_to_append)); }
    bytes& operator+=(std::initializer_list<byte_type> initializer_list) {
        return append(initializer_list.begin(), initializer_list.size());
    }

    template<typename CharType = char>
    [[nodiscard]] static std::expected<bytes, std::string> from_base64(
        const std::basic_string<CharType>& base64_string,
        bool remove_padding,
        const std::basic_string<CharType>& alphabet) {
        return detail::bytes_algo::decode_base64_with_alphabet<bytes>(base64_string, remove_padding, alphabet);
    }

    template<typename CharType = char>
    [[nodiscard]] static std::expected<bytes, std::string> from_base64(
        const std::basic_string<CharType>& base64_string,
        bool remove_padding = true) {
        return detail::bytes_algo::decode_base64_default<bytes>(base64_string, remove_padding);
    }

    template<typename CharType = char>
    [[nodiscard]] static std::expected<bytes, std::string> from_base64(
        const CharType* base64_cstring,
        bool remove_padding = true,
        const CharType* alphabet_cstring = nullptr) {
        if (base64_cstring == nullptr) return bytes{};
        if (alphabet_cstring == nullptr) {
            return from_base64(std::basic_string<CharType>(base64_cstring), remove_padding);
        }
        return from_base64(std::basic_string<CharType>(base64_cstring),
            remove_padding, std::basic_string<CharType>(alphabet_cstring));
    }

    template<typename CharType = char>
    [[nodiscard]] static std::expected<bytes, std::string> from_hex(const std::basic_string<CharType>& hex_string) {
        return detail::bytes_algo::decode_hex<bytes>(hex_string);
    }

    template<typename CharType>
    [[nodiscard]] static std::expected<bytes, std::string> from_hex(const CharType* hex_cstring) {
        return from_hex(std::basic_string<CharType>(hex_cstring));
    }

    [[nodiscard]] static bytes from_random(size_t size) {
        bytes result(size);
        std::random_device random_device;
        std::mt19937_64 generator(random_device());
        std::uniform_int_distribution<uint16_t> distribution(0, 255);
        byte_type* data_ptr = result.mutable_data();
        for (size_t i = 0; i < size; ++i) data_ptr[i] = static_cast<byte_type>(distribution(generator));
        return result;
    }

    template<typename CharType = char>
    [[nodiscard]] static std::expected<bytes, std::string> from_file(const std::basic_string<CharType>& filename) {
        return detail::bytes_algo::read_file_all<bytes>(filename);
    }

    template<typename CharType>
    [[nodiscard]] static std::expected<bytes, std::string> from_file(const CharType* filename_cstring) {
        return from_file(std::basic_string<CharType>(filename_cstring));
    }

    [[nodiscard]] static std::expected<bytes, std::string> from_file(const std::string& filename,
        size_t offset = 0,
        size_t max_size = maxbytes_count) {
        return detail::bytes_algo::read_file_range<bytes>(filename, offset, max_size, maxbytes_count);
    }

private:
    static constexpr size_t maxbytes_count = (std::numeric_limits<size_t>::max)();
    detail::BytesStorage storage_;
};

// 注意：直接转换对于底层实际上是不严谨的（如字符串编码、数值字节序等），
// 但大部分业务场景可以满足需求。使用时请确保正确性和合理性。

template<typename T>
bytes to_bytes(const T& data) {
    static_assert(std::is_trivially_copyable_v<T>, "T must be a trivially copyable type.");
    return bytes(&data, sizeof(T));
}

inline bytes to_bytes(const char* c_string) {
    return bytes(c_string, std::strlen(c_string));
}

inline bytes to_bytes(const wchar_t* wide_string) {
    return bytes(wide_string, std::wcslen(wide_string) * sizeof(wchar_t));
}

inline bytes to_bytes(const char8_t* utf8_string) {
    return bytes(utf8_string, std::char_traits<char8_t>::length(utf8_string) * sizeof(char8_t));
}

inline bytes to_bytes(const char16_t* utf16_string) {
    return bytes(utf16_string, std::char_traits<char16_t>::length(utf16_string) * sizeof(char16_t));
}

inline bytes to_bytes(const char32_t* utf32_string) {
    return bytes(utf32_string, std::char_traits<char32_t>::length(utf32_string) * sizeof(char32_t));
}

template <typename CharType>
inline bytes to_bytes(const std::basic_string<CharType>& string) {
    return bytes(string.data(), string.size() * sizeof(CharType));
}

template <typename T>
bytes to_bytes(const std::vector<T>& vector) {
    if (vector.empty()) return {};
    return bytes(vector.data(), vector.size() * sizeof(T));
}

template <typename T>
bytes to_bytes(T num, bytes::Endianness order) {
    static_assert(std::is_arithmetic_v<T>, "必须为可计算类型");
    T data = num;
    if constexpr (std::endian::native == std::endian::little) {
        if (order == bytes::Endianness::BigEndian) data = _conversion::swap_endian(data);
    }
    else {
        if (order == bytes::Endianness::LittleEndian) data = _conversion::swap_endian(data);
    }
    return bytes(&data, sizeof(T));
}

} // namespace edk
#endif
