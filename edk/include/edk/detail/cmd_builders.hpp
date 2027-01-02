#pragma once

// 编译期声明式命令表/类型/常量构造器与集中式注册宏（动态 .fne 与静态 _static.lib 共用）。

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

#include "../abi.hpp"
#include "host_bridge.hpp"
#include "marshaller.hpp"

namespace edk {

struct arg_desc {
    const char*   name        = "";
    const char*   explain     = "";
    abi::dword_t  extra_flags = 0u;
    std::intptr_t def_val     = 0;
    bool          has_default = false;
};

inline constexpr arg_desc arg(const char* name, const char* explain = "", abi::dword_t extra_flags = 0u) noexcept {
    return arg_desc{ name, explain, extra_flags, 0, false };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::dword_t extra_flags, std::intptr_t def_val) noexcept {
    return arg_desc{ name, explain, extra_flags, def_val, true };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::ArgState extra_flags) noexcept {
    return arg_desc{ name, explain, abi::Raw(extra_flags), 0, false };
}

inline constexpr arg_desc arg(const char* name, const char* explain, abi::ArgState extra_flags, std::intptr_t def_val) noexcept {
    return arg_desc{ name, explain, abi::Raw(extra_flags), def_val, true };
}

template<typename... Ts>
consteval std::array<arg_desc, sizeof...(Ts)> make_arg_desc_array(Ts... xs) noexcept {
    return { xs... };
}

template<auto Fn, std::size_t N>
consteval std::array<abi::arg_info, (N > 0 ? N : 1)> make_arg_infos(const std::array<arg_desc, N>& descs) {
    using traits = detail::fn_traits<decltype(+Fn)>;
    static_assert(N == traits::visible_arity,
        "EDK_CMD argument descriptor count does NOT match C++ function parameter count!");
    std::array<abi::arg_info, (N > 0 ? N : 1)> out{};
    if constexpr (N > 0) {
        [&]<std::size_t... Is>(std::index_sequence<Is...>) {
            (([&]() {
                const abi::dword_t base_flags = traits::template visible_arg_flags<Is>() | descs[Is].extra_flags;
                const abi::dword_t final_flags = descs[Is].has_default
                    ? ((base_flags & ~abi::as_default_value_is_empty) | abi::as_has_default_value)
                    : base_flags;
                out[Is] = abi::arg_info{
                    descs[Is].name,
                    descs[Is].explain,
                    0,
                    0,
                    traits::template visible_arg_sdt<Is>(),
                    descs[Is].def_val,
                    static_cast<abi::ArgState>(final_flags)
                };
            }()), ...);
        }(std::make_index_sequence<N>{});
    }
    return out;
}

template<auto Fn>
consteval abi::cmd_info make_cmd_info(
    const char* name,
    const char* eg_name,
    const char* explain,
    std::int16_t category,
    const abi::arg_info* args_ptr,
    std::int32_t arg_count,
    abi::word_t extra_flags = 0u,
    abi::level lvl = abi::level::simple,
    abi::dword_t os = abi::os_win)
{
    using traits = detail::fn_traits<decltype(+Fn)>;
    return abi::cmd_info{
        name,
        eg_name,
        explain,
        category,
        static_cast<abi::CommandState>(abi::cmd_os(os) | traits::cmd_flags() | extra_flags),
        traits::ret_sdt(),
        0,
        lvl,
        0,
        0,
        arg_count,
        arg_count > 0 ? args_ptr : nullptr
    };
}

// Typed imports keep their original display names, state bits and level.
struct command_desc {
    const char* name;
    const char* english_name;
    const char* explain;
    std::int16_t category;
    abi::CommandState state = abi::CommandState::None;
    abi::level level = abi::level::simple;
};

template<auto Fn>
consteval abi::cmd_info make_cmd_info(const command_desc& desc, const abi::arg_info* args_ptr) {
    using traits = detail::fn_traits<decltype(+Fn)>;
    auto info = make_cmd_info<Fn>(desc.name, desc.english_name, desc.explain, desc.category,
        args_ptr, static_cast<std::int32_t>(traits::visible_arity), 0u, desc.level, 0u);
    info.m_wState = desc.state;
    return info;
}

// Constant builders
inline constexpr abi::lib_const_info const_num(const char* name, const char* eg_name, double value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Num, nullptr, value };
}
inline constexpr abi::lib_const_info const_bool(const char* name, const char* eg_name, bool value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Bool, nullptr, value ? 1.0 : 0.0 };
}
inline constexpr abi::lib_const_info const_text(const char* name, const char* eg_name, const char* value, const char* explain = "") noexcept {
    return abi::lib_const_info{ name, eg_name, explain, 1, abi::ConstType::Text, value, 0.0 };
}

