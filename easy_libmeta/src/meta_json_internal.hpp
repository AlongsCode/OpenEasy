#pragma once

// lib.meta.json v2 JSONC 解析与序列化模块内部共享辅助函数与子段解析声明。

#include <easy_libmeta/meta_json_io.hpp>

#include <yyjson.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace easy_libmeta::detail {

inline constexpr yyjson_read_flag kJsoncReadFlags =
    YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS | YYJSON_READ_ALLOW_BOM;

inline bool fail(std::string* err, std::string msg) {
    if (err) *err = std::move(msg);
    return false;
}

[[nodiscard]] inline bool ascii_iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned char ca = static_cast<unsigned char>(a[i]);
        unsigned char cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

[[nodiscard]] inline std::string format_double_bits_hex(double v) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::uint64_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    std::string out(18, '0');
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        out[static_cast<std::size_t>(2 + i)] = kHex[(bits >> shift) & 0x0Full];
    }
    return out;
}

[[nodiscard]] inline bool parse_hex_u64(std::string_view text, std::uint64_t& bits_out) noexcept {
    if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
        text.remove_prefix(2);
    }
    if (text.empty() || text.size() > 16) return false;
    std::uint64_t val = 0;
    for (char c : text) {
        std::uint64_t digit = 0;
        if (c >= '0' && c <= '9') digit = static_cast<std::uint64_t>(c - '0');
        else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint64_t>(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint64_t>(c - 'A' + 10);
        else return false;
        val = (val << 4u) | digit;
    }
    bits_out = val;
    return true;
}

[[nodiscard]] inline std::string format_u64_hex_fixed(std::uint64_t bits) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(18, '0');
    out[0] = '0';
    out[1] = 'x';
    for (int i = 0; i < 16; ++i) {
        const unsigned shift = static_cast<unsigned>((15 - i) * 4);
        out[static_cast<std::size_t>(2 + i)] = kHex[(bits >> shift) & 0x0Full];
    }
    return out;
}

[[nodiscard]] inline std::string_view get_sv(yyjson_val* v) noexcept {
    if (!v || !yyjson_is_str(v)) return {};
    return std::string_view(yyjson_get_str(v), yyjson_get_len(v));
}

inline bool read_opt_string(yyjson_val* obj, const char* key, std::string& out, std::string* err,
                            std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_str(v)) {
        return fail(err, std::string(ctx) + "." + key + " must be a string");
    }
    out.assign(yyjson_get_str(v), yyjson_get_len(v));
    return true;
}

inline bool read_opt_bool(yyjson_val* obj, const char* key, bool& out, std::string* err,
                          std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    if (!yyjson_is_bool(v)) {
        return fail(err, std::string(ctx) + "." + key + " must be a boolean");
    }
    out = yyjson_get_bool(v);
    return true;
}

inline bool read_i64_val(yyjson_val* v, std::int64_t& out) noexcept {
    if (!v || !yyjson_is_int(v)) return false;
    if (yyjson_is_sint(v)) {
        out = yyjson_get_sint(v);
        return true;
    }
    const std::uint64_t u = yyjson_get_uint(v);
    if (u > static_cast<std::uint64_t>((std::numeric_limits<std::int64_t>::max)())) {
        return false;
    }
    out = static_cast<std::int64_t>(u);
    return true;
}

inline bool read_u64_val(yyjson_val* v, std::uint64_t& out) noexcept {
    if (!v || !yyjson_is_uint(v)) return false;
    out = yyjson_get_uint(v);
    return true;
}

template <typename IntT>
bool read_opt_signed(yyjson_val* obj, const char* key, IntT& out, std::string* err,
                     std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    std::int64_t raw = 0;
    if (!read_i64_val(v, raw)) {
        return fail(err, std::string(ctx) + "." + key + " must be an integer within range");
    }
    if constexpr (sizeof(IntT) < sizeof(std::int64_t)) {
        if (raw < static_cast<std::int64_t>((std::numeric_limits<IntT>::min)()) ||
            raw > static_cast<std::int64_t>((std::numeric_limits<IntT>::max)())) {
            return fail(err, std::string(ctx) + "." + key + " must be an integer within range");
        }
    }
    out = static_cast<IntT>(raw);
    return true;
}

template <typename UIntT>
bool read_opt_unsigned(yyjson_val* obj, const char* key, UIntT& out, std::string* err,
                       std::string_view ctx) {
    yyjson_val* v = yyjson_obj_get(obj, key);
    if (!v || yyjson_is_null(v)) return true;
    std::uint64_t raw = 0;
    if (!read_u64_val(v, raw)) {
        return fail(err, std::string(ctx) + "." + key + " must be an unsigned integer within range");
    }
    if constexpr (sizeof(UIntT) < sizeof(std::uint64_t)) {
        if (raw > static_cast<std::uint64_t>((std::numeric_limits<UIntT>::max)())) {
            return fail(err, std::string(ctx) + "." + key + " must be an unsigned integer within range");
        }
    }
    out = static_cast<UIntT>(raw);
    return true;
}

bool read_string_array(yyjson_val* arr, std::vector<std::string>& out, std::string* err,
                       std::string_view ctx);

bool read_typed_default(yyjson_val* v, std::optional<TypedDefault>& out, std::string* err,
                        std::string_view ctx);

bool check_dense_index(yyjson_val* obj, std::size_t expected, std::int32_t& out_index,
                       std::string* err, std::string_view ctx);

bool parse_arch_overrides(yyjson_val* v, std::map<std::string, ArchOverride>& out,
                          std::string* err);

bool parse_ide_contributes(yyjson_val* v, IdeContributes& out, std::string* err);

} // namespace easy_libmeta::detail
