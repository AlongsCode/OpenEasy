#pragma once

// 编译期函数签名推导、MDATA_INF 自动封送与对象生命周期 Thunk。

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

#include "../abi.hpp"
#include "byte_types.hpp"
#include "host_bridge.hpp"
#include "param_types.hpp"

namespace edk {
namespace detail {

template<typename T> struct is_optional : std::false_type {};
template<typename T> struct is_optional<std::optional<T>> : std::true_type { using inner = T; };

template<typename T> struct is_byref : std::false_type {};
template<typename T> struct is_byref<byref<T>> : std::true_type { using inner = T; };

template<typename T> struct is_array_view : std::false_type {};
template<typename T> struct is_array_view<array_view<T>> : std::true_type { using inner = T; };

template<typename T> struct is_variadic : std::false_type {};
template<typename T> struct is_variadic<variadic<T>> : std::true_type { using inner = T; };

template<typename T> struct is_vector : std::false_type {};
template<typename T> struct is_vector<std::vector<T>> : std::true_type { using inner = T; };

template<typename T> struct is_self : std::false_type {};
template<typename T> struct is_self<self<T>> : std::true_type { using inner = T; };

template<typename T>
struct scalar_traits {
    static_assert(!std::is_same_v<T, T>, "Unsupported C++ type in edk command signature");
};

template<> struct scalar_traits<void> {
    static constexpr abi::data_type_t sdt = abi::sdt_null;
};
template<> struct scalar_traits<std::uint8_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_byte;
    static std::uint8_t read(const abi::mdata_inf& m) noexcept { return m.m_byte; }
    static void write(abi::mdata_inf& m, std::uint8_t v) noexcept { m.m_byte = v; }
};
template<> struct scalar_traits<std::int16_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_short;
    static std::int16_t read(const abi::mdata_inf& m) noexcept { return m.m_short; }
    static void write(abi::mdata_inf& m, std::int16_t v) noexcept { m.m_short = v; }
};
template<> struct scalar_traits<std::uint16_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint16;
    static std::uint16_t read(const abi::mdata_inf& m) noexcept { return m.m_uint16; }
    static void write(abi::mdata_inf& m, std::uint16_t v) noexcept { m.m_uint16 = v; }
};
template<> struct scalar_traits<std::int32_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_int;
    static std::int32_t read(const abi::mdata_inf& m) noexcept { return m.m_int; }
    static void write(abi::mdata_inf& m, std::int32_t v) noexcept { m.m_int = v; }
};
template<> struct scalar_traits<std::uint32_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint32;
    static std::uint32_t read(const abi::mdata_inf& m) noexcept { return m.m_uint; }
    static void write(abi::mdata_inf& m, std::uint32_t v) noexcept { m.m_uint = v; }
};
template<> struct scalar_traits<std::int64_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_int64;
    static std::int64_t read(const abi::mdata_inf& m) noexcept { return m.m_int64; }
    static void write(abi::mdata_inf& m, std::int64_t v) noexcept { m.m_int64 = v; }
};
template<> struct scalar_traits<std::uint64_t> {
    static constexpr abi::data_type_t sdt = abi::sdt_uint64;
    static std::uint64_t read(const abi::mdata_inf& m) noexcept { return m.m_uint64; }
    static void write(abi::mdata_inf& m, std::uint64_t v) noexcept { m.m_uint64 = v; }
};
template<> struct scalar_traits<float> {
    static constexpr abi::data_type_t sdt = abi::sdt_float;
    static float read(const abi::mdata_inf& m) noexcept { return m.m_float; }
    static void write(abi::mdata_inf& m, float v) noexcept { m.m_float = v; }
};
template<> struct scalar_traits<double> {
    static constexpr abi::data_type_t sdt = abi::sdt_double;
    static double read(const abi::mdata_inf& m) noexcept { return m.m_double; }
    static void write(abi::mdata_inf& m, double v) noexcept { m.m_double = v; }
};
template<> struct scalar_traits<bool> {
    static constexpr abi::data_type_t sdt = abi::sdt_bool;
    static bool read(const abi::mdata_inf& m) noexcept { return m.m_bool != 0; }
    static void write(abi::mdata_inf& m, bool v) noexcept { m.m_bool = v ? 1 : 0; }
};
template<> struct scalar_traits<date_time> {
    static constexpr abi::data_type_t sdt = abi::sdt_date_time;
    static date_time read(const abi::mdata_inf& m) noexcept { return date_time{ m.m_date }; }
    static void write(abi::mdata_inf& m, date_time v) noexcept { m.m_date = v.value; }
};
template<> struct scalar_traits<const char*> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static const char* read(const abi::mdata_inf& m) noexcept { return m.m_pText ? m.m_pText : ""; }
    static void write(abi::mdata_inf& m, const char* v) noexcept { m.m_pText = host::clone_text(v ? v : ""); }
};
template<> struct scalar_traits<std::string_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static std::string_view read(const abi::mdata_inf& m) noexcept { return m.m_pText ? std::string_view(m.m_pText) : std::string_view{}; }
    static void write(abi::mdata_inf& m, std::string_view v) noexcept { m.m_pText = host::clone_text(v); }
};
template<> struct scalar_traits<std::string> {
    static constexpr abi::data_type_t sdt = abi::sdt_text;
    static std::string read(const abi::mdata_inf& m) { return m.m_pText ? std::string(m.m_pText) : std::string{}; }
    static void write(abi::mdata_inf& m, const std::string& v) noexcept { m.m_pText = host::clone_text(v); }
};
template<> struct scalar_traits<bytes_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes_view read(const abi::mdata_inf& m) noexcept { return bin_to_span(m.m_pBin); }
    static void write(abi::mdata_inf& m, bytes_view v) noexcept { m.m_pBin = host::clone_bin(v); }
};
template<> struct scalar_traits<bytes> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes read(const abi::mdata_inf& m) {
        auto s = bin_to_span(m.m_pBin);
#if EDK_HAS_RICH_BYTES
        return bytes(s.data(), s.size());
#else
        return bytes(s.begin(), s.end());
#endif
    }
    static void write(abi::mdata_inf& m, const bytes& v) noexcept { m.m_pBin = host::clone_bin(v); }
};
#if EDK_HAS_RICH_BYTES
template<> struct scalar_traits<bytes::view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static bytes::view read(const abi::mdata_inf& m) noexcept { return bytes::view(bin_to_span(m.m_pBin)); }
    static void write(abi::mdata_inf& m, bytes::view v) noexcept { m.m_pBin = host::clone_bin(std::span<const std::uint8_t>(v)); }
};
#endif
template<> struct scalar_traits<ptr_arg> {
    static constexpr abi::data_type_t sdt = (sizeof(void*) == 8) ? abi::sdt_int64 : abi::sdt_int;
    static ptr_arg read(const abi::mdata_inf& m) noexcept { return ptr_arg{ m.m_uintptr }; }
};
template<> struct scalar_traits<int_ptr_val> {
    static constexpr abi::data_type_t sdt = abi::sdt_int_ptr;
    static int_ptr_val read(const abi::mdata_inf& m) noexcept { return int_ptr_val{ m.m_intptr }; }
    static void write(abi::mdata_inf& m, int_ptr_val v) noexcept { m.m_intptr = v.value; }
};
template<> struct scalar_traits<ptr_val> {
    static constexpr abi::data_type_t sdt = abi::sdt_ptr;
    static ptr_val read(const abi::mdata_inf& m) noexcept { return ptr_val{ m.m_uintptr }; }
    static void write(abi::mdata_inf& m, ptr_val v) noexcept { m.m_uintptr = v.value; }
};
template<> struct scalar_traits<mutable_bytes_view> {
    static constexpr abi::data_type_t sdt = abi::sdt_bin;
    static mutable_bytes_view read(const abi::mdata_inf& m) noexcept {
        if (!m.m_pBin) return {};
        std::int32_t len = 0;
        std::memcpy(&len, m.m_pBin + 4, 4);
        if (len <= 0) return {};
        return { m.m_pBin + 8, static_cast<std::size_t>(len) };
    }
    static void write(abi::mdata_inf& m, mutable_bytes_view v) noexcept {
        m.m_pBin = host::clone_bin(bytes_view(v.data(), v.size()));
    }
};
template<> struct scalar_traits<abi::hjson_t> {
    static constexpr abi::data_type_t sdt = abi::kJsonDataType;
    static abi::hjson_t read(const abi::mdata_inf& m) noexcept {
        return ((m.m_dtDataType & abi::dt_is_var) != 0 && m.m_ppJson) ? *m.m_ppJson : m.m_pJson;
    }
    static void write(abi::mdata_inf& m, abi::hjson_t v) noexcept {
        m.m_pJson = v;
        m.m_dtDataType = abi::kJsonDataType;
    }
};
template<> struct scalar_traits<any_arg> {
    static constexpr abi::data_type_t sdt = abi::sdt_all;
    static any_arg read(const abi::mdata_inf& m) noexcept { return any_arg(&m); }
};

