#include "library.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace edk_lib::commobj_lib {

namespace {

namespace abi = edk::abi;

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

// UTF-8 vs GBK (CP936) runtime text literals (source file is UTF-8).
inline constexpr const char kUtf8True[]  = "真";
inline constexpr const char kUtf8False[] = "假";
inline constexpr const char kGbkTrue[]   = "\xD5\xE6";
inline constexpr const char kGbkFalse[]  = "\xBC\xD9";

inline constexpr const char kUtf8Year[]  = "年";
inline constexpr const char kUtf8Month[] = "月";
inline constexpr const char kUtf8Day[]   = "日";
inline constexpr const char kUtf8Hour[]  = "时";
inline constexpr const char kUtf8Min[]   = "分";
inline constexpr const char kUtf8Sec[]   = "秒";

inline constexpr const char kGbkYear[]   = "\xC4\xEA";
inline constexpr const char kGbkMonth[]  = "\xD4\xC2";
inline constexpr const char kGbkDay[]    = "\xC8\xD5";
inline constexpr const char kGbkHour[]   = "\xCA\xB1";
inline constexpr const char kGbkMin[]    = "\xB7\xD6";
inline constexpr const char kGbkSec[]    = "\xC3\xEB";

// 256-byte ASCII lowercase table (non-ASCII bytes map to themselves).
constexpr std::array<std::uint8_t, 256> make_ascii_lower_table() noexcept {
    std::array<std::uint8_t, 256> tbl{};
    for (std::size_t i = 0; i < 256; ++i) {
        if (i >= static_cast<std::size_t>('A') && i <= static_cast<std::size_t>('Z')) {
            tbl[i] = static_cast<std::uint8_t>(i + 32u);
        } else {
            tbl[i] = static_cast<std::uint8_t>(i);
        }
    }
    return tbl;
}

inline constexpr auto kAsciiLower = make_ascii_lower_table();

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

