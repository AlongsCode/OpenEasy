#include "library.hpp"
#include "commobj_internal.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <vector>

namespace commobj_detail {

namespace {

namespace abi = edk::abi;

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
// RapidString Scalar Formatting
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

} // namespace

bool append_arg_to_str(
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

bool append_arg_to_bin(
    RapidBinaryObj& dst,
    const abi::mdata_inf& arg,
    std::uint16_t self_lib_id)
{
    return serialize_arg_to_bytes(arg, self_lib_id, [&](const std::uint8_t* p, std::size_t n) {
        return dst.append_bytes(p, n);
    });
}

bool extract_single_arg_bytes(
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

} // namespace commobj_detail