// Argument metadata inference
template<typename Param>
struct param_traits {
    using decayed = std::decay_t<Param>;

    static consteval abi::data_type_t sdt() {
        if constexpr (is_optional<decayed>::value)        return param_traits<typename is_optional<decayed>::inner>::sdt();
        else if constexpr (is_byref<decayed>::value)      return scalar_traits<typename is_byref<decayed>::inner>::sdt;
        else if constexpr (is_array_view<decayed>::value) return scalar_traits<typename is_array_view<decayed>::inner>::sdt;
        else if constexpr (is_variadic<decayed>::value)   return param_traits<typename is_variadic<decayed>::inner>::sdt();
        else                                              return scalar_traits<decayed>::sdt;
    }

    static consteval abi::dword_t state_flags() {
        if constexpr (is_optional<decayed>::value)        return abi::as_default_value_is_empty | param_traits<typename is_optional<decayed>::inner>::state_flags();
        else if constexpr (is_byref<decayed>::value)      return abi::as_receive_var;
        else if constexpr (is_array_view<decayed>::value) return abi::as_receive_array_data;
        else if constexpr (is_variadic<decayed>::value)   return param_traits<typename is_variadic<decayed>::inner>::state_flags();
        else                                              return abi::as_none;
    }

    static decayed unpack(abi::mdata_inf* args, std::int32_t argc, std::int32_t idx) {
        if constexpr (is_variadic<decayed>::value) {
            const std::size_t rem = (idx < argc) ? static_cast<std::size_t>(argc - idx) : 0;
            return decayed(rem ? (args + idx) : nullptr, rem);
        } else if constexpr (is_optional<decayed>::value) {
            if (idx >= argc || !args || args[idx].m_dtDataType == abi::sdt_null)
                return std::nullopt;
            return param_traits<typename is_optional<decayed>::inner>::unpack(args, argc, idx);
        } else if constexpr (is_byref<decayed>::value) {
            return decayed((idx < argc && args) ? (args + idx) : nullptr);
        } else if constexpr (is_array_view<decayed>::value) {
            return decayed((idx < argc && args) ? args[idx].m_pAryData : nullptr);
        } else if constexpr (std::is_same_v<decayed, any_arg>) {
            return any_arg((idx < argc && args) ? &args[idx] : nullptr);
        } else {
            if (idx >= argc || !args) {
                abi::mdata_inf zero{};
                return scalar_traits<decayed>::read(zero);
            }
            return scalar_traits<decayed>::read(args[idx]);
        }
    }
};

