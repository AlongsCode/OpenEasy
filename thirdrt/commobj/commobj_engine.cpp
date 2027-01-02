#include "library.hpp"
#include "commobj_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace commobj_detail {

namespace {

namespace abi = edk::abi;

// ============================================================================
// Cross-Platform File Open (UTF-8 / ACP path conversion on Windows, fopen on Linux)
// ============================================================================
[[nodiscard]] std::FILE* open_file_os(const char* path, bool for_write) noexcept {
    if (path == nullptr || path[0] == '\0') {
        return nullptr;
    }
#ifdef _WIN32
    const std::wstring wpath = edk::os::u8_to_os_string(path);
    if (wpath.empty()) {
        return nullptr;
    }
    std::FILE* fp = nullptr;
    if (::_wfopen_s(&fp, wpath.c_str(), for_write ? L"wb" : L"rb") != 0) {
        return nullptr;
    }
    return fp;
#else
    return std::fopen(path, for_write ? "wb" : "rb");
#endif
}

} // namespace

// ============================================================================
// Core RapidBuffer<IsString> Methods
// ============================================================================
template <bool IsString>
bool RapidBuffer<IsString>::ensure_capacity(std::size_t needed, bool preserve) noexcept {
    if (needed > kHardMaxBytes) {
        return false;
    }
    if (data != nullptr && needed <= cap) {
        return true;
    }

    const std::size_t pref_max =
        (max_mem_len > 0) ? static_cast<std::size_t>(max_mem_len) : kHardMaxBytes;

    std::size_t target = needed;
    if (data == nullptr) {
        const auto min_cap = (min_mem_len > 0) ? static_cast<std::size_t>(min_mem_len) : 0u;
        if (target < min_cap) {
            target = min_cap;
        }
        if (needed <= pref_max && target > pref_max) {
            target = pref_max;
        }
    } else {
        const auto grow = (grow_size > 0) ? static_cast<std::size_t>(grow_size) : 0u;
        std::size_t linear = needed;
        if (kHardMaxBytes - linear >= grow) {
            linear += grow;
        } else {
            linear = kHardMaxBytes;
        }
        const std::size_t half = cap >> 1;
        const std::size_t geom = (kHardMaxBytes - cap >= half) ? (cap + half) : kHardMaxBytes;
        target = (std::max)(needed, (std::max)(linear, geom));
        if (needed <= pref_max && target > pref_max) {
            target = pref_max;
        }
    }

    if (target > kHardMaxBytes) {
        target = kHardMaxBytes;
    }

    const std::size_t alloc_bytes = target + (IsString ? 1u : 0u);
    if (alloc_bytes == 0u) {
        return true;
    }

    void* next = nullptr;
    if (preserve && data != nullptr) {
        next = std::realloc(data, alloc_bytes);
    } else {
        next = std::malloc(alloc_bytes);
        if (next != nullptr && data != nullptr) {
            std::free(data);
        }
    }
    if (next == nullptr) {
        return false;
    }

    data = static_cast<std::uint8_t*>(next);
    cap  = target;
    if constexpr (IsString) {
        if (!preserve) {
            data[0] = 0u;
        } else {
            data[static_cast<std::size_t>(len)] = 0u;
        }
    }
    return true;
}

template <bool IsString>
void RapidBuffer<IsString>::shrink_if_oversized() noexcept {
    if (data == nullptr || max_mem_len <= 0) {
        return;
    }
    const auto pref_max = static_cast<std::size_t>(max_mem_len);
    const auto cur_len  = static_cast<std::size_t>(len);
    if (cap <= pref_max || cur_len >= pref_max) {
        return;
    }
    const std::size_t alloc_bytes = pref_max + (IsString ? 1u : 0u);
    if (void* shrunk = std::realloc(data, alloc_bytes)) {
        data = static_cast<std::uint8_t*>(shrunk);
        cap  = pref_max;
        if constexpr (IsString) {
            data[cur_len] = 0u;
        }
    }
}

template <bool IsString>
void RapidBuffer<IsString>::clear() noexcept {
    len = 0;
    if constexpr (IsString) {
        if (data != nullptr) {
            data[0] = 0u;
        }
    }
    shrink_if_oversized();
}

template <bool IsString>
bool RapidBuffer<IsString>::is_aliased(const void* src, std::size_t n) const noexcept {
    if (data == nullptr || src == nullptr || n == 0u || len <= 0) {
        return false;
    }
    const auto s_begin = reinterpret_cast<std::uintptr_t>(src);
    const auto d_begin = reinterpret_cast<std::uintptr_t>(data);
    const auto d_end   = d_begin + cap + (IsString ? 1u : 0u);
    return s_begin >= d_begin && s_begin < d_end;
}