    [[nodiscard]] bool ensure_capacity(std::size_t needed, bool preserve) noexcept {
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

    void shrink_if_oversized() noexcept {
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

    void clear() noexcept {
        len = 0;
        if constexpr (IsString) {
            if (data != nullptr) {
                data[0] = 0u;
            }
        }
        shrink_if_oversized();
    }

    [[nodiscard]] bool is_aliased(const void* src, std::size_t n) const noexcept {
        if (data == nullptr || src == nullptr || n == 0u || len <= 0) {
            return false;
        }
        const auto s_begin = reinterpret_cast<std::uintptr_t>(src);
        const auto d_begin = reinterpret_cast<std::uintptr_t>(data);
        const auto d_end   = d_begin + cap + (IsString ? 1u : 0u);
        return s_begin >= d_begin && s_begin < d_end;
    }

    [[nodiscard]] bool append_bytes(const void* src, std::size_t n) {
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

    [[nodiscard]] bool insert_bytes_at(std::int32_t idx, const void* src, std::size_t n) {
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

    void erase_range(std::int32_t pos, std::int32_t count) noexcept {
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

    [[nodiscard]] bool replace_range(std::int32_t pos, std::int32_t del_len, const void* src, std::size_t ins_len) {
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

    [[nodiscard]] bool assign_bytes(const void* src, std::size_t n) {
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

    [[nodiscard]] bool set_mem_length(std::int32_t new_min, std::int32_t new_max) noexcept {
        if (new_min < 0 || new_min > new_max) {
            return false;
        }
        min_mem_len = new_min;
        max_mem_len = new_max;
        shrink_if_oversized();
        return true;
    }

    [[nodiscard]] bool set_grow_size(std::int32_t new_grow) noexcept {
        if (new_grow < 0) {
            return false;
        }
        grow_size = new_grow;
        return true;
    }
};

using RapidStringObj = RapidBuffer<true>;
using RapidBinaryObj = RapidBuffer<false>;

// ============================================================================
// Object Slot Accessors (x86 40B / x64 44B, strict-aliasing safe via memcpy)
// ============================================================================
template <typename Obj>
[[nodiscard]] Obj* read_slot_ptr(const void* raw) noexcept {
    if (raw == nullptr) {
        return nullptr;
    }
    Obj* ptr = nullptr;
    std::memcpy(&ptr, raw, sizeof(ptr));
    return ptr;
}

template <typename Obj>
void write_slot_ptr(void* raw, Obj* ptr) noexcept {
    if (raw != nullptr) {
        std::memcpy(raw, &ptr, sizeof(ptr));
    }
}

[[nodiscard]] void* get_self_raw(const abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args == nullptr || argc < 1) {
        return nullptr;
    }
    return args[0].m_pCompoundData;
}

template <typename Obj>
[[nodiscard]] Obj* get_self_obj(const abi::mdata_inf* args, std::int32_t argc) noexcept {
    return read_slot_ptr<Obj>(get_self_raw(args, argc));
}

[[nodiscard]] std::uint16_t get_self_lib_id(const abi::mdata_inf* args, std::int32_t argc) noexcept {
    if (args == nullptr || argc < 1) {
        return 0u;
    }
    const abi::data_type_t dt = args[0].m_dtDataType;
    if ((dt & 0xC0000000u) != 0u) {
        return 0u;
    }
    return static_cast<std::uint16_t>((dt >> 16) & 0xFFFFu);
}

[[nodiscard]] bool is_this_lib_type(
    abi::data_type_t base_dt,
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
[[nodiscard]] constexpr std::int32_t adjust_e_pos(std::int32_t pos) noexcept {
    return (pos > 0) ? (pos - 1) : pos;
}

[[nodiscard]] constexpr std::int32_t resolve_index(std::int32_t len, std::int32_t idx0) noexcept {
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

[[nodiscard]] constexpr std::int32_t resolve_insert_index(std::int32_t len, std::int32_t idx0) noexcept {
    if (idx0 == len) {
        return len;
    }
    return resolve_index(len, idx0);
}

[[nodiscard]] bool has_arg(const abi::mdata_inf* args, std::int32_t argc, std::int32_t index) noexcept {
    return args != nullptr && index >= 0 && index < argc && args[index].m_dtDataType != abi::sdt_null;
}

[[nodiscard]] char* clone_text_or_null(const char* src, std::size_t n) noexcept {
    if (src == nullptr || n == 0u) {
        return nullptr;
    }
    return edk::host::clone_text(std::string_view(src, n));
}

[[nodiscard]] abi::byte_t* clone_bin_or_null(const std::uint8_t* src, std::size_t n) noexcept {
    if (src == nullptr || n == 0u) {
        return nullptr;
    }
    return edk::host::clone_bin(std::span<const std::uint8_t>(src, n));
}

[[nodiscard]] std::size_t bounded_strlen(const char* s, std::size_t max_len) noexcept {
    if (s == nullptr || max_len == 0u) {
        return 0u;
    }
    const void* nul = std::memchr(s, '\0', max_len);
    if (nul == nullptr) {
        return max_len;
    }
    return static_cast<std::size_t>(static_cast<const char*>(nul) - s);
}

struct ArrayHeaderView {
    const std::uint8_t* data  = nullptr;
    std::size_t         count = 0u;
};

[[nodiscard]] ArrayHeaderView parse_ary(const void* raw) noexcept {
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

[[nodiscard]] void* make_text_ary_slices(const std::vector<std::string_view>& slices) noexcept {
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

[[nodiscard]] void* make_bin_ary_slices(const std::vector<std::span<const std::uint8_t>>& slices) noexcept {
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
// OLE Date Formatting (matches MFC COleDateTime / original fnshare.obj)
// ============================================================================
std::size_t format_ole_date(double dt_src, char* buf, std::size_t buf_size) noexcept {
    // Clamp to valid OLE DATE range: 0100-01-01 (-657434) .. 9999-12-31 (2958465),
    // matching original commobj.fne / fnshare.obj (NaN clamps to 2958465.0).
    if (dt_src < -657434.0) {
        dt_src = -657434.0;
    } else if (!(dt_src <= 2958465.0)) {
        dt_src = 2958465.0;
    }

    std::int64_t days = static_cast<std::int64_t>(dt_src); // truncates toward 0
    const double frac = std::fabs(dt_src - static_cast<double>(days));
    std::int64_t secs_in_day = static_cast<std::int64_t>(frac * 86400.0 + 0.5);
    if (secs_in_day >= 86400) {
        secs_in_day -= 86400;
        ++days;
    }

    // Howard Hinnant civil-from-days (days == 25569 is 1970-01-01, days == 0 is 1899-12-30)
    const std::int64_t z   = days - 25569 + 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe         = static_cast<std::uint32_t>(z - era * 146097);
    const std::uint32_t yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
    std::int64_t y          = static_cast<std::int64_t>(yoe) + era * 400;
    const std::uint32_t doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
    const std::uint32_t mp  = (5u * doy + 2u) / 153u;
    const std::uint32_t d   = doy - (153u * mp + 2u) / 5u + 1u;
    const std::uint32_t m   = mp + (mp < 10u ? 3u : static_cast<std::uint32_t>(-9));
    if (m <= 2u) {
        ++y;
    }

    const int year  = static_cast<int>(y);
    const int month = static_cast<int>(m);
    const int day   = static_cast<int>(d);
    const int hour  = static_cast<int>(secs_in_day / 3600);
    const int min   = static_cast<int>((secs_in_day / 60) % 60);
    const int sec   = static_cast<int>(secs_in_day % 60);

    const bool utf8 = edk::os::is_utf8_runtime();
    const char* s_y = utf8 ? kUtf8Year  : kGbkYear;
    const char* s_m = utf8 ? kUtf8Month : kGbkMonth;
    const char* s_d = utf8 ? kUtf8Day   : kGbkDay;
    const char* s_h = utf8 ? kUtf8Hour  : kGbkHour;
    const char* s_n = utf8 ? kUtf8Min   : kGbkMin;
    const char* s_s = utf8 ? kUtf8Sec   : kGbkSec;

    int written = 0;
    if (sec != 0) {
        written = std::snprintf(buf, buf_size, "%d%s%d%s%d%s%d%s%d%s%d%s",
                                year, s_y, month, s_m, day, s_d,
                                hour, s_h, min, s_n, sec, s_s);
    } else if (min != 0) {
        written = std::snprintf(buf, buf_size, "%d%s%d%s%d%s%d%s%d%s",
                                year, s_y, month, s_m, day, s_d,
                                hour, s_h, min, s_n);
    } else if (hour != 0) {
        written = std::snprintf(buf, buf_size, "%d%s%d%s%d%s%d%s",
                                year, s_y, month, s_m, day, s_d,
                                hour, s_h);
    } else {
        written = std::snprintf(buf, buf_size, "%d%s%d%s%d%s",
                                year, s_y, month, s_m, day, s_d);
    }
    if (written < 0) {
        return 0u;
    }
    const auto u_written = static_cast<std::size_t>(written);
    return (u_written < buf_size) ? u_written : (buf_size > 0u ? buf_size - 1u : 0u);
}

// ============================================================================
// High-Speed Forward & Reverse Search (Case-Sensitive & Case-Insensitive)
// ============================================================================
[[nodiscard]] bool gbk_eq_ci(const std::uint8_t* a, const std::uint8_t* b, std::size_t n) noexcept {
    std::size_t k = 0u;
    while (k < n) {
        const std::uint8_t ca = a[k];
        const std::uint8_t cb = b[k];
        if (ca >= 0x80u && k + 1u < n) {
            if (ca != cb || a[k + 1u] != b[k + 1u]) {
                return false;
            }
            k += 2u;
        } else {
            if (kAsciiLower[ca] != kAsciiLower[cb]) {
                return false;
            }
            ++k;
        }
    }
    return true;
}

[[nodiscard]] std::size_t find_ci_utf8(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    const std::uint8_t last_lo = kAsciiLower[needle[nlen - 1u]];
    if (nlen == 1u) {
        for (std::size_t i = start; i < hay_len; ++i) {
            if (kAsciiLower[hay[i]] == last_lo) {
                return i;
            }
        }
        return edk::text::npos;
    }

    // Boyer-Moore-Horspool on ASCII-lowercased bytes (UTF-8 self-synchronizing).
    std::array<std::size_t, 256> skip{};
    skip.fill(nlen);
    for (std::size_t i = 0u; i + 1u < nlen; ++i) {
        skip[kAsciiLower[needle[i]]] = nlen - 1u - i;
    }

    const std::size_t limit = hay_len - nlen;
    std::size_t pos = start;
    while (pos <= limit) {
        const std::uint8_t tail_lo = kAsciiLower[hay[pos + nlen - 1u]];
        if (tail_lo == last_lo) {
            std::size_t k = nlen - 1u;
            while (k > 0u && kAsciiLower[hay[pos + k - 1u]] == kAsciiLower[needle[k - 1u]]) {
                --k;
            }
            if (k == 0u) {
                return pos;
            }
        }
        pos += skip[tail_lo];
    }
    return edk::text::npos;
}

[[nodiscard]] std::size_t rfind_ci_utf8(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    const std::uint8_t first_lo = kAsciiLower[needle[0]];
    if (nlen == 1u) {
        for (std::size_t i = end_excl; i-- > 0u; ) {
            if (kAsciiLower[hay[i]] == first_lo) {
                return i;
            }
        }
        return edk::text::npos;
    }

    // Mirrored Boyer-Moore-Horspool scanning right-to-left.
    std::array<std::size_t, 256> skip{};
    skip.fill(nlen);
    for (std::size_t i = nlen - 1u; i > 0u; --i) {
        skip[kAsciiLower[needle[i]]] = i;
    }

    std::size_t pos = end_excl - nlen;
    for (;;) {
        const std::uint8_t head_lo = kAsciiLower[hay[pos]];
        if (head_lo == first_lo) {
            std::size_t k = 1u;
            while (k < nlen && kAsciiLower[hay[pos + k]] == kAsciiLower[needle[k]]) {
                ++k;
            }
            if (k == nlen) {
                return pos;
            }
        }
        const std::size_t step = skip[head_lo];
        if (pos < step) {
            return edk::text::npos;
        }
        pos -= step;
    }
}

[[nodiscard]] std::size_t find_ci_gbk(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    const std::size_t limit = hay_len - nlen;
    const std::uint8_t n0 = needle[0];
    const std::uint8_t n0_lo = kAsciiLower[n0];

    std::size_t p = start;
    while (p <= limit) {
        const std::uint8_t c = hay[p];
        if (c >= 0x80u && p + 1u < hay_len) {
            if (c == n0 && gbk_eq_ci(hay + p, needle, nlen)) {
                return p;
            }
            p += 2u;
        } else {
            if (kAsciiLower[c] == n0_lo && gbk_eq_ci(hay + p, needle, nlen)) {
                return p;
            }
            ++p;
        }
    }
    return edk::text::npos;
}

[[nodiscard]] std::size_t rfind_ci_gbk(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    const std::size_t limit = end_excl - nlen;
    const std::uint8_t n0 = needle[0];
    const std::uint8_t n0_lo = kAsciiLower[n0];

    std::size_t last_hit = edk::text::npos;
    std::size_t p = 0u;
    while (p <= limit) {
        const std::uint8_t c = hay[p];
        if (c >= 0x80u && p + 1u < end_excl) {
            if (c == n0 && gbk_eq_ci(hay + p, needle, nlen)) {
                last_hit = p;
            }
            p += 2u;
        } else {
            if (kAsciiLower[c] == n0_lo && gbk_eq_ci(hay + p, needle, nlen)) {
                last_hit = p;
            }
            ++p;
        }
    }
    return last_hit;
}

[[nodiscard]] std::size_t find_bytes(
    const std::uint8_t* hay, std::size_t hay_len,
    std::size_t start,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept
{
    if (nlen == 0u || start > hay_len || nlen > hay_len - start) {
        return edk::text::npos;
    }
    if (case_sensitive) {
        const std::size_t rel = edk::text::two_way_find(hay + start, hay_len - start, needle, nlen);
        return (rel == edk::text::npos) ? edk::text::npos : (start + rel);
    }
    if (edk::os::is_utf8_runtime()) {
        return find_ci_utf8(hay, hay_len, start, needle, nlen);
    }
    return find_ci_gbk(hay, hay_len, start, needle, nlen);
}

[[nodiscard]] std::size_t rfind_bytes(
    const std::uint8_t* hay, std::size_t end_excl,
    const std::uint8_t* needle, std::size_t nlen,
    bool case_sensitive) noexcept
{
    if (nlen == 0u || nlen > end_excl) {
        return edk::text::npos;
    }
    if (case_sensitive) {
        return edk::text::two_way_rfind(hay, end_excl, needle, nlen);
    }
    if (edk::os::is_utf8_runtime()) {
        return rfind_ci_utf8(hay, end_excl, needle, nlen);
    }
    return rfind_ci_gbk(hay, end_excl, needle, nlen);
}

// ============================================================================
// Single-Pass O(n) ReplaceSub Engine (shared by RapidString & RapidBinary)
// ============================================================================
template <bool IsString>
[[nodiscard]] std::int32_t replace_sub_impl(
    RapidBuffer<IsString>& obj,
    std::span<const std::uint8_t> needle,
    std::span<const std::uint8_t> replacement,
    std::int32_t start_idx,
    std::int32_t max_count,
    bool case_sensitive)
{
    if (needle.empty() || obj.len <= 0 || start_idx < 0 || start_idx >= obj.len || max_count == 0) {
        return 0;
    }

    const auto hay_len = static_cast<std::size_t>(obj.len);
    const std::size_t nlen = needle.size();
    const std::size_t rlen = replacement.size();

    // First match check: zero allocations if nothing matches.
    std::size_t first = find_bytes(obj.data, hay_len, static_cast<std::size_t>(start_idx),
                                   needle.data(), nlen, case_sensitive);
    if (first == edk::text::npos) {
        return 0;
    }

    // Guard aliasing of needle / replacement into obj.data.
    std::vector<std::uint8_t> needle_copy;
    if (obj.is_aliased(needle.data(), nlen)) {
        needle_copy.assign(needle.begin(), needle.end());
        needle = needle_copy;
    }
    std::vector<std::uint8_t> rep_copy;
    if (rlen > 0u && obj.is_aliased(replacement.data(), rlen)) {
        rep_copy.assign(replacement.begin(), replacement.end());
        replacement = rep_copy;
    }

    // Fast path: equal-length replacement mutates strictly in-place, 0 allocations.
    if (nlen == rlen) {
        std::int32_t count = 0;
        std::size_t pos = first;
        while (pos != edk::text::npos) {
            if (rlen > 0u) {
                std::memcpy(obj.data + pos, replacement.data(), rlen);
            }
            ++count;
            if (max_count > 0 && count >= max_count) {
                break;
            }
            pos = find_bytes(obj.data, hay_len, pos + nlen, needle.data(), nlen, case_sensitive);
        }
        return count;
    }

    // Collect match offsets in a single forward pass.
    std::vector<std::size_t> hits;
    hits.reserve(16u);
    std::size_t pos = first;
    while (pos != edk::text::npos) {
        hits.push_back(pos);
        if (max_count > 0 && static_cast<std::int32_t>(hits.size()) >= max_count) {
            break;
        }
        pos = find_bytes(obj.data, hay_len, pos + nlen, needle.data(), nlen, case_sensitive);
    }

    const std::size_t num_hits = hits.size();
    std::size_t new_len = hay_len;
    if (rlen > nlen) {
        const std::size_t delta = rlen - nlen;
        if (hay_len > kHardMaxBytes || num_hits > (kHardMaxBytes - hay_len) / delta) {
            return 0;
        }
        new_len = hay_len + num_hits * delta;
    } else {
        new_len = hay_len - num_hits * (nlen - rlen);
    }

    // Fast path: shrinking replacement can compact strictly in-place!
    if (rlen < nlen) {
        std::size_t read_pos  = hits[0];
        std::size_t write_pos = hits[0];
        for (std::size_t i = 0; i < num_hits; ++i) {
            const std::size_t h = hits[i];
            const std::size_t gap = h - read_pos;
            if (gap > 0u) {
                std::memmove(obj.data + write_pos, obj.data + read_pos, gap);
                write_pos += gap;
            }
            if (rlen > 0u) {
                std::memcpy(obj.data + write_pos, replacement.data(), rlen);
                write_pos += rlen;
            }
            read_pos = h + nlen;
        }
        const std::size_t tail = hay_len - read_pos;
        if (tail > 0u) {
            std::memmove(obj.data + write_pos, obj.data + read_pos, tail);
            write_pos += tail;
        }
        obj.len = static_cast<std::int32_t>(write_pos);
        if constexpr (IsString) {
            obj.data[write_pos] = 0u;
        }
        return static_cast<std::int32_t>(num_hits);
    }

    // Growing replacement: stream into a fresh buffer, then swap into obj.
    std::vector<std::uint8_t> out(new_len);
    std::size_t read_pos  = 0u;
    std::size_t write_pos = 0u;
    for (std::size_t h : hits) {
        const std::size_t gap = h - read_pos;
        if (gap > 0u) {
            std::memcpy(out.data() + write_pos, obj.data + read_pos, gap);
            write_pos += gap;
        }
        if (rlen > 0u) {
            std::memcpy(out.data() + write_pos, replacement.data(), rlen);
            write_pos += rlen;
        }
        read_pos = h + nlen;
    }
    const std::size_t tail = hay_len - read_pos;
    if (tail > 0u) {
        std::memcpy(out.data() + write_pos, obj.data + read_pos, tail);
        write_pos += tail;
    }

    if (!obj.assign_bytes(out.data(), write_pos)) {
        return 0;
    }
    return static_cast<std::int32_t>(num_hits);
}

// ============================================================================
// RapidString Value Formatting (Append / SetText / Insert)
// ============================================================================
[[nodiscard]] bool append_scalar_to_str(
    RapidStringObj& dst,
    abi::data_type_t dt,
    const abi::mdata_inf& val,
    std::uint16_t self_lib_id)
{
    char num_buf[96];
    switch (dt) {
    case abi::sdt_byte: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%u", static_cast<unsigned>(val.m_byte));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_short: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%d", static_cast<int>(val.m_short));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_uint16: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%u", static_cast<unsigned>(val.m_uint16));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_int: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%d", static_cast<int>(val.m_int));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_uint32: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%u", static_cast<unsigned>(val.m_uint));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_int64: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%lld", static_cast<long long>(val.m_int64));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_uint64: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%llu", static_cast<unsigned long long>(val.m_uint64));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_int_ptr: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%lld", static_cast<long long>(val.m_intptr));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_ptr: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%llu", static_cast<unsigned long long>(val.m_uintptr));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_float: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%.6g", static_cast<double>(val.m_float));
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_double: {
        const int n = std::snprintf(num_buf, sizeof(num_buf), "%.13g", val.m_double);
        return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
    }
    case abi::sdt_bool: {
        const bool utf8 = edk::os::is_utf8_runtime();
        const char* s = (val.m_bool != 0) ? (utf8 ? kUtf8True : kGbkTrue)
                                          : (utf8 ? kUtf8False : kGbkFalse);
        return dst.append_bytes(s, std::strlen(s));
    }
    case abi::sdt_date_time: {
        const std::size_t n = format_ole_date(val.m_date, num_buf, sizeof(num_buf));
        return dst.append_bytes(num_buf, n);
    }
    case abi::sdt_sub_ptr: {
        if constexpr (sizeof(std::uintptr_t) == 8u) {
            const int n = std::snprintf(num_buf, sizeof(num_buf), "%llu",
                                        static_cast<unsigned long long>(val.m_dwSubCodeAdr));
            return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
        } else {
            const int n = std::snprintf(num_buf, sizeof(num_buf), "%d",
                                        static_cast<int>(static_cast<std::int32_t>(val.m_dwSubCodeAdr)));
            return n > 0 && dst.append_bytes(num_buf, static_cast<std::size_t>(n));
        }
    }
    case abi::sdt_text: {
        if (val.m_pText == nullptr || val.m_pText[0] == '\0') {
            return true;
        }
        return dst.append_bytes(val.m_pText, std::strlen(val.m_pText));
    }
    case abi::sdt_bin: {
        const auto sp = edk::bin_to_span(val.m_pBin);
        if (sp.empty()) {
            return true;
        }
        return dst.append_bytes(sp.data(), sp.size());
    }
    default:
        break;
    }

    if (is_this_lib_type(dt, kTypeIndexRapidString, self_lib_id)) {
        const auto* other = read_slot_ptr<RapidStringObj>(val.m_pCompoundData);
        if (other == nullptr) {
            return false;
        }
        if (other->len <= 0) {
            return true;
        }
        return dst.append_bytes(other->data, static_cast<std::size_t>(other->len));
    }
    if (is_this_lib_type(dt, kTypeIndexRapidBinary, self_lib_id)) {
        const auto* other = read_slot_ptr<RapidBinaryObj>(val.m_pCompoundData);
        if (other == nullptr) {
            return false;
        }
        if (other->len <= 0) {
            return true;
        }
        return dst.append_bytes(other->data, static_cast<std::size_t>(other->len));
    }
    return false;
}

[[nodiscard]] bool append_arg_to_str(
    RapidStringObj& dst,
    const abi::mdata_inf& arg,
    std::uint16_t self_lib_id)
{
    const bool is_ary = (arg.m_dtDataType & abi::dt_is_ary) != 0u;
    const abi::data_type_t base_dt = arg.m_dtDataType & ~abi::dt_is_ary;
    if (!is_ary) {
        return append_scalar_to_str(dst, base_dt, arg, self_lib_id);
    }

    const auto ary = parse_ary(arg.m_pAryData);
    if (ary.count == 0u || ary.data == nullptr) {
        return true;
    }

    bool ok = true;
    auto run_fixed = [&]<typename T>(auto setter) {
        const auto* elems = reinterpret_cast<const T*>(ary.data);
        for (std::size_t i = 0; i < ary.count; ++i) {
            abi::mdata_inf item{};
            item.m_dtDataType = base_dt;
            setter(item, elems[i]);
            ok = append_scalar_to_str(dst, base_dt, item, self_lib_id) && ok;
        }
    };

    switch (base_dt) {
    case abi::sdt_byte:
        run_fixed.template operator()<abi::byte_t>([](abi::mdata_inf& m, abi::byte_t v) { m.m_byte = v; });
        return ok;
    case abi::sdt_short:
        run_fixed.template operator()<std::int16_t>([](abi::mdata_inf& m, std::int16_t v) { m.m_short = v; });
        return ok;
    case abi::sdt_uint16:
        run_fixed.template operator()<std::uint16_t>([](abi::mdata_inf& m, std::uint16_t v) { m.m_uint16 = v; });
        return ok;
    case abi::sdt_int:
        run_fixed.template operator()<std::int32_t>([](abi::mdata_inf& m, std::int32_t v) { m.m_int = v; });
        return ok;
    case abi::sdt_uint32:
        run_fixed.template operator()<std::uint32_t>([](abi::mdata_inf& m, std::uint32_t v) { m.m_uint = v; });
        return ok;
    case abi::sdt_int64:
        run_fixed.template operator()<std::int64_t>([](abi::mdata_inf& m, std::int64_t v) { m.m_int64 = v; });
        return ok;
    case abi::sdt_uint64:
        run_fixed.template operator()<std::uint64_t>([](abi::mdata_inf& m, std::uint64_t v) { m.m_uint64 = v; });
        return ok;
    case abi::sdt_int_ptr:
        run_fixed.template operator()<std::intptr_t>([](abi::mdata_inf& m, std::intptr_t v) { m.m_intptr = v; });
        return ok;
    case abi::sdt_ptr:
        run_fixed.template operator()<std::uintptr_t>([](abi::mdata_inf& m, std::uintptr_t v) { m.m_uintptr = v; });
        return ok;
    case abi::sdt_float:
        run_fixed.template operator()<float>([](abi::mdata_inf& m, float v) { m.m_float = v; });
        return ok;
    case abi::sdt_double:
        run_fixed.template operator()<double>([](abi::mdata_inf& m, double v) { m.m_double = v; });
        return ok;
    case abi::sdt_date_time:
        run_fixed.template operator()<double>([](abi::mdata_inf& m, double v) { m.m_date = v; });
        return ok;
    case abi::sdt_bool:
        run_fixed.template operator()<abi::bool_t>([](abi::mdata_inf& m, abi::bool_t v) { m.m_bool = v; });
        return ok;
    case abi::sdt_sub_ptr:
        run_fixed.template operator()<std::uintptr_t>([](abi::mdata_inf& m, std::uintptr_t v) { m.m_dwSubCodeAdr = v; });
        return ok;
    case abi::sdt_text:
        run_fixed.template operator()<char*>([](abi::mdata_inf& m, char* v) { m.m_pText = v; });
        return ok;
    case abi::sdt_bin:
        run_fixed.template operator()<abi::byte_t*>([](abi::mdata_inf& m, abi::byte_t* v) { m.m_pBin = v; });
        return ok;
    default:
        break;
    }

    if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib_id) ||
        is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib_id)) {
        run_fixed.template operator()<void*>([](abi::mdata_inf& m, void* v) { m.m_pCompoundData = v; });
        return ok;
    }
    return false;
}

// ============================================================================
// RapidBinary Raw Serialization (matches original commobj.obj & fnshare.obj)
//   - Numeric / Bool / DateTime / SubPtr: raw in-memory bytes
//   - sdt_text: strlen + 1 bytes (INCLUDES trailing NUL!)
//   - RapidString: len bytes (EXCLUDES trailing NUL!)
//   - sdt_bin / RapidBinary: raw payload bytes
// ============================================================================
[[nodiscard]] std::size_t fixed_sys_type_size(abi::data_type_t dt) noexcept {
    switch (dt) {
    case abi::sdt_byte:      return 1u;
    case abi::sdt_short:
    case abi::sdt_uint16:    return 2u;
    case abi::sdt_int:
    case abi::sdt_uint32:
    case abi::sdt_float:
    case abi::sdt_bool:      return 4u;
    case abi::sdt_int64:
    case abi::sdt_uint64:
    case abi::sdt_double:
    case abi::sdt_date_time: return 8u;
    case abi::sdt_int_ptr:
    case abi::sdt_ptr:
    case abi::sdt_sub_ptr:   return sizeof(std::uintptr_t);
    default:                 return 0u;
    }
}

template <typename Sink>
[[nodiscard]] bool serialize_arg_to_bytes(
    const abi::mdata_inf& arg,
    std::uint16_t self_lib_id,
    Sink&& sink)
{
    const bool is_ary = (arg.m_dtDataType & abi::dt_is_ary) != 0u;
    const abi::data_type_t base_dt = arg.m_dtDataType & ~abi::dt_is_ary;

    if (!is_ary) {
        if (const std::size_t sz = fixed_sys_type_size(base_dt); sz != 0u) {
            return sink(reinterpret_cast<const std::uint8_t*>(&arg), sz);
        }
        if (base_dt == abi::sdt_text) {
            if (arg.m_pText == nullptr) {
                return true;
            }
            return sink(reinterpret_cast<const std::uint8_t*>(arg.m_pText), std::strlen(arg.m_pText) + 1u);
        }
        if (base_dt == abi::sdt_bin) {
            const auto sp = edk::bin_to_span(arg.m_pBin);
            if (sp.empty()) {
                return true;
            }
            return sink(sp.data(), sp.size());
        }
        if (is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib_id)) {
            const auto* other = read_slot_ptr<RapidBinaryObj>(arg.m_pCompoundData);
            if (other == nullptr) {
                return false;
            }
            if (other->len <= 0) {
                return true;
            }
            return sink(other->data, static_cast<std::size_t>(other->len));
        }
        if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib_id)) {
            const auto* other = read_slot_ptr<RapidStringObj>(arg.m_pCompoundData);
            if (other == nullptr) {
                return false;
            }
            if (other->len <= 0) {
                return true;
            }
            return sink(other->data, static_cast<std::size_t>(other->len));
        }
        return false;
    }

    // Array parameter
    const auto ary = parse_ary(arg.m_pAryData);
    if (ary.count == 0u || ary.data == nullptr) {
        return true;
    }

    if (const std::size_t elem_sz = fixed_sys_type_size(base_dt); elem_sz != 0u) {
        if (ary.count > (std::numeric_limits<std::size_t>::max)() / elem_sz) {
            return false;
        }
        return sink(ary.data, ary.count * elem_sz);
    }

    if (base_dt == abi::sdt_text) {
        const auto* ptrs = reinterpret_cast<const char* const*>(ary.data);
        bool ok = true;
        for (std::size_t i = 0; i < ary.count; ++i) {
            if (ptrs[i] != nullptr) {
                ok = sink(reinterpret_cast<const std::uint8_t*>(ptrs[i]), std::strlen(ptrs[i]) + 1u) && ok;
            }
        }
        return ok;
    }

    if (base_dt == abi::sdt_bin) {
        const auto* ptrs = reinterpret_cast<const abi::byte_t* const*>(ary.data);
        bool ok = true;
        for (std::size_t i = 0; i < ary.count; ++i) {
            const auto sp = edk::bin_to_span(ptrs[i]);
            if (!sp.empty()) {
                ok = sink(sp.data(), sp.size()) && ok;
            }
        }
        return ok;
    }

    if (is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib_id)) {
        const auto* ptrs = reinterpret_cast<void* const*>(ary.data);
        bool ok = true;
        for (std::size_t i = 0; i < ary.count; ++i) {
            const auto* other = read_slot_ptr<RapidBinaryObj>(ptrs[i]);
            if (other == nullptr) {
                ok = false;
            } else if (other->len > 0) {
                ok = sink(other->data, static_cast<std::size_t>(other->len)) && ok;
            }
        }
        return ok;
    }