// Enum member builder
inline constexpr abi::lib_data_type_element enum_item(const char* name, const char* eg_name, std::int32_t value, const char* explain = "") noexcept {
    return abi::lib_data_type_element{ abi::sdt_int, nullptr, name, eg_name, explain, abi::ElementState::HasDefaultValue, value };
}

// Single pointer-sized hidden handle member for C++ class data types
inline constexpr abi::lib_data_type_element object_handle_element = {
    sizeof(void*) == 8 ? abi::sdt_int64 : abi::sdt_int,
    nullptr,
    nullptr,
    nullptr,
    nullptr,
    abi::ElementState::None,
    0
};

// Compile-time category table builder:
// Automatically prefixes each category with "0000" (bitmap index) and ends with "\0\0".
template<std::size_t BufSize>
struct category_table {
    std::int32_t           count = 0;
    std::array<char, BufSize> szz{};
    constexpr const char* data() const noexcept { return szz.data(); }
};

template<std::size_t... Ns>
consteval auto categories(const char (&... names)[Ns]) {
    // Each entry: 4 chars ("0000") + (N - 1) name chars + 1 NUL; plus 1 final NUL.
    constexpr std::size_t total = ((4 + (Ns - 1) + 1) + ... + 1);
    category_table<total> out{};
    out.count = static_cast<std::int32_t>(sizeof...(Ns));
    std::size_t pos = 0;
    auto append_one = [&]<std::size_t N>(const char (&s)[N]) {
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        out.szz[pos++] = '0';
        for (std::size_t i = 0; i < N - 1; ++i)
            out.szz[pos++] = s[i];
        out.szz[pos++] = '\0';
    };
    (append_one(names), ...);
    out.szz[pos++] = '\0';
    return out;
}

// Single command slot (info + function pointer + static-link symbol name)
struct cmd_slot {
    abi::cmd_info          info;
    abi::pfn_execute_cmd_t func;
    const char*            symbol;
};

namespace detail {
consteval bool cstr_eq(const char* a, const char* b) noexcept {
    if (!a || !b) return a == b;
    while (*a && *b) {
        if (*a != *b) return false;
        ++a; ++b;
    }
    return *a == *b;
}
} // namespace detail

template<std::size_t N>
struct cmd_table_t {
    std::array<abi::cmd_info, N>          infos;
    std::array<abi::pfn_execute_cmd_t, N> funcs;
    std::array<const char*, N>            syms;
    static constexpr std::int32_t         count = static_cast<std::int32_t>(N);

    consteval std::int32_t index_of(const char* sym) const {
        for (std::size_t i = 0; i < N; ++i) {
            if (detail::cstr_eq(syms[i], sym))
                return static_cast<std::int32_t>(i);
        }
        // Triggers a compile-time error in consteval context if symbol not found!
        throw "edk::cmd_table_t::index_of: command symbol not found in table";
    }

    template<typename... Syms>
    consteval std::array<std::int32_t, sizeof...(Syms)> indices_of(Syms... names) const {
        return { index_of(names)... };
    }
};

template<typename... Slots>
consteval auto cmd_table(Slots... slots) {
    constexpr std::size_t N = sizeof...(Slots);
    cmd_table_t<N> table{
        { slots.info... },
        { slots.func... },
        { slots.symbol... }
    };
    // Compile-time duplicate symbol guard!
    for (std::size_t i = 0; i < N; ++i) {
        for (std::size_t j = i + 1; j < N; ++j) {
            if (detail::cstr_eq(table.syms[i], table.syms[j]))
                throw "edk::cmd_table: duplicate command symbol detected!";
        }
    }
    return table;
}