template <bool IsString>
bool RapidBuffer<IsString>::append_bytes(const void* src, std::size_t n) {
    if (n == 0u) {
        return true;
    }
    if (src == nullptr) {
        return false;
    }
    const auto cur = static_cast<std::size_t>(len);
    if (n > kHardMaxBytes || cur > kHardMaxBytes - n) {
        return false;
    }

    // Guard self-aliasing (e.g. s.Append(s)) before any possible reallocation.
    if (is_aliased(src, n)) {
        const auto offset = static_cast<std::size_t>(
            static_cast<const std::uint8_t*>(src) - data);
        if (!ensure_capacity(cur + n, true)) {
            return false;
        }
        std::memmove(data + cur, data + offset, n);
    } else {
        if (!ensure_capacity(cur + n, true)) {
            return false;
        }
        std::memcpy(data + cur, src, n);
    }

    len = static_cast<std::int32_t>(cur + n);
    if constexpr (IsString) {
        data[static_cast<std::size_t>(len)] = 0u;
    }
    return true;
}

template <bool IsString>
bool RapidBuffer<IsString>::insert_bytes_at(std::int32_t idx, const void* src, std::size_t n) {
    if (idx < 0 || idx > len) {
        return false;
    }
    if (n == 0u) {
        return true;
    }
    if (src == nullptr) {
        return false;
    }
    const auto cur  = static_cast<std::size_t>(len);
    const auto pos  = static_cast<std::size_t>(idx);
    const auto tail = cur - pos;
    if (n > kHardMaxBytes || cur > kHardMaxBytes - n) {
        return false;
    }

    if (is_aliased(src, n)) {
        std::vector<std::uint8_t> copy(n);
        std::memcpy(copy.data(), src, n);
        if (!ensure_capacity(cur + n, true)) {
            return false;
        }
        if (tail > 0u) {
            std::memmove(data + pos + n, data + pos, tail);
        }
        std::memcpy(data + pos, copy.data(), n);
    } else {
        if (!ensure_capacity(cur + n, true)) {
            return false;
        }
        if (tail > 0u) {
            std::memmove(data + pos + n, data + pos, tail);
        }
        std::memcpy(data + pos, src, n);
    }

    len = static_cast<std::int32_t>(cur + n);
    if constexpr (IsString) {
        data[static_cast<std::size_t>(len)] = 0u;
    }
    return true;
}

template <bool IsString>
void RapidBuffer<IsString>::erase_range(std::int32_t pos, std::int32_t count) noexcept {
    if (count <= 0 || pos < 0 || pos >= len) {
        return;
    }
    const std::int32_t avail = len - pos;
    const std::int32_t del   = (count > avail) ? avail : count;
    const std::int32_t tail  = avail - del;
    if (tail > 0) {
        std::memmove(data + pos, data + pos + del, static_cast<std::size_t>(tail));
    }
    len -= del;
    if constexpr (IsString) {
        if (data != nullptr) {
            data[static_cast<std::size_t>(len)] = 0u;
        }
    }
}

template <bool IsString>
bool RapidBuffer<IsString>::replace_range(std::int32_t pos, std::int32_t del_len, const void* src, std::size_t ins_len) {
    if (pos < 0 || pos > len) {
        return false;
    }
    const std::int32_t avail = len - pos;
    const std::int32_t del   = (del_len < 0 || del_len > avail) ? avail : del_len;
    const auto cur           = static_cast<std::size_t>(len);
    const auto u_pos         = static_cast<std::size_t>(pos);
    const auto u_del         = static_cast<std::size_t>(del);
    const auto tail          = cur - (u_pos + u_del);

    if (ins_len > kHardMaxBytes ||
        (cur - u_del) > kHardMaxBytes - ins_len) {
        return false;
    }

    const std::size_t new_len = (cur - u_del) + ins_len;
    if (ins_len > 0u && src == nullptr) {
        return false;
    }

    if (ins_len > 0u && is_aliased(src, ins_len)) {
        std::vector<std::uint8_t> copy(ins_len);
        std::memcpy(copy.data(), src, ins_len);
        if (!ensure_capacity(new_len, true)) {
            return false;
        }
        if (tail > 0u && ins_len != u_del) {
            std::memmove(data + u_pos + ins_len, data + u_pos + u_del, tail);
        }
        std::memcpy(data + u_pos, copy.data(), ins_len);
    } else {
        if (new_len > cap && !ensure_capacity(new_len, true)) {
            return false;
        }
        if (tail > 0u && ins_len != u_del) {
            std::memmove(data + u_pos + ins_len, data + u_pos + u_del, tail);
        }
        if (ins_len > 0u) {
            std::memcpy(data + u_pos, src, ins_len);
        }
    }

    len = static_cast<std::int32_t>(new_len);
    if constexpr (IsString) {
        if (data != nullptr) {
            data[new_len] = 0u;
        }
    }
    return true;
}

