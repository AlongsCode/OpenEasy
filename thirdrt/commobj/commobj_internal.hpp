#pragma once

#include "library.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string_view>
#include <vector>

namespace commobj_detail {

// ============================================================================
// Constants & Object Storage Layout
// ============================================================================
// Both RapidString and RapidBinary declare 10 hidden elements in E metadata:
//   slot 0: kPtrSdt (4B on x86, 8B on x64) holding the heap object pointer
//   slots 1..9: 9 * int32_t (36B)
// Total storage is 40B on x86 and 44B on x64 (never use sizeof a padded struct).
inline constexpr std::size_t kObjStorageBytes = sizeof(void*) + 9u * sizeof(std::int32_t);

inline constexpr std::int32_t kDefaultMinMemLen = 10240;
inline constexpr std::int32_t kDefaultMaxMemLen = 0x7FFFFFFE;
inline constexpr std::size_t  kHardMaxBytes     = static_cast<std::size_t>(kDefaultMaxMemLen);
inline constexpr std::int32_t kDefaultGrowSize  = 10240;

inline constexpr std::uint16_t kTypeIndexRapidString = 1u;
inline constexpr std::uint16_t kTypeIndexRapidBinary = 2u;

// ============================================================================
// Core RapidBuffer<IsString> Engine
// ============================================================================
template <bool IsString>
struct RapidBuffer {
    std::uint8_t* data        = nullptr;
    std::int32_t  len         = 0;
    std::size_t   cap         = 0; // usable bytes (excludes trailing NUL when IsString)
    std::int32_t  min_mem_len = kDefaultMinMemLen;
    std::int32_t  max_mem_len = kDefaultMaxMemLen;
    std::int32_t  grow_size   = kDefaultGrowSize;

    ~RapidBuffer() noexcept {
        if (data) {
            std::free(data);
            data = nullptr;
        }
    }

    RapidBuffer() noexcept = default;
    RapidBuffer(const RapidBuffer&) = delete;
    RapidBuffer& operator=(const RapidBuffer&) = delete;

    [[nodiscard]] bool ensure_capacity(std::size_t needed, bool preserve) noexcept;
    void shrink_if_oversized() noexcept;
    void clear() noexcept;
    [[nodiscard]] bool is_aliased(const void* src, std::size_t n) const noexcept;
    [[nodiscard]] bool append_bytes(const void* src, std::size_t n);
    [[nodiscard]] bool insert_bytes_at(std::int32_t idx, const void* src, std::size_t n);
    void erase_range(std::int32_t pos, std::int32_t count) noexcept;
    [[nodiscard]] bool replace_range(std::int32_t pos, std::int32_t del_len, const void* src, std::size_t ins_len);
    [[nodiscard]] bool assign_bytes(const void* src, std::size_t n);
    [[nodiscard]] bool set_mem_length(std::int32_t new_min, std::int32_t new_max) noexcept;
    [[nodiscard]] bool set_grow_size(std::int32_t new_grow) noexcept;
};

extern template struct RapidBuffer<true>;
extern template struct RapidBuffer<false>;

using RapidStringObj = RapidBuffer<true>;
using RapidBinaryObj = RapidBuffer<false>;

// ============================================================================
// Object Slot Accessors (x86 40B / x64 44B, strict-aliasing safe via memcpy)
// ============================================================================
template <typename Obj>
[[nodiscard]] inline Obj* read_slot_ptr(const void* raw) noexcept {
    if (raw == nullptr) {
        return nullptr;
    }
    Obj* ptr = nullptr;
    std::memcpy(&ptr, raw, sizeof(ptr));
    return ptr;
}

template <typename Obj>
inline void write_slot_ptr(void* raw, Obj* ptr) noexcept {
    if (raw != nullptr) {
        std::memcpy(raw, &ptr, sizeof(ptr));
    }
}

[[nodiscard]] inline void* get_self_raw(const edk::abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args == nullptr || argc < 1) {
        return nullptr;
    }
    return args[0].m_pCompoundData;
}

template <typename Obj>
[[nodiscard]] inline Obj* get_self_obj(const edk::abi::mdata_inf* args, std::int32_t argc) noexcept {
    return read_slot_ptr<Obj>(get_self_raw(args, argc));
}

[[nodiscard]] inline std::uint16_t get_self_lib_id(const edk::abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args == nullptr || argc < 1) {
        return 0u;
    }
    const edk::abi::data_type_t dt = args[0].m_dtDataType;
    if ((dt & 0xC0000000u) != 0u) {
        return 0u;
    }
    return static_cast<std::uint16_t>((dt >> 16) & 0xFFFFu);
}