    if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib_id)) {
        const auto* ptrs = reinterpret_cast<void* const*>(ary.data);
        bool ok = true;
        for (std::size_t i = 0; i < ary.count; ++i) {
            const auto* other = read_slot_ptr<RapidStringObj>(ptrs[i]);
            if (other == nullptr) {
                ok = false;
            } else if (other->len > 0) {
                ok = sink(other->data, static_cast<std::size_t>(other->len)) && ok;
            }
        }
        return ok;
    }

    return false;
}

// Extract a single _SDT_ALL argument as contiguous bytes (zero-copy view when possible).
struct ExtractedBytes {
    const std::uint8_t*       ptr = nullptr;
    std::size_t               len = 0u;
    std::vector<std::uint8_t> owned;

    [[nodiscard]] std::span<const std::uint8_t> span() const noexcept {
        return { ptr, len };
    }
};

[[nodiscard]] bool extract_single_arg_bytes(
    const abi::mdata_inf& arg,
    std::uint16_t self_lib_id,
    ExtractedBytes& out)
{
    out.ptr = nullptr;
    out.len = 0u;
    out.owned.clear();

    const bool is_ary = (arg.m_dtDataType & abi::dt_is_ary) != 0u;
    const abi::data_type_t base_dt = arg.m_dtDataType & ~abi::dt_is_ary;

    if (!is_ary) {
        if (const std::size_t sz = fixed_sys_type_size(base_dt); sz != 0u) {
            out.ptr = reinterpret_cast<const std::uint8_t*>(&arg);
            out.len = sz;
            return true;
        }
        if (base_dt == abi::sdt_text) {
            if (arg.m_pText != nullptr) {
                out.ptr = reinterpret_cast<const std::uint8_t*>(arg.m_pText);
                out.len = std::strlen(arg.m_pText) + 1u;
            }
            return true;
        }
        if (base_dt == abi::sdt_bin) {
            const auto sp = edk::bin_to_span(arg.m_pBin);
            out.ptr = sp.data();
            out.len = sp.size();
            return true;
        }
        if (is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib_id)) {
            const auto* other = read_slot_ptr<RapidBinaryObj>(arg.m_pCompoundData);
            if (other == nullptr) {
                return false;
            }
            out.ptr = other->data;
            out.len = (other->len > 0) ? static_cast<std::size_t>(other->len) : 0u;
            return true;
        }
        if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib_id)) {
            const auto* other = read_slot_ptr<RapidStringObj>(arg.m_pCompoundData);
            if (other == nullptr) {
                return false;
            }
            out.ptr = other->data;
            out.len = (other->len > 0) ? static_cast<std::size_t>(other->len) : 0u;
            return true;
        }
        return false;
    }

    // Array: flatten into owned buffer (except fixed-size scalar arrays which are already contiguous).
    const auto ary = parse_ary(arg.m_pAryData);
    if (const std::size_t elem_sz = fixed_sys_type_size(base_dt); elem_sz != 0u) {
        if (ary.count == 0u || ary.data == nullptr) {
            return true;
        }
        if (ary.count > (std::numeric_limits<std::size_t>::max)() / elem_sz) {
            return false;
        }
        out.ptr = ary.data;
        out.len = ary.count * elem_sz;
        return true;
    }

    const bool ok = serialize_arg_to_bytes(arg, self_lib_id, [&](const std::uint8_t* p, std::size_t n) -> bool {
        if (n > 0u) {
            out.owned.insert(out.owned.end(), p, p + n);
        }
        return true;
    });
    if (!ok) {
        return false;
    }
    out.ptr = out.owned.data();
    out.len = out.owned.size();
    return true;
}

