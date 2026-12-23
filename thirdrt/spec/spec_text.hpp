#pragma once

#include "library.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace edk_lib::spec {

namespace text_detail {

[[nodiscard]] inline std::string localized_literal(
    [[maybe_unused]] std::wstring_view wide_win,
    [[maybe_unused]] std::string_view utf8_posix) {
#ifdef _WIN32
    return edk::os::from_wide(wide_win);
#else
    return std::string(utf8_posix);
#endif
}

[[nodiscard]] inline std::size_t next_char_step(std::string_view s, std::size_t pos) noexcept {
    if (pos >= s.size()) {
        return 0;
    }
    if (edk::os::is_utf8_runtime()) {
        return edk::text::utf8_char_bytes(s, pos);
    }
#ifdef _WIN32
    const auto cp = edk::os::runtime_code_page();
    const auto b0 = static_cast<std::uint8_t>(s[pos]);
    if (cp == 936u) {
        if (b0 >= 0x81u && b0 <= 0xFEu && pos + 1 < s.size()) {
            const auto b1 = static_cast<std::uint8_t>(s[pos + 1]);
            if (b1 >= 0x40u && b1 <= 0xFEu && b1 != 0x7Fu) {
                return 2;
            }
        }
        return 1;
    }
    if (pos + 1 < s.size() && ::IsDBCSLeadByteEx(cp, b0) != 0) {
        return 2;
    }
#endif
    return 1;
}

// Original spec.fne caps each GetText property at 10 bytes in GBK (10 ASCII chars or 5 Chinese chars).
// In UTF-8 hosts (CP65001 / Linux), count ASCII as 1 and multi-byte codepoints as 2 so the documented
// "10 characters (or 5 Chinese characters)" rule behaves identically across GBK and UTF-8.
[[nodiscard]] inline std::size_t measure_marker_width(std::string_view sv) noexcept {
    if (!edk::os::is_utf8_runtime()) {
        return sv.size();
    }
    std::size_t width = 0;
    std::size_t pos = 0;
    while (pos < sv.size()) {
        const std::size_t step = edk::text::utf8_char_bytes(sv, pos);
        width += (step > 1) ? 2u : 1u;
        pos += (step > 0) ? step : 1u;
    }
    return width;
}

[[nodiscard]] inline std::string replace_all_boundary_safe(
    std::string_view text, std::string_view from, std::string_view to) {
    if (from.empty() || text.empty()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size());
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (pos + from.size() <= text.size() &&
            text.compare(pos, from.size(), from) == 0) {
            out.append(to);
            pos += from.size();
        } else {
            const std::size_t step = next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
    }
    return out;
}

[[nodiscard]] inline std::string replace_alternating_boundary_safe(
    std::string_view text,
    std::string_view marker,
    std::string_view left_rep,
    std::string_view right_rep) {
    if (marker.empty() || text.empty()) {
        return std::string(text);
    }
    std::string out;
    out.reserve(text.size() + 16);
    bool use_left = true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (pos + marker.size() <= text.size() &&
            text.compare(pos, marker.size(), marker) == 0) {
            out.append(use_left ? left_rep : right_rep);
            use_left = !use_left;
            pos += marker.size();
        } else {
            const std::size_t step = next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
    }
    return out;
}

inline void append_printf_float(std::string& out, double val) {
    char buf[128];
    const int n = std::snprintf(buf, sizeof(buf), "%f", val);
    if (n <= 0) {
        return;
    }
    if (static_cast<std::size_t>(n) < sizeof(buf)) {
        out.append(buf, static_cast<std::size_t>(n));
        return;
    }
    std::string dyn(static_cast<std::size_t>(n), '\0');
    std::snprintf(dyn.data(), dyn.size() + 1, "%f", val);
    out.append(dyn);
}

inline void append_signed_int(std::string& out, std::int64_t val) {
    char buf[32];
    const int n = std::snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(val));
    if (n > 0) {
        out.append(buf, static_cast<std::size_t>(n));
    }
}