// Helper: build an enum data type descriptor
template<std::size_t N>
consteval abi::lib_data_type_info enum_type(
    const char* name,
    const char* eg_name,
    const char* explain,
    const std::array<abi::lib_data_type_element, N>& items,
    abi::dword_t os = abi::os_win) noexcept
{
    return abi::lib_data_type_info{
        name, eg_name, explain,
        0, nullptr,
        static_cast<abi::DataTypeState>(abi::dt_os(os)) | abi::DataTypeState::Enum,
        0, 0, nullptr, 0, nullptr, nullptr,
        static_cast<std::int32_t>(N), items.data()
    };
}

// Helper: build a C++ class data type descriptor (with single handle element + member method indices)
template<std::size_t N>
consteval abi::lib_data_type_info class_type(
    const char* name,
    const char* eg_name,
    const char* explain,
    const std::array<std::int32_t, N>& method_indices,
    abi::dword_t os = abi::os_win) noexcept
{
    return abi::lib_data_type_info{
        name, eg_name, explain,
        static_cast<std::int32_t>(N), N ? method_indices.data() : nullptr,
        static_cast<abi::DataTypeState>(abi::dt_os(os)),
        0, 0, nullptr, 0, nullptr, nullptr,
        1, &object_handle_element
    };
}

namespace detail {

constexpr abi::cmd_info class_lifecycle_info(const char* name, const char* symbol,
                                            abi::CommandState state,
                                            const abi::arg_info* copy_arg) noexcept {
    return {name, symbol, "", -1,
            abi::cmd_os(abi::OsFlag::Windows) | abi::CommandState::Hidden | state,
            abi::sdt_null, 0, abi::level::simple, 0, 0, copy_arg ? 1 : 0, copy_arg};
}

} // namespace detail

// Library configuration descriptor
struct library_meta {
    const char*  name          = "";
    const char*  guid          = "";
    const char*  explain       = "";
    lang         language      = lang::utf8;
    std::int32_t major_ver     = 1;
    std::int32_t minor_ver     = 0;
    std::int32_t build_num     = 1;
    abi::dword_t os            = abi::os_win;
    abi::dword_t flags         = abi::lbs_none;
    const char*  author        = "";
    const char*  email         = "";
    const char*  homepage      = "";
    const char*  other         = "";
    const char*  depend_libs   = nullptr; // double-NUL terminated for static link
};

} // namespace edk

// ============================================================================
// Declarative Registration Macros (Dynamic .fne & Static _static.lib)
// ============================================================================
#define EDK_PP_CAT_I(a, b) a##b
#define EDK_PP_CAT(a, b)   EDK_PP_CAT_I(a, b)
#define EDK_PP_STR_I(x)    #x
#define EDK_PP_STR(x)      EDK_PP_STR_I(x)

#define EDK_DETAIL_CMD_ENTRY(C_SYMBOL, ...)                                                           \
    extern "C" void EDK_CDECL C_SYMBOL(                                                               \
        ::edk::abi::mdata_inf* pRetData, std::int32_t nArgCount, ::edk::abi::mdata_inf* pArgInf) {      \
        (__VA_ARGS__)(pRetData, nArgCount, pArgInf);                                                   \
    }

// Declare one exported C command thunk + compile-time slot with explicit OS mask.
#define EDK_CMD_OS(LIB_STEM, OS_MASK, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                          \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(LIB_STEM, _##CPP_FN), ::edk::detail::invoke_thunk<&CPP_FN>)         \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr auto EDK_PP_CAT(descs_, CPP_FN) =                                              \
            ::edk::make_arg_desc_array(__VA_ARGS__);                                                    \
        inline constexpr auto EDK_PP_CAT(args_, CPP_FN) =                                               \
            ::edk::make_arg_infos<&CPP_FN>(EDK_PP_CAT(descs_, CPP_FN));                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, CPP_FN) = {                                  \
            ::edk::make_cmd_info<&CPP_FN>(                                                              \
                CN_NAME,                                                                                \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##CPP_FN)),                                            \
                EXPLAIN,                                                                                \
                static_cast<std::int16_t>(CATEGORY),                                                    \
                EDK_PP_CAT(args_, CPP_FN).data(),                                                       \
                static_cast<std::int32_t>(                                                              \
                    ::edk::detail::fn_traits<decltype(&CPP_FN)>::visible_arity),                        \
                ::edk::abi::ct_none,                                                                    \
                ::edk::abi::level::simple,                                                              \
                (OS_MASK)),                                                                             \
            &EDK_PP_CAT(LIB_STEM, _##CPP_FN),                                                           \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##CPP_FN))                                                 \
        };                                                                                              \
    }