// Return type metadata inference & writer
template<typename Ret>
struct return_traits;

template<>
struct return_traits<void> {
    static constexpr bool returns_array = false;
    static consteval abi::data_type_t sdt() { return abi::sdt_null; }
    static consteval abi::word_t cmd_flags() { return abi::ct_none; }
};

template<typename Ret>
struct return_traits {
    using decayed = std::decay_t<Ret>;
    static constexpr bool returns_array = is_vector<decayed>::value && !std::is_same_v<decayed, bytes>;

    static consteval abi::data_type_t sdt() {
        if constexpr (returns_array) return scalar_traits<typename is_vector<decayed>::inner>::sdt;
        else                         return scalar_traits<decayed>::sdt;
    }

    static consteval abi::word_t cmd_flags() {
        return returns_array ? abi::ct_return_ary : abi::ct_none;
    }

    static void write(abi::mdata_inf& out, const decayed& val) noexcept {
        if constexpr (!returns_array) {
            scalar_traits<decayed>::write(out, val);
        } else {
            using elem = typename is_vector<decayed>::inner;
            constexpr auto element_type = scalar_traits<elem>::sdt;
            static_assert(element_type != abi::sdt_all, "Easy Language return arrays need a fixed element type");
            constexpr bool pointer_items = element_type == abi::sdt_text || element_type == abi::sdt_bin;
            using item_pointer = std::conditional_t<element_type == abi::sdt_text, char*, abi::byte_t*>;
            const std::size_t elem_size = []() constexpr -> std::size_t {
                if constexpr (pointer_items) return sizeof(item_pointer);
                else if constexpr (element_type == abi::sdt_bool) return sizeof(abi::bool_t);
                else return sizeof(elem);
            }();
            constexpr std::size_t header_size = 2 * sizeof(std::int32_t);
            const std::size_t count = val.size();
            out.m_pAryData = nullptr;
            if (count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) ||
                count > ((std::numeric_limits<std::size_t>::max)() - header_size) / elem_size) {
                host::report_error("array result exceeds the ABI size limit");
                return;
            }
            auto* raw = static_cast<abi::byte_t*>(host::alloc(header_size + count * elem_size));
            if (!raw) return;
            const std::int32_t dims = 1;
            const auto length = static_cast<std::int32_t>(count);
            std::memcpy(raw, &dims, sizeof(dims));
            std::memcpy(raw + sizeof(dims), &length, sizeof(length));
            auto* items = raw + header_size;
            if constexpr (pointer_items) {
                auto* dst = reinterpret_cast<item_pointer*>(items);
                for (std::size_t i = 0; i < count; ++i) {
                    abi::mdata_inf item{};
                    scalar_traits<elem>::write(item, val[i]);
                    if constexpr (element_type == abi::sdt_text) dst[i] = item.m_pText;
                    else dst[i] = item.m_pBin;
                    if (!dst[i]) {
                        for (std::size_t j = 0; j < i; ++j) host::free(dst[j]);
                        host::free(raw);
                        return;
                    }
                }
            } else if constexpr (element_type == abi::sdt_bool) {
                auto* dst = reinterpret_cast<abi::bool_t*>(items);
                for (std::size_t i = 0; i < count; ++i) dst[i] = val[i] ? 1 : 0;
            } else if (count > 0) {
                std::memcpy(items, val.data(), count * elem_size);
            }
            out.m_pAryData = raw;
        }
    }
};