inline void append_unsigned_int(std::string& out, std::uint64_t val) {
    char buf[32];
    const int n = std::snprintf(buf, sizeof(buf), "%llu", static_cast<unsigned long long>(val));
    if (n > 0) {
        out.append(buf, static_cast<std::size_t>(n));
    }
}

struct civil_date {
    std::int64_t year = 1899;
    int month = 12;
    int day = 30;
};

// Proleptic Gregorian civil_from_days (Howard Hinnant's algorithm); days_since_unix_epoch = days since 1970-01-01.
[[nodiscard]] inline civil_date civil_from_unix_days(std::int64_t z) noexcept {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const std::uint64_t doe = static_cast<std::uint64_t>(z - era * 146097);
    const std::uint64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const std::uint64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const std::uint64_t mp = (5 * doy + 2) / 153;
    const std::uint64_t d = doy - (153 * mp + 2) / 5 + 1;
    const std::uint64_t m = mp < 10 ? mp + 3 : mp - 9;
    y += (m <= 2) ? 1 : 0;
    return {y, static_cast<int>(m), static_cast<int>(d)};
}

// Matches krnln.fne 时间到文本(dt, 1) byte-for-byte without depending on oleaut32.dll or krnln.fne.
[[nodiscard]] inline std::string format_ole_date(double date) {
    constexpr double kMinOleDate = -657434.0; // 100-01-01
    constexpr double kMaxOleDate = 2958465.0; // 9999-12-31
    constexpr std::int64_t kOleToUnixEpochDays = 25569; // 1970-01-01 - 1899-12-30

    civil_date cd{};
    int hour = 0;
    int minute = 0;
    int second = 0;

    if (std::isnan(date) || date >= kMaxOleDate) {
        cd = {9999, 12, 31};
    } else if (date <= kMinOleDate) {
        cd = {100, 1, 1};
    } else {
        const double abs_d = std::fabs(date) + (0.5 / 86400.0);
        const double whole = std::floor(abs_d);
        const double frac = abs_d - whole;
        const std::int64_t ole_days =
            (date < 0.0) ? -static_cast<std::int64_t>(whole) : static_cast<std::int64_t>(whole);
        if (ole_days >= static_cast<std::int64_t>(kMaxOleDate)) {
            cd = {9999, 12, 31};
        } else if (ole_days <= static_cast<std::int64_t>(kMinOleDate)) {
            cd = {100, 1, 1};
        } else {
            cd = civil_from_unix_days(ole_days - kOleToUnixEpochDays);
            std::int64_t total_sec = static_cast<std::int64_t>(frac * 86400.0);
            if (total_sec < 0) {
                total_sec = 0;
            } else if (total_sec >= 86400) {
                total_sec = 86399;
            }
            hour = static_cast<int>(total_sec / 3600);
            minute = static_cast<int>((total_sec % 3600) / 60);
            second = static_cast<int>(total_sec % 60);
        }
    }

    std::string out;
    out.reserve(40);
    append_signed_int(out, cd.year);
    out += localized_literal(L"年", "年");
    append_signed_int(out, cd.month);
    out += localized_literal(L"月", "月");
    append_signed_int(out, cd.day);
    out += localized_literal(L"日", "日");

    if (second != 0) {
        append_signed_int(out, hour);
        out += localized_literal(L"时", "时");
        append_signed_int(out, minute);
        out += localized_literal(L"分", "分");
        append_signed_int(out, second);
        out += localized_literal(L"秒", "秒");
    } else if (minute != 0) {
        append_signed_int(out, hour);
        out += localized_literal(L"时", "时");
        append_signed_int(out, minute);
        out += localized_literal(L"分", "分");
    } else if (hour != 0) {
        append_signed_int(out, hour);
        out += localized_literal(L"时", "时");
    }
    return out;
}