// ============================================================================
// Cross-Platform File I/O (UTF-8 / ACP path conversion on Windows, fopen on Linux)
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

template <bool IsString>
[[nodiscard]] bool read_from_file_impl(RapidBuffer<IsString>& obj, const char* path) {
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

template <bool IsString>
[[nodiscard]] bool write_to_file_impl(const RapidBuffer<IsString>& obj, const char* path) noexcept {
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

// ============================================================================
// Trim & Fullwidth/Halfwidth Space Helpers (ONLY ASCII ' ' + fullwidth space!)
// ============================================================================
[[nodiscard]] bool is_fullwidth_space_at(const std::uint8_t* p, std::size_t rem, bool utf8) noexcept {
    if (utf8) {
        return rem >= 3u && p[0] == 0xE3u && p[1] == 0x80u && p[2] == 0x80u;
    }
    return rem >= 2u && p[0] == 0xA1u && p[1] == 0xA1u;
}

} // namespace

// ============================================================================
// RapidString Commands (29 commands)
// ============================================================================

void cmd_StrObj_Constructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        std::memset(raw, 0, kObjStorageBytes);
        auto* obj = new (std::nothrow) RapidStringObj();
        write_slot_ptr(raw, obj);
    } catch (...) {
    }
}

void cmd_StrObj_CopyConstructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* dst_raw = get_self_raw(args, argc);
        if (dst_raw == nullptr) {
            return;
        }
        void* src_raw = (argc >= 2) ? args[1].m_pCompoundData : nullptr;
        if (dst_raw == src_raw && read_slot_ptr<RapidStringObj>(dst_raw) != nullptr) {
            return;
        }
        const auto* src = read_slot_ptr<RapidStringObj>(src_raw);

        std::memset(dst_raw, 0, kObjStorageBytes);
        auto* dst = new (std::nothrow) RapidStringObj();
        if (dst != nullptr && src != nullptr && src->len > 0 && src->data != nullptr) {
            (void)dst->append_bytes(src->data, static_cast<std::size_t>(src->len));
        }
        write_slot_ptr(dst_raw, dst);
    } catch (...) {
    }
}