// Function signature decomposition
template<typename... Args> struct first_arg_is_self : std::false_type {};
template<typename First, typename... Rest>
struct first_arg_is_self<First, Rest...> : is_self<std::decay_t<First>> {};

template<typename... Args> struct last_arg_is_variadic : std::false_type {};
template<typename Last>
struct last_arg_is_variadic<Last> : is_variadic<std::decay_t<Last>> {};
template<typename First, typename Second, typename... Rest>
struct last_arg_is_variadic<First, Second, Rest...> : last_arg_is_variadic<Second, Rest...> {};

template<typename Fn> struct fn_traits;

template<typename R, typename... Args>
struct fn_traits<R(*)(Args...)> {
    using ret_t   = R;
    using args_t  = std::tuple<Args...>;
    static constexpr std::size_t raw_arity = sizeof...(Args);

    static constexpr bool is_method = first_arg_is_self<Args...>::value;

    // Visible Easy Language argument count (excludes implicit `self<T>` receiver)
    static constexpr std::size_t visible_arity = is_method ? (raw_arity - 1) : raw_arity;

    static constexpr bool has_variadic = last_arg_is_variadic<Args...>::value;

    static consteval abi::data_type_t ret_sdt()   { return return_traits<R>::sdt(); }
    static consteval abi::word_t      cmd_flags() {
        return static_cast<abi::word_t>(return_traits<R>::cmd_flags() | (has_variadic ? abi::ct_allow_append_arg : abi::ct_none));
    }