template <bool IsString>
bool RapidBuffer<IsString>::assign_bytes(const void* src, std::size_t n) {
    if (n == 0u) {
        clear();
        return true;
    }
    if (src == nullptr) {
        return false;
    }
    if (is_aliased(src, n)) {
        std::vector<std::uint8_t> copy(n);
        std::memcpy(copy.data(), src, n);
        if (!ensure_capacity(n, false)) {
            return false;
        }
        std::memcpy(data, copy.data(), n);
    } else {
        if (!ensure_capacity(n, false)) {
            return false;
        }
        std::memcpy(data, src, n);
    }
    len = static_cast<std::int32_t>(n);
    if constexpr (IsString) {
        data[n] = 0u;
    }
    return true;
}

template <bool IsString>
bool RapidBuffer<IsString>::set_mem_length(std::int32_t new_min, std::int32_t new_max) noexcept {
    if (new_min < 0 || new_min > new_max) {
        return false;
    }
    min_mem_len = new_min;
    max_mem_len = new_max;
    shrink_if_oversized();
    return true;
}

template <bool IsString>
bool RapidBuffer<IsString>::set_grow_size(std::int32_t new_grow) noexcept {
    if (new_grow < 0) {
        return false;
    }
    grow_size = new_grow;
    return true;
}

template struct RapidBuffer<true>;
template struct RapidBuffer<false>;

// ============================================================================
// E-Language Array ABI Helpers
// ============================================================================
ArrayHeaderView parse_ary(const void* raw) noexcept {
    if (raw == nullptr) {
        return {};
    }
    const auto* hdr = static_cast<const std::int32_t*>(raw);
    const std::int32_t dims = hdr[0];
    if (dims <= 0 || dims > 16) {
        return {};
    }
    std::size_t total = 1u;
    for (std::int32_t d = 0; d < dims; ++d) {
        const std::int32_t extent = hdr[1 + d];
        if (extent <= 0) {
            return {};
        }
        const auto u_ext = static_cast<std::size_t>(extent);
        if (total > (std::numeric_limits<std::size_t>::max)() / u_ext) {
            return {};
        }
        total *= u_ext;
    }
    return { reinterpret_cast<const std::uint8_t*>(hdr + 1 + dims), total };
}

void* make_text_ary_slices(const std::vector<std::string_view>& slices) noexcept {
    constexpr std::size_t kHdrBytes = 2u * sizeof(std::int32_t);
    const std::size_t count = slices.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - kHdrBytes) / sizeof(char*)) {
        return nullptr;
    }
    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(kHdrBytes + count * sizeof(char*)));
    if (raw == nullptr) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));

    auto** slots = reinterpret_cast<char**>(raw + kHdrBytes);
    for (std::size_t i = 0; i < count; ++i) {
        if (slices[i].empty()) {
            slots[i] = nullptr;
        } else {
            slots[i] = edk::host::clone_text(slices[i]);
            if (slots[i] == nullptr) {
                for (std::size_t j = 0; j < i; ++j) {
                    edk::host::free(slots[j]);
                }
                edk::host::free(raw);
                return nullptr;
            }
        }
    }
    return raw;
}

void* make_bin_ary_slices(const std::vector<std::span<const std::uint8_t>>& slices) noexcept {
    constexpr std::size_t kHdrBytes = 2u * sizeof(std::int32_t);
    const std::size_t count = slices.size();
    if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
        count > ((std::numeric_limits<std::size_t>::max)() - kHdrBytes) / sizeof(abi::byte_t*)) {
        return nullptr;
    }
    auto* raw = static_cast<abi::byte_t*>(edk::host::alloc(kHdrBytes + count * sizeof(abi::byte_t*)));
    if (raw == nullptr) {
        return nullptr;
    }
    const std::int32_t dims = 1;
    const auto len = static_cast<std::int32_t>(count);
    std::memcpy(raw, &dims, sizeof(dims));
    std::memcpy(raw + sizeof(dims), &len, sizeof(len));

    auto** slots = reinterpret_cast<abi::byte_t**>(raw + kHdrBytes);
    for (std::size_t i = 0; i < count; ++i) {
        if (slices[i].empty()) {
            slots[i] = nullptr;
        } else {
            slots[i] = edk::host::clone_bin(slices[i]);
            if (slots[i] == nullptr) {
                for (std::size_t j = 0; j < i; ++j) {
                    edk::host::free(slots[j]);
                }
                edk::host::free(raw);
                return nullptr;
            }
        }
    }
    return raw;
}