void cmd_StrObj_Destructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        auto* obj = read_slot_ptr<RapidStringObj>(raw);
        if (obj != nullptr) {
            delete obj;
            write_slot_ptr<RapidStringObj>(raw, nullptr);
        }
    } catch (...) {
    }
}

void cmd_StrObj_GetLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    const auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj != nullptr) {
        result->m_int = obj->len;
    }
}

void cmd_StrObj_GetText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pText = nullptr;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::int32_t avail = obj->len - idx;
        std::int32_t count = avail;
        if (has_arg(args, argc, 2)) {
            count = args[2].m_int;
            if (count <= 0) {
                return;
            }
            if (count > avail) {
                count = avail;
            }
        }

        result->m_pText = clone_text_or_null(
            reinterpret_cast<const char*>(obj->data + idx),
            static_cast<std::size_t>(count));
    } catch (...) {
        result->m_pText = nullptr;
    }
}

void cmd_StrObj_SetText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);

        // Build into temp only if any argument aliases obj itself; otherwise clear and append directly.
        bool self_ref = false;
        for (std::int32_t i = 1; i < argc; ++i) {
            const abi::data_type_t dt = args[i].m_dtDataType;
            const abi::data_type_t base_dt = dt & ~abi::dt_is_ary;
            if (is_this_lib_type(base_dt, kTypeIndexRapidString, self_lib) ||
                (dt == abi::sdt_text && obj->is_aliased(args[i].m_pText, 1u))) {
                self_ref = true;
                break;
            }
        }

        if (self_ref) {
            RapidStringObj tmp;
            tmp.max_mem_len = obj->max_mem_len;
            bool ok = true;
            for (std::int32_t i = 1; i < argc; ++i) {
                ok = append_arg_to_str(tmp, args[i], self_lib) && ok;
            }
            if (tmp.len > 0) {
                ok = obj->assign_bytes(tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
            } else {
                obj->clear();
            }
            result->m_bool = ok ? 1 : 0;
            return;
        }

        obj->clear();
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = append_arg_to_str(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_EmptyText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    obj->clear();
    result->m_bool = 1;
}

void cmd_StrObj_AppendData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = append_arg_to_str(*obj, args[i], self_lib) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_InsertData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        RapidStringObj tmp;
        tmp.min_mem_len = 256;
        tmp.max_mem_len = obj->max_mem_len;
        bool ok = true;
        for (std::int32_t i = 2; i < argc; ++i) {
            ok = append_arg_to_str(tmp, args[i], self_lib) && ok;
        }
        if (tmp.len > 0) {
            ok = obj->insert_bytes_at(idx, tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_DeleteChars(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || argc < 3) {
        return;
    }

    const std::int32_t count = args[2].m_int;
    if (count == 0) {
        result->m_bool = 1;
        return;
    }

    const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
    if (idx < 0) {
        return;
    }

    const std::int32_t del = (count < 0) ? (obj->len - idx) : count;
    obj->erase_range(idx, del);
    result->m_bool = 1;
}

void cmd_StrObj_Find(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        const char* needle = args[1].m_pText;
        if (needle == nullptr || needle[0] == '\0') {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const bool case_sensitive = has_arg(args, argc, 3) ? (args[3].m_bool != 0) : true;
        const std::size_t nlen = std::strlen(needle);
        const std::size_t hit = find_bytes(
            obj->data, static_cast<std::size_t>(obj->len),
            static_cast<std::size_t>(idx),
            reinterpret_cast<const std::uint8_t*>(needle), nlen,
            case_sensitive);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_StrObj_FindReverse(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        const char* needle = args[1].m_pText;
        if (needle == nullptr || needle[0] == '\0') {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const bool case_sensitive = has_arg(args, argc, 3) ? (args[3].m_bool != 0) : true;
        const std::size_t nlen = std::strlen(needle);
        const std::size_t end_excl = static_cast<std::size_t>(idx) + 1u;
        const std::size_t hit = rfind_bytes(
            obj->data, end_excl,
            reinterpret_cast<const std::uint8_t*>(needle), nlen,
            case_sensitive);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_StrObj_ReplaceText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || argc < 3) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t rep_len = args[2].m_int;
        const char* rep_str = has_arg(args, argc, 3) ? args[3].m_pText : nullptr;
        const std::size_t ins_len = (rep_str != nullptr) ? std::strlen(rep_str) : 0u;

        // Resolve position once before mutating (fixes negative-pos re-resolution bug).
        if (rep_len == 0) {
            if (rep_str == nullptr) {
                result->m_bool = 1;
                return;
            }
            const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
            if (idx < 0) {
                return;
            }
            result->m_bool = obj->insert_bytes_at(idx, rep_str, ins_len) ? 1 : 0;
            return;
        }

        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }
        result->m_bool = obj->replace_range(idx, rep_len, rep_str, ins_len) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_ReplaceSubText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || !has_arg(args, argc, 1)) {
            return;
        }
        const char* old_str = args[1].m_pText;
        if (old_str == nullptr || old_str[0] == '\0') {
            return;
        }

        const char* new_str = has_arg(args, argc, 2) ? args[2].m_pText : nullptr;
        const std::int32_t raw_start = has_arg(args, argc, 3) ? args[3].m_int : 1;
        const std::int32_t max_count = has_arg(args, argc, 4) ? args[4].m_int : -1;
        const bool case_sensitive = has_arg(args, argc, 5) ? (args[5].m_bool != 0) : true;

        if (max_count == 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::span<const std::uint8_t> needle(
            reinterpret_cast<const std::uint8_t*>(old_str), std::strlen(old_str));
        const std::span<const std::uint8_t> rep = (new_str != nullptr)
            ? std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(new_str), std::strlen(new_str))
            : std::span<const std::uint8_t>{};

        result->m_int = replace_sub_impl(*obj, needle, rep, idx, max_count, case_sensitive);
    } catch (...) {
        result->m_int = 0;
    }
}

void cmd_StrObj_SplitText(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pAryData = nullptr;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const std::int32_t max_count = has_arg(args, argc, 2) ? args[2].m_int : -1;
        if (max_count == 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const char* delim = ",";
        if (has_arg(args, argc, 1)) {
            delim = args[1].m_pText;
        }
        const std::size_t dlen = (delim != nullptr) ? std::strlen(delim) : 0u;

        const char* base = (obj->data != nullptr) ? reinterpret_cast<const char*>(obj->data) : "";
        const auto total_len = (obj->len > 0) ? static_cast<std::size_t>(obj->len) : 0u;

        std::vector<std::string_view> slices;
        if (dlen == 0u) {
            slices.emplace_back(base, total_len);
            result->m_pAryData = make_text_ary_slices(slices);
            return;
        }

        std::size_t pos = 0u;
        const auto* u_delim = reinterpret_cast<const std::uint8_t*>(delim);
        for (;;) {
            const std::size_t hit = (pos < total_len)
                ? find_bytes(obj->data, total_len, pos, u_delim, dlen, true)
                : edk::text::npos;
            if (hit == edk::text::npos) {
                slices.emplace_back(base + pos, total_len - pos);
                break;
            }
            slices.emplace_back(base + pos, hit - pos);
            if (max_count > 0 && static_cast<std::int32_t>(slices.size()) >= max_count) {
                break;
            }
            pos = hit + dlen;
            if (pos >= total_len) {
                break;
            }
        }
        result->m_pAryData = make_text_ary_slices(slices);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

void cmd_StrObj_UpperCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
        return;
    }

    const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
    if (idx < 0) {
        return;
    }
    const std::int32_t count = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
    if (count <= 0) {
        return;
    }

    const std::size_t end = static_cast<std::size_t>((std::min)(obj->len - idx, count)) + static_cast<std::size_t>(idx);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t i = static_cast<std::size_t>(idx);
    while (i < end) {
        const std::uint8_t c = obj->data[i];
        if (!utf8 && c >= 0x80u && i + 1u < static_cast<std::size_t>(obj->len)) {
            i += 2u;
            continue;
        }
        if (c >= static_cast<std::uint8_t>('a') && c <= static_cast<std::uint8_t>('z')) {
            obj->data[i] = static_cast<std::uint8_t>(c - 32u);
        }
        ++i;
    }
    result->m_bool = 1;
}

void cmd_StrObj_LowerCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
        return;
    }

    const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
    if (idx < 0) {
        return;
    }
    const std::int32_t count = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
    if (count <= 0) {
        return;
    }

    const std::size_t end = static_cast<std::size_t>((std::min)(obj->len - idx, count)) + static_cast<std::size_t>(idx);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t i = static_cast<std::size_t>(idx);
    while (i < end) {
        const std::uint8_t c = obj->data[i];
        if (!utf8 && c >= 0x80u && i + 1u < static_cast<std::size_t>(obj->len)) {
            i += 2u;
            continue;
        }
        if (c >= static_cast<std::uint8_t>('A') && c <= static_cast<std::uint8_t>('Z')) {
            obj->data[i] = static_cast<std::uint8_t>(c + 32u);
        }
        ++i;
    }
    result->m_bool = 1;
}