// Declare one exported C command thunk + compile-time slot (default OS_WIN).
#define EDK_CMD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, ...)                                      \
    EDK_CMD_OS(LIB_STEM, ::edk::abi::os_win, CPP_FN, CN_NAME, EXPLAIN, CATEGORY, __VA_ARGS__)

// Declare an object member method (category automatically -1).
#define EDK_METHOD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, ...)                                             \
    EDK_CMD(LIB_STEM, CPP_FN, CN_NAME, EXPLAIN, -1, __VA_ARGS__)

// Declare a hidden tombstone command slot to retire an obsolete command without shifting later indices.
#define EDK_TOMBSTONE(LIB_STEM, TAG)                                                                    \
    extern "C" void EDK_CDECL EDK_PP_CAT(LIB_STEM, _##TAG)(                                             \
        ::edk::abi::mdata_inf*, std::int32_t, ::edk::abi::mdata_inf*) {}                                \
    namespace edk_cmd_meta_##LIB_STEM {                                                                 \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, TAG) = {                                     \
            { "_retired_" #TAG, EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##TAG)), "", 1,                        \
              static_cast<::edk::abi::CommandState>(::edk::abi::cmd_os(::edk::abi::os_win)) |           \
                  ::edk::abi::CommandState::Hidden | ::edk::abi::CommandState::Error,                   \
              ::edk::abi::sdt_null, 0, ::edk::abi::level::simple, 0, 0, 0, nullptr },                   \
            &EDK_PP_CAT(LIB_STEM, _##TAG),                                                              \
            EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##TAG))                                                    \
        };                                                                                              \
    }

// Build one lifecycle thunk and its command slot for both registration styles.
#define EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, ID, CPP_CLASS, THUNK, NAME, STATE, COPY_ARG)          \
    EDK_DETAIL_CMD_ENTRY(EDK_PP_CAT(LIB_STEM, _##ID), ::edk::detail::THUNK<CPP_CLASS>)                   \
    namespace edk_cmd_meta_##LIB_STEM {                                                                \
        inline constexpr ::edk::cmd_slot EDK_PP_CAT(slot_, ID) = {                                      \
            ::edk::detail::class_lifecycle_info(NAME, EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID)),          \
                ::edk::abi::CommandState::STATE, COPY_ARG),                                            \
            &EDK_PP_CAT(LIB_STEM, _##ID), EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID))                       \
        };                                                                                            \
    }

#define EDK_DETAIL_CLASS_CTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                           \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_ctor, CPP_CLASS, obj_construct_thunk,           \
        "构造", ObjectConstruct, nullptr)

#define EDK_DETAIL_CLASS_COPY(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                          \
    namespace edk_cmd_meta_##LIB_STEM {                                                                \
        inline constexpr ::edk::abi::arg_info EDK_PP_CAT(copy_arg_, TYPE_TAG)[1] = {{                   \
            "源对象", "被复制的源对象", 0, 0, ::edk::abi::local_type(LOCAL_TYPE_INDEX),                 \
            0, ::edk::abi::ArgState::None                                                             \
        }};                                                                                           \
    }                                                                                                 \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_copy, CPP_CLASS, obj_copy_thunk,                \
        "复制", ObjectCopy, EDK_PP_CAT(copy_arg_, TYPE_TAG))

#define EDK_DETAIL_CLASS_DTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                           \
    EDK_DETAIL_CLASS_LIFECYCLE_SLOT(LIB_STEM, TYPE_TAG##_dtor, CPP_CLASS, obj_free_thunk,                 \
        "析构", ObjectFree, nullptr)

// Declare all lifecycle commands for an explicit command table.
#define EDK_CLASS_LIFECYCLE(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                            \
    EDK_DETAIL_CLASS_CTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)                                                \
    EDK_DETAIL_CLASS_COPY(LIB_STEM, TYPE_TAG, CPP_CLASS, LOCAL_TYPE_INDEX)                              \
    EDK_DETAIL_CLASS_DTOR(LIB_STEM, TYPE_TAG, CPP_CLASS)