// ============================================================================
// Cross-Platform File I/O
// ============================================================================
template <bool IsString>
bool read_from_file_impl(RapidBuffer<IsString>& obj, const char* path) {
    std::FILE* fp = open_file_os(path, false);
    if (fp == nullptr) {
        return false;
    }

    auto close_guard = [&](bool ok) noexcept {
        std::fclose(fp);
        return ok;
    };

#ifdef _WIN32
    if (::_fseeki64(fp, 0, SEEK_END) != 0) {
        return close_guard(false);
    }
    const std::int64_t fsize = ::_ftelli64(fp);
    if (fsize < 0 || ::_fseeki64(fp, 0, SEEK_SET) != 0) {
        return close_guard(false);
    }
#else
    if (::fseeko(fp, 0, SEEK_END) != 0) {
        return close_guard(false);
    }
    const auto fsize = static_cast<std::int64_t>(::ftello(fp));
    if (fsize < 0 || ::fseeko(fp, 0, SEEK_SET) != 0) {
        return close_guard(false);
    }
#endif

    if (fsize == 0) {
        obj.clear();
        return close_guard(true);
    }

    if (fsize > static_cast<std::int64_t>(kHardMaxBytes)) {
        return close_guard(false);
    }

    const auto u_size = static_cast<std::size_t>(fsize);
    const std::size_t pref_max =
        (obj.max_mem_len > 0) ? static_cast<std::size_t>(obj.max_mem_len) : kHardMaxBytes;
    std::size_t target_cap = u_size;
    if (obj.data == nullptr && obj.min_mem_len > 0) {
        const auto min_cap = static_cast<std::size_t>(obj.min_mem_len);
        if (target_cap < min_cap) {
            target_cap = min_cap;
        }
        if (u_size <= pref_max && target_cap > pref_max) {
            target_cap = pref_max;
        }
    }

    const std::size_t alloc_bytes = target_cap + (IsString ? 1u : 0u);
    auto* staging = static_cast<std::uint8_t*>(std::malloc(alloc_bytes));
    if (staging == nullptr) {
        return close_guard(false);
    }

    // Read into staging buffer so an I/O error never clobbers existing obj content.
    std::size_t total_read = 0u;
    while (total_read < u_size) {
        const std::size_t got = std::fread(staging + total_read, 1u, u_size - total_read, fp);
        if (got == 0u) {
            if (std::ferror(fp) != 0) {
                std::free(staging);
                return close_guard(false);
            }
            break;
        }
        total_read += got;
    }

    if constexpr (IsString) {
        staging[total_read] = 0u;
    }
    if (obj.data != nullptr) {
        std::free(obj.data);
    }
    obj.data = staging;
    obj.cap  = target_cap;
    obj.len  = static_cast<std::int32_t>(total_read);
    return close_guard(true);
}

template bool read_from_file_impl<true>(RapidBuffer<true>& obj, const char* path);
template bool read_from_file_impl<false>(RapidBuffer<false>& obj, const char* path);

template <bool IsString>
bool write_to_file_impl(const RapidBuffer<IsString>& obj, const char* path) noexcept {
    std::FILE* fp = open_file_os(path, true);
    if (fp == nullptr) {
        return false;
    }

    bool ok = true;
    if (obj.len > 0 && obj.data != nullptr) {
        const auto to_write = static_cast<std::size_t>(obj.len);
        const std::size_t written = std::fwrite(obj.data, 1u, to_write, fp);
        ok = (written == to_write);
    }
    if (std::fclose(fp) != 0) {
        ok = false;
    }
    return ok;
}

template bool write_to_file_impl<true>(const RapidBuffer<true>& obj, const char* path) noexcept;
template bool write_to_file_impl<false>(const RapidBuffer<false>& obj, const char* path) noexcept;

} // namespace commobj_detail