[[nodiscard]] inline std::size_t array_total_count(const void* raw) noexcept {
    if (!raw) {
        return 0u;
    }
    const auto* hdr = static_cast<const std::int32_t*>(raw);
    const std::int32_t ndims = hdr[0];
    if (ndims <= 0 || ndims > 64) {
        return 0u;
    }
    std::size_t total = 1u;
    for (std::int32_t d = 0; d < ndims; ++d) {
        const std::int32_t dim_len = hdr[1 + d];
        if (dim_len <= 0) {
            return 0u;
        }
        const auto u_dim = static_cast<std::size_t>(dim_len);
        if (total > (std::numeric_limits<std::size_t>::max)() / u_dim) {
            return 0u;
        }
        total *= u_dim;
    }
    return total;
}

struct array_layout {
    const std::uint8_t* data = nullptr;
    std::vector<std::int32_t> dims;
    std::size_t total = 0;
    bool valid = false;
};

[[nodiscard]] inline array_layout inspect_array(const void* raw) {
    array_layout layout{};
    if (!raw) {
        return layout;
    }
    const auto* hdr = static_cast<const std::int32_t*>(raw);
    const std::int32_t ndims = hdr[0];
    if (ndims <= 0 || ndims > 64) {
        return layout;
    }
    layout.dims.reserve(static_cast<std::size_t>(ndims));
    std::size_t total = 1;
    bool overflow_or_empty = false;
    for (std::int32_t d = 0; d < ndims; ++d) {
        const std::int32_t dim_len = hdr[1 + d];
        layout.dims.push_back(dim_len);
        if (dim_len <= 0) {
            overflow_or_empty = true;
            total = 0;
        } else if (!overflow_or_empty) {
            const auto u_dim = static_cast<std::size_t>(dim_len);
            if (total > (std::numeric_limits<std::size_t>::max)() / u_dim) {
                overflow_or_empty = true;
                total = 0;
            } else {
                total *= u_dim;
            }
        }
    }
    layout.data = reinterpret_cast<const std::uint8_t*>(hdr + 1 + ndims);
    layout.total = total;
    layout.valid = true;
    return layout;
}

inline void append_bin_text(std::string& out, const edk::abi::byte_t* raw_bin) {
    out += localized_literal(L"字节集:", "字节集:");
    if (!raw_bin) {
        out += "0{}";
        return;
    }
    std::int32_t len = 0;
    std::memcpy(&len, raw_bin + sizeof(std::int32_t), sizeof(len));
    if (len <= 0) {
        out += "0{}";
        return;
    }
    append_signed_int(out, len);
    out.push_back('{');
    const auto* payload = raw_bin + 2 * sizeof(std::int32_t);
    for (std::int32_t i = 0; i < len; ++i) {
        if (i > 0) {
            out.push_back(',');
        }
        append_signed_int(out, static_cast<std::int64_t>(payload[i]));
    }
    out.push_back('}');
}

inline void append_text_value(std::string& out, const char* text, bool quote_text) {
    if (quote_text) {
        out += localized_literal(L"“", "“");
        if (text && *text != '\0') {
            out.append(text);
        }
        out += localized_literal(L"”", "”");
    } else if (text && *text != '\0') {
        out.append(text);
    }
}

inline void append_sub_ptr_text(std::string& out, std::uintptr_t addr) {
    out += localized_literal(L"(子程序地址:", "(子程序地址:");
    append_signed_int(out, static_cast<std::int64_t>(static_cast<std::intptr_t>(addr)));
    out.push_back(')');
}