// Reference helpers for building `edk::cmd_table(...)` and `kCmds.indices_of(...)`
#define EDK_SLOT(LIB_STEM, ID)        ::edk_cmd_meta_##LIB_STEM::EDK_PP_CAT(slot_, ID)
#define EDK_CLASS_SLOTS(LIB_STEM, T)  EDK_SLOT(LIB_STEM, T##_ctor), EDK_SLOT(LIB_STEM, T##_copy), EDK_SLOT(LIB_STEM, T##_dtor)
#define EDK_SYM(LIB_STEM, ID)         EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _##ID))

// Export the library (defines GetNewInf, ProcessNotifyLib, and static-link tables).
#define EDK_EXPORT_LIBRARY(LIB_STEM, META, CATS, CMD_TABLE, TYPES_ARR, CONSTS_ARR, USER_NOTIFY_HOOK)    \
    extern "C" ::edk::abi::notify_ret_t EDK_WINAPI EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)(             \
        ::edk::abi::NotifyLib nMsg, ::edk::abi::notify_param_t dwParam1, ::edk::abi::notify_param_t dwParam2) { \
        switch (nMsg) {                                                                                 \
        case ::edk::abi::NotifyLib::SysNotifyFunction:                                                  \
            ::edk::host::set_notify_sys(reinterpret_cast<::edk::abi::pfn_notify_sys_t>(dwParam1));      \
            return ::edk::abi::nr_ok;                                                                   \
        case ::edk::abi::NotifyLib::GetCmdFuncNames:                                                    \
            return reinterpret_cast<::edk::abi::notify_ret_t>((CMD_TABLE).syms.data());                 \
        case ::edk::abi::NotifyLib::GetNotifyLibFuncName:                                               \
            return reinterpret_cast<::edk::abi::notify_ret_t>(                                          \
                EDK_PP_STR(EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib)));                                   \
        case ::edk::abi::NotifyLib::GetDependentLibs:                                                   \
            return reinterpret_cast<::edk::abi::notify_ret_t>((META).depend_libs);                      \
        default:                                                                                        \
            return ::edk::detail::dispatch_user_notify((USER_NOTIFY_HOOK), nMsg, dwParam1, dwParam2);   \
        }                                                                                               \
    }                                                                                                   \
    static ::edk::abi::lib_info EDK_PP_CAT(g_lib_info_, LIB_STEM) = {                                   \
        ::edk::abi::lib_format_ver,                                                                     \
        (META).guid,                                                                                    \
        (META).major_ver,                                                                               \
        (META).minor_ver,                                                                               \
        (META).build_num,                                                                               \
        3, 6, 3, 6,                                                                                     \
        (META).name,                                                                                    \
        (META).language,                                                                                \
        (META).explain,                                                                                 \
        static_cast<::edk::abi::LibState>(::edk::abi::lib_os((META).os) | (META).flags),                \
        (META).author, "", "", "", "", (META).email, (META).homepage, (META).other,                     \
        static_cast<std::int32_t>((TYPES_ARR).size()),                                                  \
        (TYPES_ARR).empty() ? nullptr : (TYPES_ARR).data(),                                             \
        (CATS).count,                                                                                   \
        (CATS).data(),                                                                                  \
        (CMD_TABLE).count,                                                                              \
        (CMD_TABLE).infos.data(),                                                                       \
        (CMD_TABLE).funcs.data(),                                                                       \
        nullptr, nullptr,                                                                               \
        &EDK_PP_CAT(LIB_STEM, _ProcessNotifyLib),                                                       \
        nullptr, nullptr,                                                                               \
        static_cast<std::int32_t>((CONSTS_ARR).size()),                                                 \
        (CONSTS_ARR).empty() ? nullptr : (CONSTS_ARR).data(),                                           \
        nullptr                                                                                         \
    };                                                                                                  \
    EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)

#ifdef __E_STATIC_LIB
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)
#elif defined(_MSC_VER) && !defined(_WIN64)
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)                                                             \
    __pragma(comment(linker, "/EXPORT:GetNewInf=_GetNewInf@0"))                                         \
    extern "C" ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                           \
        return &EDK_PP_CAT(g_lib_info_, LIB_STEM);                                                      \
    }
#else
#define EDK_DEFINE_GETNEWINF_IMPL(LIB_STEM)                                                             \
    extern "C" EDK_EXPORT ::edk::abi::lib_info* EDK_WINAPI GetNewInf() {                                \
        return &EDK_PP_CAT(g_lib_info_, LIB_STEM);                                                      \
    }
#endif