void cmd_StrObj_QJCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        if (obj->len <= 0 || obj->data == nullptr) {
            result->m_bool = 1;
            return;
        }

        const auto src_len = static_cast<std::size_t>(obj->len);
        const bool utf8 = edk::os::is_utf8_runtime();
        std::vector<std::uint8_t> out;
        out.reserve(src_len * (utf8 ? 3u : 2u));

        if (utf8) {
            const std::string_view sv(reinterpret_cast<const char*>(obj->data), src_len);
            std::size_t pos = 0u;
            while (pos < sv.size()) {
                const auto b = static_cast<std::uint8_t>(sv[pos]);
                if (b == 0x20u) {
                    out.push_back(0xE3u);
                    out.push_back(0x80u);
                    out.push_back(0x80u);
                    ++pos;
                } else if (b >= 0x21u && b <= 0x7Eu) {
                    // U+FF01..U+FF5E (ALL ASCII 0x21..0x7E including '\', matching original commobj)
                    const char32_t cp = static_cast<char32_t>(b) + 0xFEE0u;
                    out.push_back(static_cast<std::uint8_t>(0xE0u | (cp >> 12)));
                    out.push_back(static_cast<std::uint8_t>(0x80u | ((cp >> 6) & 0x3Fu)));
                    out.push_back(static_cast<std::uint8_t>(0x80u | (cp & 0x3Fu)));
                    ++pos;
                } else {
                    const std::size_t w = edk::text::utf8_char_bytes(sv, pos);
                    out.insert(out.end(), obj->data + pos, obj->data + pos + w);
                    pos += w;
                }
            }
        } else {
            // GBK (CP936): ' ' -> 0xA1 0xA1; 0x21..0x7E -> 0xA3 (b | 0x80); >=0x80 pair preserved
            std::size_t i = 0u;
            while (i < src_len) {
                const std::uint8_t b = obj->data[i];
                if (b >= 0x80u) {
                    out.push_back(b);
                    if (i + 1u < src_len) {
                        out.push_back(obj->data[i + 1u]);
                        i += 2u;
                    } else {
                        ++i;
                    }
                } else if (b == 0x20u) {
                    out.push_back(0xA1u);
                    out.push_back(0xA1u);
                    ++i;
                } else if (b >= 0x21u && b <= 0x7Eu) {
                    out.push_back(0xA3u);
                    out.push_back(static_cast<std::uint8_t>(b | 0x80u));
                    ++i;
                } else {
                    out.push_back(b);
                    ++i;
                }
            }
        }

        result->m_bool = obj->assign_bytes(out.data(), out.size()) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_BJCase(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    // Conversion always shrinks or stays same length -> strictly in-place, zero allocations!
    const auto src_len = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t r = 0u;
    std::size_t w = 0u;

    if (utf8) {
        const std::string_view sv(reinterpret_cast<const char*>(obj->data), src_len);
        while (r < src_len) {
            const std::uint8_t b0 = obj->data[r];
            if (b0 < 0x80u) {
                obj->data[w++] = b0;
                ++r;
                continue;
            }
            if (b0 == 0xE3u && r + 2u < src_len && obj->data[r + 1u] == 0x80u && obj->data[r + 2u] == 0x80u) {
                obj->data[w++] = 0x20u;
                r += 3u;
                continue;
            }
            if (b0 == 0xEFu && r + 2u < src_len) {
                const std::uint8_t b1 = obj->data[r + 1u];
                const std::uint8_t b2 = obj->data[r + 2u];
                if ((b1 & 0xC0u) == 0x80u && (b2 & 0xC0u) == 0x80u) {
                    const char32_t cp =
                        (static_cast<char32_t>(b0 & 0x0Fu) << 12) |
                        (static_cast<char32_t>(b1 & 0x3Fu) << 6) |
                        static_cast<char32_t>(b2 & 0x3Fu);
                    if (cp >= 0xFF01u && cp <= 0xFF5Eu) {
                        obj->data[w++] = static_cast<std::uint8_t>(cp - 0xFEE0u);
                        r += 3u;
                        continue;
                    }
                }
            }
            const std::size_t cw = edk::text::utf8_char_bytes(sv, r);
            if (w != r) {
                std::memmove(obj->data + w, obj->data + r, cw);
            }
            w += cw;
            r += cw;
        }
    } else {
        // GBK (CP936): 0xA1 0xA1 -> ' '; 0xA3 0xA1..0xFE -> (b1 & 0x7F); other pairs preserved
        while (r < src_len) {
            const std::uint8_t b0 = obj->data[r];
            if (b0 >= 0x80u && r + 1u < src_len) {
                const std::uint8_t b1 = obj->data[r + 1u];
                if (b0 == 0xA1u && b1 == 0xA1u) {
                    obj->data[w++] = 0x20u;
                } else if (b0 == 0xA3u && b1 >= 0xA1u && b1 <= 0xFEu) {
                    obj->data[w++] = static_cast<std::uint8_t>(b1 & 0x7Fu);
                } else {
                    obj->data[w++] = b0;
                    obj->data[w++] = b1;
                }
                r += 2u;
            } else {
                obj->data[w++] = b0;
                ++r;
            }
        }
    }

    obj->len = static_cast<std::int32_t>(w);
    obj->data[w] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_TrimLeft(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    const std::size_t fw_len = utf8 ? 3u : 2u;
    std::size_t pos = 0u;
    while (pos < total) {
        if (obj->data[pos] == 0x20u) {
            ++pos;
        } else if (is_fullwidth_space_at(obj->data + pos, total - pos, utf8)) {
            pos += fw_len;
        } else {
            break;
        }
    }
    if (pos > 0u) {
        obj->erase_range(0, static_cast<std::int32_t>(pos));
    }
    result->m_bool = 1;
}

void cmd_StrObj_TrimRight(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t end = total;

    if (utf8) {
        while (end > 0u) {
            if (obj->data[end - 1u] == 0x20u) {
                --end;
            } else if (end >= 3u && is_fullwidth_space_at(obj->data + end - 3u, 3u, true)) {
                end -= 3u;
            } else {
                break;
            }
        }
    } else {
        // Scan forward to track last non-space char boundary (GBK trail byte can be 0xA1).
        std::size_t i = 0u;
        std::size_t last_non_space = 0u;
        while (i < total) {
            if (obj->data[i] == 0x20u) {
                ++i;
            } else if (is_fullwidth_space_at(obj->data + i, total - i, false)) {
                i += 2u;
            } else if (obj->data[i] >= 0x80u && i + 1u < total) {
                i += 2u;
                last_non_space = i;
            } else {
                ++i;
                last_non_space = i;
            }
        }
        end = last_non_space;
    }

    obj->len = static_cast<std::int32_t>(end);
    obj->data[end] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_Trim(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    cmd_StrObj_TrimRight(result, argc, args);
    if (result->m_bool != 0) {
        cmd_StrObj_TrimLeft(result, argc, args);
    }
}

void cmd_StrObj_TrimAll(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->len <= 0 || obj->data == nullptr) {
        result->m_bool = 1;
        return;
    }

    const auto total = static_cast<std::size_t>(obj->len);
    const bool utf8 = edk::os::is_utf8_runtime();
    std::size_t r = 0u;
    std::size_t w = 0u;

    if (utf8) {
        while (r < total) {
            if (obj->data[r] == 0x20u) {
                ++r;
            } else if (is_fullwidth_space_at(obj->data + r, total - r, true)) {
                r += 3u;
            } else {
                obj->data[w++] = obj->data[r++];
            }
        }
    } else {
        while (r < total) {
            const std::uint8_t b = obj->data[r];
            if (b == 0x20u) {
                ++r;
            } else if (is_fullwidth_space_at(obj->data + r, total - r, false)) {
                r += 2u;
            } else if (b >= 0x80u && r + 1u < total) {
                obj->data[w++] = b;
                obj->data[w++] = obj->data[r + 1u];
                r += 2u;
            } else {
                obj->data[w++] = b;
                ++r;
            }
        }
    }

    obj->len = static_cast<std::int32_t>(w);
    obj->data[w] = 0u;
    result->m_bool = 1;
}

void cmd_StrObj_ReadFromFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = read_from_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_WriteToFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        const auto* obj = get_self_obj<RapidStringObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = write_to_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_StrObj_GetBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_uintptr = 0u;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }

    const std::int32_t req = has_arg(args, argc, 1) ? args[1].m_int : obj->len;
    if (req < 0) {
        return;
    }
    if (!obj->ensure_capacity(static_cast<std::size_t>(req), true)) {
        return;
    }
    result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
}