inline void append_scalar_text(
    std::string& out, const edk::abi::mdata_inf& arg, bool quote_text) {
    switch (arg.m_dtDataType) {
    case edk::abi::sdt_byte:
        append_signed_int(out, static_cast<std::int64_t>(arg.m_byte));
        break;
    case edk::abi::sdt_short:
        append_signed_int(out, static_cast<std::int64_t>(arg.m_short));
        break;
    case edk::abi::sdt_int:
        append_signed_int(out, static_cast<std::int64_t>(arg.m_int));
        break;
    case edk::abi::sdt_int64:
        append_signed_int(out, arg.m_int64);
        break;
    case edk::abi::sdt_uint16:
        append_unsigned_int(out, arg.m_uint16);
        break;
    case edk::abi::sdt_uint32:
        append_unsigned_int(out, arg.m_uint);
        break;
    case edk::abi::sdt_uint64:
        append_unsigned_int(out, arg.m_uint64);
        break;
    case edk::abi::sdt_int_ptr:
        append_signed_int(out, static_cast<std::int64_t>(arg.m_intptr));
        break;
    case edk::abi::sdt_ptr:
        append_unsigned_int(out, static_cast<std::uint64_t>(arg.m_uintptr));
        break;
    case edk::abi::sdt_float:
        append_printf_float(out, static_cast<double>(arg.m_float));
        break;
    case edk::abi::sdt_double:
        append_printf_float(out, arg.m_double);
        break;
    case edk::abi::sdt_bool:
        out += (arg.m_bool != 0)
            ? localized_literal(L"真", "真")
            : localized_literal(L"假", "假");
        break;
    case edk::abi::sdt_date_time:
        out.push_back('[');
        out += format_ole_date(arg.m_date);
        out.push_back(']');
        break;
    case edk::abi::sdt_text:
        append_text_value(out, arg.m_pText, quote_text);
        break;
    case edk::abi::sdt_bin:
        append_bin_text(out, arg.m_pBin);
        break;
    case edk::abi::sdt_sub_ptr:
        append_sub_ptr_text(out, arg.m_dwSubCodeAdr);
        break;
    case edk::abi::sdt_null:
        out += localized_literal(L"(空)", "(空)");
        break;
    default:
        out += localized_literal(L"(?未知?)", "(?未知?)");
        break;
    }
}

inline void append_array_element_text(
    std::string& out,
    edk::abi::data_type_t elem_type,
    const std::uint8_t* data,
    std::size_t index,
    bool quote_text) {
    switch (elem_type) {
    case edk::abi::sdt_byte: {
        edk::abi::byte_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_signed_int(out, static_cast<std::int64_t>(v));
        break;
    }
    case edk::abi::sdt_short: {
        std::int16_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_signed_int(out, static_cast<std::int64_t>(v));
        break;
    }
    case edk::abi::sdt_int: {
        std::int32_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_signed_int(out, static_cast<std::int64_t>(v));
        break;
    }
    case edk::abi::sdt_int64: {
        std::int64_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_signed_int(out, v);
        break;
    }
    case edk::abi::sdt_uint16: {
        std::uint16_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_unsigned_int(out, v);
        break;
    }
    case edk::abi::sdt_uint32: {
        std::uint32_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_unsigned_int(out, v);
        break;
    }
    case edk::abi::sdt_uint64: {
        std::uint64_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_unsigned_int(out, v);
        break;
    }
    case edk::abi::sdt_int_ptr: {
        std::intptr_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_signed_int(out, static_cast<std::int64_t>(v));
        break;
    }
    case edk::abi::sdt_ptr: {
        std::uintptr_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_unsigned_int(out, static_cast<std::uint64_t>(v));
        break;
    }
    case edk::abi::sdt_float: {
        float v = 0.0f;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_printf_float(out, static_cast<double>(v));
        break;
    }
    case edk::abi::sdt_double: {
        double v = 0.0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        append_printf_float(out, v);
        break;
    }
    case edk::abi::sdt_bool: {
        edk::abi::bool_t v = 0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        out += (v != 0)
            ? localized_literal(L"真", "真")
            : localized_literal(L"假", "假");
        break;
    }
    case edk::abi::sdt_date_time: {
        double v = 0.0;
        std::memcpy(&v, data + index * sizeof(v), sizeof(v));
        out.push_back('[');
        out += format_ole_date(v);
        out.push_back(']');
        break;
    }
    case edk::abi::sdt_text: {
        const char* p = nullptr;
        std::memcpy(&p, data + index * sizeof(p), sizeof(p));
        append_text_value(out, p, quote_text);
        break;
    }
    case edk::abi::sdt_bin: {
        const edk::abi::byte_t* p = nullptr;
        std::memcpy(&p, data + index * sizeof(p), sizeof(p));
        append_bin_text(out, p);
        break;
    }
    case edk::abi::sdt_sub_ptr: {
        std::uintptr_t addr = 0;
        std::memcpy(&addr, data + index * sizeof(addr), sizeof(addr));
        append_sub_ptr_text(out, addr);
        break;
    }
    case edk::abi::sdt_null:
        out += localized_literal(L"(空)", "(空)");
        break;
    default:
        out += localized_literal(L"(?未知?)", "(?未知?)");
        break;
    }
}