[[nodiscard]] inline bool is_this_lib_type(
    edk::abi::data_type_t base_dt,
    std::uint16_t expected_type_index,
    std::uint16_t self_lib_id) noexcept
{
    if (base_dt == 0u || (base_dt & 0xC0000000u) != 0u) {
        return false;
    }
    const auto type_idx = static_cast<std::uint16_t>(base_dt & 0xFFFFu);
    if (type_idx != expected_type_index) {
        return false;
    }
    const auto lib_id = static_cast<std::uint16_t>((base_dt >> 16) & 0xFFFFu);
    // Match both standalone harness encoding (lib_id == 0, matching original nLibIndex = -1)
    // and real e.exe runtime encoding (lib_id == self_lib_id).
    return lib_id == 0u || (self_lib_id != 0u && lib_id == self_lib_id);
}

// ============================================================================
// Index Resolution & Common ABI Helpers
// ============================================================================
// Wrapper conversion matching original commobj:
//   pos > 0  -> pos - 1  (1-based -> 0-based)
//   pos == 0 -> 0        (0 maps to first byte)
//   pos < 0  -> pos      (negative counts from end: -1 = last byte)
[[nodiscard]] inline constexpr std::int32_t adjust_e_pos(std::int32_t pos) noexcept {
    return (pos > 0) ? (pos - 1) : pos;
}

[[nodiscard]] inline constexpr std::int32_t resolve_index(std::int32_t len, std::int32_t idx0) noexcept {
    if (idx0 < 0) {
        idx0 += len;
        if (idx0 < 0) {
            return -1;
        }
    }
    if (idx0 >= len) {
        return -1;
    }
    return idx0;
}

[[nodiscard]] inline constexpr std::int32_t resolve_insert_index(std::int32_t len, std::int32_t idx0) noexcept {
    if (idx0 == len) {
        return len;
    }
    return resolve_index(len, idx0);
}

[[nodiscard]] inline bool has_arg(const edk::abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept {
    return args != nullptr && index >= 0 && index < argc && args[index].m_dtDataType != edk::abi::sdt_null;
}

struct ArrayHeaderView {
    const std::uint8_t* data  = nullptr;
    std::size_t         count = 0u;
};

struct ExtractedBytes {
    const std::uint8_t*       ptr = nullptr;
    std::size_t               len = 0u;
    std::vector<std::uint8_t> owned;

    [[nodiscard]] std::span<const std::uint8_t> span() const noexcept {
        return { ptr, len };
    }
};

// ============================================================================
// Cross-TU Helpers (all strictly inside C++ namespace commobj_detail)
// ============================================================================

// commobj_engine.cpp: array ABI & cross-platform file I/O
[[nodiscard]] ArrayHeaderView parse_ary(const void* raw) noexcept;
[[nodiscard]] void* make_text_ary_slices(const std::vector<std::string_view>& slices) noexcept;
[[nodiscard]] void* make_bin_ary_slices(const std::vector<std::span<const std::uint8_t>>& slices) noexcept;

template <bool IsString>
[[nodiscard]] bool read_from_file_impl(RapidBuffer<IsString>& obj, const char* path);
extern template bool read_from_file_impl<true>(RapidBuffer<true>& obj, const char* path);
extern template bool read_from_file_impl<false>(RapidBuffer<false>& obj, const char* path);

template <bool IsString>
[[nodiscard]] bool write_to_file_impl(const RapidBuffer<IsString>& obj, const char* path) noexcept;
extern template bool write_to_file_impl<true>(const RapidBuffer<true>& obj, const char* path) noexcept;
extern template bool write_to_file_impl<false>(const RapidBuffer<false>& obj, const char* path) noexcept;

// commobj_search.cpp: forward/reverse search & single-pass O(n) replace
[[nodiscard]] std::size_t find_bytes(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept;

[[nodiscard]] std::size_t rfind_bytes(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept;

template <bool IsString>
[[nodiscard]] std::int32_t replace_sub_impl(
    RapidBuffer<IsString>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive);
extern template std::int32_t replace_sub_impl<true>(
    RapidBuffer<true>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive);
extern template std::int32_t replace_sub_impl<false>(
    RapidBuffer<false>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive);

// commobj_codec.cpp: E-value formatting & binary serialization
[[nodiscard]] bool append_arg_to_str(
    RapidStringObj& dst,
    const edk::abi::mdata_inf& arg,
    std::uint16_t self_lib_id);

[[nodiscard]] bool append_arg_to_bin(
    RapidBinaryObj& dst,
    const edk::abi::mdata_inf& arg,
    std::uint16_t self_lib_id);

[[nodiscard]] bool extract_single_arg_bytes(
    const edk::abi::mdata_inf& arg,
    std::uint16_t self_lib_id,
    ExtractedBytes& out);

} // namespace commobj_detail