void cmd_StrObj_ReleaseBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (obj->data == nullptr) {
        obj->len = 0;
    } else {
        obj->data[obj->cap] = 0u;
        obj->len = static_cast<std::int32_t>(
            bounded_strlen(reinterpret_cast<const char*>(obj->data), obj->cap));
    }
    result->m_bool = 1;
}

void cmd_StrObj_SetMemLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    const std::int32_t new_min = has_arg(args, argc, 1) ? args[1].m_int : obj->min_mem_len;
    const std::int32_t new_max = has_arg(args, argc, 2) ? args[2].m_int : obj->max_mem_len;
    result->m_bool = obj->set_mem_length(new_min, new_max) ? 1 : 0;
}

void cmd_StrObj_SetMemGrowSize(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidStringObj>(args, argc);
    if (obj == nullptr || argc < 2) {
        return;
    }
    result->m_bool = obj->set_grow_size(args[1].m_int) ? 1 : 0;
}

// ============================================================================
// RapidBinary Commands (22 commands)
// ============================================================================

void cmd_BinObj_Constructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        std::memset(raw, 0, kObjStorageBytes);
        auto* obj = new (std::nothrow) RapidBinaryObj();
        write_slot_ptr(raw, obj);
    } catch (...) {
    }
}

void cmd_BinObj_CopyConstructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* dst_raw = get_self_raw(args, argc);
        if (dst_raw == nullptr) {
            return;
        }
        void* src_raw = (argc >= 2) ? args[1].m_pCompoundData : nullptr;
        if (dst_raw == src_raw && read_slot_ptr<RapidBinaryObj>(dst_raw) != nullptr) {
            return;
        }
        const auto* src = read_slot_ptr<RapidBinaryObj>(src_raw);

        std::memset(dst_raw, 0, kObjStorageBytes);
        auto* dst = new (std::nothrow) RapidBinaryObj();
        if (dst != nullptr && src != nullptr && src->len > 0 && src->data != nullptr) {
            (void)dst->append_bytes(src->data, static_cast<std::size_t>(src->len));
        }
        write_slot_ptr(dst_raw, dst);
    } catch (...) {
    }
}

void cmd_BinObj_Destructor(abi::mdata_inf*, std::int32_t argc, abi::mdata_inf* args) noexcept {
    try {
        void* raw = get_self_raw(args, argc);
        if (raw == nullptr) {
            return;
        }
        auto* obj = read_slot_ptr<RapidBinaryObj>(raw);
        if (obj != nullptr) {
            delete obj;
            write_slot_ptr<RapidBinaryObj>(raw, nullptr);
        }
    } catch (...) {
    }
}

void cmd_BinObj_GetLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj != nullptr) {
        result->m_int = obj->len;
    }
}

void cmd_BinObj_GetData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pBin = nullptr;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::int32_t avail = obj->len - idx;
        std::int32_t out_len = avail;
        if (has_arg(args, argc, 2)) {
            const std::int32_t req = args[2].m_int;
            // Exact parity with original commobj.obj: only 0 <= req <= avail overrides avail
            // (req < 0 leaves out_len == avail; req == 0 returns nullptr).
            if (req >= 0 && req <= avail) {
                out_len = req;
            }
        }
        if (out_len <= 0) {
            return;
        }
        result->m_pBin = clone_bin_or_null(obj->data + idx, static_cast<std::size_t>(out_len));
    } catch (...) {
        result->m_pBin = nullptr;
    }
}

void cmd_BinObj_SetData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);

        bool self_ref = false;
        for (std::int32_t i = 1; i < argc; ++i) {
            const abi::data_type_t dt = args[i].m_dtDataType;
            const abi::data_type_t base_dt = dt & ~abi::dt_is_ary;
            if (is_this_lib_type(base_dt, kTypeIndexRapidBinary, self_lib) ||
                (dt == abi::sdt_text && obj->is_aliased(args[i].m_pText, 1u))) {
                self_ref = true;
                break;
            }
        }

        if (self_ref) {
            RapidBinaryObj tmp;
            tmp.max_mem_len = obj->max_mem_len;
            bool ok = true;
            for (std::int32_t i = 1; i < argc; ++i) {
                ok = serialize_arg_to_bytes(args[i], self_lib, [&](const std::uint8_t* p, std::size_t n) {
                    return tmp.append_bytes(p, n);
                }) && ok;
            }
            if (tmp.len > 0) {
                ok = obj->assign_bytes(tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
            } else {
                obj->clear();
            }
            result->m_bool = ok ? 1 : 0;
            return;
        }

        obj->clear();
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = serialize_arg_to_bytes(args[i], self_lib, [&](const std::uint8_t* p, std::size_t n) {
                return obj->append_bytes(p, n);
            }) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_Empty(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    obj->clear();
    result->m_bool = 1;
}

void cmd_BinObj_AppendData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            return;
        }
        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        bool ok = true;
        for (std::int32_t i = 1; i < argc; ++i) {
            ok = serialize_arg_to_bytes(args[i], self_lib, [&](const std::uint8_t* p, std::size_t n) {
                return obj->append_bytes(p, n);
            }) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_InsertData(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 2) {
            return;
        }

        const std::int32_t raw_pos = has_arg(args, argc, 1) ? args[1].m_int : 1;
        const std::int32_t idx = resolve_insert_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        RapidBinaryObj tmp;
        tmp.min_mem_len = 256;
        tmp.max_mem_len = obj->max_mem_len;
        bool ok = true;
        for (std::int32_t i = 2; i < argc; ++i) {
            ok = serialize_arg_to_bytes(args[i], self_lib, [&](const std::uint8_t* p, std::size_t n) {
                return tmp.append_bytes(p, n);
            }) && ok;
        }
        if (tmp.len > 0) {
            ok = obj->insert_bytes_at(idx, tmp.data, static_cast<std::size_t>(tmp.len)) && ok;
        }
        result->m_bool = ok ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_DeleteBytes(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr || argc < 3) {
        return;
    }

    const std::int32_t count = args[2].m_int;
    if (count == 0) {
        result->m_bool = 1;
        return;
    }
    if (count < 0) {
        return;
    }

    const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(args[1].m_int));
    if (idx < 0) {
        return;
    }
    obj->erase_range(idx, count);
    result->m_bool = 1;
}