inline void append_array_text(std::string& out, const edk::abi::mdata_inf& arg) {
    out += localized_literal(L"数组:", "数组:");
    const auto layout = inspect_array(arg.m_pAryData);
    if (!layout.valid) {
        out += "0{}";
        return;
    }
    for (std::size_t d = 0; d < layout.dims.size(); ++d) {
        if (d > 0) {
            out.push_back('*');
        }
        append_signed_int(out, layout.dims[d]);
    }
    out.push_back('{');
    const edk::abi::data_type_t elem_type = arg.m_dtDataType & ~edk::abi::dt_is_ary;
    for (std::size_t i = 0; i < layout.total; ++i) {
        if (i > 0) {
            out.push_back(',');
        }
        append_array_element_text(out, elem_type, layout.data, i, /*quote_text=*/true);
    }
    out.push_back('}');
}

[[nodiscard]] inline std::string format_params_text(
    const edk::abi::mdata_inf* args, std::int32_t argc, bool quote_text) {
    std::string out;
    if (!args || argc <= 0) {
        return out;
    }
    for (std::int32_t i = 0; i < argc; ++i) {
        if (i > 0) {
            out += " | ";
        }
        if ((args[i].m_dtDataType & edk::abi::dt_is_ary) != 0u) {
            append_array_text(out, args[i]);
        } else {
            append_scalar_text(out, args[i], quote_text);
        }
    }
    return out;
}

[[nodiscard]] inline bool get_indexed_param_text(
    const edk::abi::mdata_inf* args,
    std::int32_t argc,
    std::size_t one_based_index,
    std::string& out) {
    out.clear();
    if (!args || argc <= 0 || one_based_index == 0) {
        return false;
    }
    std::size_t cur_index = 1;
    for (std::int32_t i = 0; i < argc; ++i) {
        if ((args[i].m_dtDataType & edk::abi::dt_is_ary) != 0u) {
            const auto layout = inspect_array(args[i].m_pAryData);
            if (layout.valid && layout.total > 0) {
                if (one_based_index >= cur_index &&
                    one_based_index - cur_index < layout.total) {
                    const std::size_t elem_idx = one_based_index - cur_index;
                    const edk::abi::data_type_t elem_type =
                        args[i].m_dtDataType & ~edk::abi::dt_is_ary;
                    append_array_element_text(
                        out, elem_type, layout.data, elem_idx, /*quote_text=*/false);
                    return true;
                }
                cur_index += layout.total;
            }
        } else {
            if (one_based_index == cur_index) {
                append_scalar_text(out, args[i], /*quote_text=*/false);
                return true;
            }
            ++cur_index;
        }
    }
    return false;
}

[[nodiscard]] inline bool is_placeholder_specifier(char ch) noexcept {
    return ch == 's' || ch == 'd' || ch == 'f' ||
           ch == 't' || ch == 'T' || ch == 'n' || ch == 'N';
}

inline void trigger_verify_failure() {
#ifdef _WIN32
    ::OutputDebugStringW(L"* 执行“检查”命令时不能满足检查条件 *");
    if (::IsDebuggerPresent() != FALSE) {
#if defined(_MSC_VER) && defined(_M_IX86)
        // Match krnln.fne's exact breakpoint + 0x1973 signature recognized by e.exe debugger.
        __asm {
            int 3
            jmp short after_e_sig
            __emit 0x73
            __emit 0x19
        after_e_sig:
        }
#else
        ::DebugBreak();
#endif
    }
#else
    const std::string msg = localized_literal(
        L"* 执行“检查”命令时不能满足检查条件 *",
        "* 执行“检查”命令时不能满足检查条件 *");
    std::fwrite(msg.data(), 1, msg.size(), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
    edk::host::report_error(msg.c_str());
#endif
}

struct get_text_state {
    std::mutex mtx;
    std::string double_quote = "`";
    std::string cn_left_quote = "~";
    std::string cn_right_quote = "~";
    std::string text_prefix = "%";
};

inline get_text_state& get_text_state_singleton() {
    static get_text_state instance;
    return instance;
}

} // namespace text_detail