    template<std::size_t VisIdx>
    static consteval abi::data_type_t visible_arg_sdt() {
        using P = std::tuple_element_t<VisIdx + (is_method ? 1 : 0), args_t>;
        return param_traits<P>::sdt();
    }

    template<std::size_t VisIdx>
    static consteval abi::dword_t visible_arg_flags() {
        using P = std::tuple_element_t<VisIdx + (is_method ? 1 : 0), args_t>;
        return param_traits<P>::state_flags();
    }
};

template<auto Fn>
void invoke_thunk(abi::mdata_inf* pRetData, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    using traits = fn_traits<decltype(+Fn)>;
    try {
        auto call_impl = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            auto unpack_one = [&]<std::size_t I>() {
                using P = std::decay_t<std::tuple_element_t<I, typename traits::args_t>>;
                if constexpr (I == 0 && traits::is_method) {
                    return P(pArgInf); // arg[0] is the object compound data
                } else {
                    return param_traits<P>::unpack(pArgInf, nArgCount, static_cast<std::int32_t>(I));
                }
            };
            if constexpr (std::is_void_v<typename traits::ret_t>) {
                Fn(unpack_one.template operator()<Is>()...);
            } else {
                auto result = Fn(unpack_one.template operator()<Is>()...);
                if (pRetData)
                    return_traits<typename traits::ret_t>::write(*pRetData, result);
            }
        };
        call_impl(std::make_index_sequence<traits::raw_arity>{});
    } catch (const std::exception& e) {
        host::report_error(e.what());
    } catch (...) {
        host::report_error("unhandled C++ exception in support library command");
    }
}

// Built-in object lifecycle thunks (construct / copy / free) for custom C++ classes
template<typename T>
void obj_construct_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 1 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* box = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        box->ptr = nullptr;
        try {
            box->ptr = new T();
        } catch (const std::exception& e) {
            host::report_error(e.what());
        } catch (...) {
            host::report_error("unhandled C++ exception in object constructor");
        }
    }
}

template<typename T>
void obj_copy_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 2 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* dst = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        const auto* src = static_cast<const object_box<T>*>(pArgInf[1].m_pCompoundData);
        // Easy Language CT_IS_OBJ_COPY_CMD ABI guarantees dst is uninitialized (already freed);
        // initialize dst->ptr = nullptr first so a throwing copy leaves dst safely destructible.
        dst->ptr = nullptr;
        try {
            if (src && src->ptr)
                dst->ptr = new T(*src->ptr);
            else
                dst->ptr = new T();
        } catch (const std::exception& e) {
            host::report_error(e.what());
        } catch (...) {
            host::report_error("unhandled C++ exception in object copy constructor");
        }
    }
}

template<typename T>
void obj_free_thunk(abi::mdata_inf*, std::int32_t nArgCount, abi::mdata_inf* pArgInf) noexcept {
    if (nArgCount >= 1 && pArgInf && pArgInf[0].m_pCompoundData) {
        auto* box = static_cast<object_box<T>*>(pArgInf[0].m_pCompoundData);
        delete box->ptr;
        box->ptr = nullptr;
    }
}

template<typename Hook>
inline abi::notify_ret_t dispatch_user_notify(Hook&& hook, abi::NotifyLib msg, abi::notify_param_t p1, abi::notify_param_t p2) {
    if constexpr (!std::is_same_v<std::decay_t<Hook>, std::nullptr_t>) {
        return hook(msg, p1, p2);
    } else {
        return abi::nr_ok;
    }
}

} // namespace detail

template<typename T>
T variadic<T>::operator[](std::size_t i) const {
    return detail::param_traits<T>::unpack(begin_, static_cast<std::int32_t>(count_), static_cast<std::int32_t>(i));
}

} // namespace edk