void cmd_BinObj_GetByte(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_byte = 0u;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 2) {
            return;
        }

        const std::int32_t raw_pos = args[1].m_int;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_pos));
        if (idx < 0 || obj->data == nullptr) {
            char msg_u8[256];
            std::snprintf(
                msg_u8, sizeof(msg_u8),
                "快速文本对象.取字节() 访问越界，不存在该字节！索引值为%d，总字节数为%d。",
                static_cast<int>(raw_pos),
                static_cast<int>(obj->len));
#ifdef _WIN32
            if (!edk::os::is_utf8_runtime()) {
                const auto u16 = edk::text::u8_to_u16(msg_u8);
                const std::wstring wmsg(u16.begin(), u16.end());
                const std::string acp_msg = edk::os::from_wide(wmsg);
                edk::host::report_error(acp_msg.empty() ? msg_u8 : acp_msg.c_str());
            } else {
                edk::host::report_error(msg_u8);
            }
#else
            edk::host::report_error(msg_u8);
#endif
            return;
        }

        result->m_byte = obj->data[idx];
    } catch (...) {
        result->m_byte = 0u;
    }
}

void cmd_BinObj_Find(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : 1;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], get_self_lib_id(args, argc), needle) || needle.len == 0u) {
            return;
        }

        const std::size_t hit = find_bytes(
            obj->data, static_cast<std::size_t>(obj->len),
            static_cast<std::size_t>(idx),
            needle.ptr, needle.len, true);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_BinObj_FindReverse(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = -1;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || obj->data == nullptr || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 2) ? args[2].m_int : obj->len;
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], get_self_lib_id(args, argc), needle) || needle.len == 0u) {
            return;
        }

        const std::size_t end_excl = static_cast<std::size_t>(idx) + 1u;
        const std::size_t hit = rfind_bytes(obj->data, end_excl, needle.ptr, needle.len, true);
        if (hit != edk::text::npos) {
            result->m_int = static_cast<std::int32_t>(hit) + 1;
        }
    } catch (...) {
        result->m_int = -1;
    }
}

void cmd_BinObj_ReplaceBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || argc < 3) {
            return;
        }

        const std::int32_t rep_len = args[2].m_int;
        if (rep_len <= 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(args[1].m_int));
        if (idx < 0) {
            return;
        }

        if (!has_arg(args, argc, 3)) {
            obj->erase_range(idx, rep_len);
            result->m_bool = 1;
            return;
        }

        ExtractedBytes rep;
        if (!extract_single_arg_bytes(args[3], get_self_lib_id(args, argc), rep)) {
            return;
        }
        if (rep.len == 0u) {
            obj->erase_range(idx, rep_len);
            result->m_bool = 1;
            return;
        }

        result->m_bool = obj->replace_range(idx, rep_len, rep.ptr, rep.len) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_ReplaceSubBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_int = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || obj->len <= 0 || !has_arg(args, argc, 1)) {
            return;
        }

        const std::int32_t raw_start = has_arg(args, argc, 3) ? args[3].m_int : 1;
        const std::int32_t max_count = has_arg(args, argc, 4) ? args[4].m_int : -1;
        if (max_count == 0) {
            return;
        }
        const std::int32_t idx = resolve_index(obj->len, adjust_e_pos(raw_start));
        if (idx < 0) {
            return;
        }

        const std::uint16_t self_lib = get_self_lib_id(args, argc);
        ExtractedBytes needle;
        if (!extract_single_arg_bytes(args[1], self_lib, needle) || needle.len == 0u) {
            return;
        }

        ExtractedBytes rep;
        if (has_arg(args, argc, 2)) {
            if (!extract_single_arg_bytes(args[2], self_lib, rep)) {
                return;
            }
        }

        result->m_int = replace_sub_impl(*obj, needle.span(), rep.span(), idx, max_count, true);
    } catch (...) {
        result->m_int = 0;
    }
}

void cmd_BinObj_SplitBin(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_pAryData = nullptr;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        const std::int32_t max_count = has_arg(args, argc, 2) ? args[2].m_int : -1;
        if (max_count == 0) {
            result->m_pAryData = edk::make_empty_ary();
            return;
        }

        static constexpr std::uint8_t kDefaultDelim = 0x00u;
        std::span<const std::uint8_t> delim(&kDefaultDelim, 1u);
        if (has_arg(args, argc, 1)) {
            delim = edk::bin_to_span(args[1].m_pBin);
        }

        const auto total_len = (obj->len > 0) ? static_cast<std::size_t>(obj->len) : 0u;
        std::vector<std::span<const std::uint8_t>> slices;

        if (delim.empty()) {
            slices.emplace_back(obj->data, total_len);
            result->m_pAryData = make_bin_ary_slices(slices);
            return;
        }

        std::size_t pos = 0u;
        for (;;) {
            const std::size_t hit = (pos < total_len)
                ? find_bytes(obj->data, total_len, pos, delim.data(), delim.size(), true)
                : edk::text::npos;
            if (hit == edk::text::npos) {
                slices.emplace_back(obj->data ? (obj->data + pos) : nullptr, total_len - pos);
                break;
            }
            slices.emplace_back(obj->data + pos, hit - pos);
            if (max_count > 0 && static_cast<std::int32_t>(slices.size()) >= max_count) {
                break;
            }
            pos = hit + delim.size();
            if (pos >= total_len) {
                break;
            }
        }
        result->m_pAryData = make_bin_ary_slices(slices);
    } catch (...) {
        result->m_pAryData = edk::make_empty_ary();
    }
}

void cmd_BinObj_ReadFromFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = read_from_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_WriteToFile(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    try {
        const auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
        if (obj == nullptr || !has_arg(args, argc, 1)) {
            return;
        }
        result->m_bool = write_to_file_impl(*obj, args[1].m_pText) ? 1 : 0;
    } catch (...) {
        result->m_bool = 0;
    }
}

void cmd_BinObj_GetBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_uintptr = 0u;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }

    const std::int32_t req = has_arg(args, argc, 1) ? args[1].m_int : obj->len;
    if (req < 0) {
        return;
    }
    if (req == 0) {
        result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
        return;
    }
    if (!obj->ensure_capacity(static_cast<std::size_t>(req), true)) {
        return;
    }
    result->m_uintptr = reinterpret_cast<std::uintptr_t>(obj->data);
}

void cmd_BinObj_ReleaseBuffer(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    if (has_arg(args, argc, 1)) {
        const std::int32_t n = args[1].m_int;
        if (n <= 0 || obj->data == nullptr) {
            obj->len = 0;
        } else {
            obj->len = static_cast<std::int32_t>((std::min)(static_cast<std::size_t>(n), obj->cap));
        }
    }
    result->m_bool = 1;
}

void cmd_BinObj_SetMemLength(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr) {
        return;
    }
    const std::int32_t new_min = has_arg(args, argc, 1) ? args[1].m_int : obj->min_mem_len;
    const std::int32_t new_max = has_arg(args, argc, 2) ? args[2].m_int : obj->max_mem_len;
    result->m_bool = obj->set_mem_length(new_min, new_max) ? 1 : 0;
}

void cmd_BinObj_SetMemGrowSize(abi::mdata_inf* result, std::int32_t argc, abi::mdata_inf* args) noexcept {
    if (result == nullptr) {
        return;
    }
    result->m_bool = 0;
    auto* obj = get_self_obj<RapidBinaryObj>(args, argc);
    if (obj == nullptr || argc < 2) {
        return;
    }
    result->m_bool = obj->set_grow_size(args[1].m_int) ? 1 : 0;
}

} // namespace edk_lib::commobj_lib