// Snapshot of 取文本 replacement markers.
struct get_text_settings {
    std::string double_quote;
    std::string cn_left_quote;
    std::string cn_right_quote;
    std::string text_prefix;
};

[[nodiscard]] inline get_text_settings get_text_settings_snapshot() {
    auto& state = text_detail::get_text_state_singleton();
    std::lock_guard<std::mutex> lock(state.mtx);
    return {
        state.double_quote,
        state.cn_left_quote,
        state.cn_right_quote,
        state.text_prefix,
    };
}

// Cmd 13: 取文本_属性设置
[[nodiscard]] inline bool set_text_settings(
    std::optional<std::string_view> double_quote,
    std::optional<std::string_view> cn_left_quote,
    std::optional<std::string_view> cn_right_quote,
    std::optional<std::string_view> text_prefix) {
    auto& state = text_detail::get_text_state_singleton();
    std::lock_guard<std::mutex> lock(state.mtx);

    auto apply_one = [](std::string& dst, std::optional<std::string_view> src) -> bool {
        if (!src.has_value()) {
            return true;
        }
        if (text_detail::measure_marker_width(*src) > 10u) {
            return false;
        }
        dst.assign(src->data(), src->size());
        return true;
    };

    const bool ok0 = apply_one(state.double_quote, double_quote);
    const bool ok1 = apply_one(state.cn_left_quote, cn_left_quote);
    const bool ok2 = apply_one(state.cn_right_quote, cn_right_quote);
    const bool ok3 = apply_one(state.text_prefix, text_prefix);
    return ok0 && ok1 && ok2 && ok3;
}

// Cmd 4: 调试输出
inline void trace_params(const edk::abi::mdata_inf* args, std::int32_t argc) {
    std::string line = "* ";
    line += text_detail::format_params_text(args, argc, /*quote_text=*/true);
#ifdef _WIN32
    const std::wstring wline = edk::os::to_wide(line);
    ::OutputDebugStringW(wline.c_str());
#else
    std::fwrite(line.data(), 1, line.size(), stderr);
    std::fputc('\n', stderr);
    std::fflush(stderr);
#endif
}

// Cmd 5 helper: zero-value definition matching original spec.fne.
[[nodiscard]] inline bool is_verify_zero_value(const edk::abi::mdata_inf& arg) noexcept {
    if ((arg.m_dtDataType & edk::abi::dt_is_ary) != 0u) {
        return text_detail::array_total_count(arg.m_pAryData) == 0u;
    }

    switch (arg.m_dtDataType) {
    case edk::abi::sdt_byte:
        return arg.m_byte == 0u;
    case edk::abi::sdt_short:
        return arg.m_short == 0;
    case edk::abi::sdt_int:
        return arg.m_int == 0;
    case edk::abi::sdt_int64:
        return arg.m_int64 == 0;
    case edk::abi::sdt_uint16:
        return arg.m_uint16 == 0u;
    case edk::abi::sdt_uint32:
        return arg.m_uint == 0u;
    case edk::abi::sdt_uint64:
        return arg.m_uint64 == 0u;
    case edk::abi::sdt_int_ptr:
        return arg.m_intptr == 0;
    case edk::abi::sdt_ptr:
        return arg.m_uintptr == 0u;
    case edk::abi::sdt_float:
        return std::fabs(static_cast<double>(arg.m_float)) < 0.00001;
    case edk::abi::sdt_double:
        return std::fabs(arg.m_double) < 0.00001;
    case edk::abi::sdt_date_time:
        return std::fabs(arg.m_date) < 0.00001;
    case edk::abi::sdt_bool:
        return arg.m_bool == 0;
    case edk::abi::sdt_text:
        return arg.m_pText == nullptr || arg.m_pText[0] == '\0';
    case edk::abi::sdt_bin:
        return edk::bin_to_span(arg.m_pBin).empty();
    case edk::abi::sdt_sub_ptr:
        return arg.m_dwSubCodeAdr == 0u;
    case edk::abi::sdt_null:
    default:
        return false;
    }
}

// Cmd 5: 验证
inline void verify_params(const edk::abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc <= 0) {
        return;
    }
    bool failed = false;
    for (std::int32_t i = 0; i < argc; ++i) {
        if (is_verify_zero_value(args[i])) {
            failed = true;
        }
    }
    if (!failed) {
        return;
    }
    const auto prg_type = edk::host::notify(edk::abi::NotifySys::NrsGetPrgType, 0u, 0u);
    if (prg_type == static_cast<edk::abi::notify_ret_t>(edk::abi::ProgramType::DebugRunVer)) {
        text_detail::trigger_verify_failure();
    }
}

// Cmd 12: 取文本
[[nodiscard]] inline std::string format_get_text(
    const edk::abi::mdata_inf* args, std::int32_t argc) {
    if (!args || argc <= 0) {
        return {};
    }
    std::string text = text_detail::format_params_text(args, 1, /*quote_text=*/false);
    if (text.empty()) {
        return {};
    }

    const auto cfg = get_text_settings_snapshot();
    const std::string lquote = text_detail::localized_literal(L"“", "“");
    const std::string rquote = text_detail::localized_literal(L"”", "”");

    // Pass 1: half-width double-quote marker -> "
    if (!cfg.double_quote.empty()) {
        text = text_detail::replace_all_boundary_safe(text, cfg.double_quote, "\"");
    }

    // Pass 2: full-width left/right quote markers -> “ / ”
    if (cfg.cn_left_quote == cfg.cn_right_quote) {
        if (!cfg.cn_left_quote.empty()) {
            text = text_detail::replace_alternating_boundary_safe(
                text, cfg.cn_left_quote, lquote, rquote);
        }
    } else {
        if (!cfg.cn_left_quote.empty()) {
            text = text_detail::replace_all_boundary_safe(text, cfg.cn_left_quote, lquote);
        }
        if (!cfg.cn_right_quote.empty()) {
            text = text_detail::replace_all_boundary_safe(text, cfg.cn_right_quote, rquote);
        }
    }

    // Pass 3: placeholder expansion (%s, %d, %f, %t, %T, %n, %N)
    if (!cfg.text_prefix.empty()) {
        std::string out;
        out.reserve(text.size() + 32);
        std::size_t next_param_idx = 1;
        std::size_t pos = 0;
        const std::size_t pfx_len = cfg.text_prefix.size();

        while (pos < text.size()) {
            if (pos + pfx_len < text.size() &&
                text.compare(pos, pfx_len, cfg.text_prefix) == 0) {
                const char spec_ch = text[pos + pfx_len];
                if (text_detail::is_placeholder_specifier(spec_ch)) {
                    if (spec_ch == 'n') {
                        out.append("\r\n");
                    } else if (spec_ch == 'N') {
                        out.append("\r\n\r\n");
                    } else {
                        const std::size_t param_idx = next_param_idx++;
                        std::string val;
                        if (argc > 1 &&
                            text_detail::get_indexed_param_text(
                                args + 1, argc - 1, param_idx, val)) {
                            if (spec_ch == 't') {
                                out.push_back('"');
                                out.append(val);
                                out.push_back('"');
                            } else if (spec_ch == 'T') {
                                out.append(lquote);
                                out.append(val);
                                out.append(rquote);
                            } else {
                                out.append(val);
                            }
                        } else {
                            out.append(cfg.text_prefix);
                            out.push_back(spec_ch);
                        }
                    }
                    pos += pfx_len + 1;
                    continue;
                }
            }
            const std::size_t step = text_detail::next_char_step(text, pos);
            out.append(text.substr(pos, step));
            pos += step;
        }
        text = std::move(out);
    }

    return text;
}

} // namespace edk_lib::spec
